/*
 * Audio path: PCM ring buffer, SBC decoding and I2S output.
 */
#include <assert.h>
#include <stdio.h>
#include "pico/stdlib.h"
#include "pico/audio_i2s.h"
#include "btstack.h"
#include "classic/btstack_sbc_bluedroid.h"
#include "config.h"
#include "app_state.h"
#include "audio.h"
#include "spectrum.h"

/* ====================================================================== */
/* PCM ring buffer (one frame = L and R int16 packed in 32 bits)          */
/* ====================================================================== */

/*
 * Single producer / single consumer. With pico_cyw43_arch_threadsafe_background
 * the producer (BTstack -> SBC decoder) runs in a low-priority IRQ on core 0 and
 * the consumer (pump_audio) runs in the main loop, which that IRQ can interrupt.
 * So only the producer writes ring_head and only the consumer writes ring_tail;
 * a reset requested from the BTstack side is carried out by the consumer.
 */
/* Indexes wrap with & (RING_FRAMES - 1), which only works for a power of 2 */
static_assert((RING_FRAMES & (RING_FRAMES - 1)) == 0, "RING_FRAMES (config.h) must be a power of 2");
/* The ring holds at most RING_FRAMES - 1 frames: a prebuffer level at or above
 * that would never be reached, so playback would never start */
static_assert(PREBUFFER_FRAMES < RING_FRAMES, "PREBUFFER_FRAMES (config.h) must be below RING_FRAMES");
static_assert(DRIFT_LOW_FRAMES < DRIFT_HIGH_FRAMES && DRIFT_HIGH_FRAMES < RING_FRAMES,
              "DRIFT_LOW_FRAMES < DRIFT_HIGH_FRAMES < RING_FRAMES (config.h)");

static uint32_t ring[RING_FRAMES];
static volatile uint32_t ring_head;      /* write index (producer only) */
static volatile uint32_t ring_tail;      /* read index  (consumer only) */
static volatile bool     reset_requested;
static volatile uint32_t reset_point;    /* ring_head when the reset was requested (producer only) */
static bool     playing;     /* true once prebuffer level reached */

static uint32_t stat_overflow_frames;
static uint32_t stat_underruns;
static uint32_t stat_frames_played;
static uint32_t stat_i2s_starved;    /* times every I2S buffer was empty (silence played) */

static inline uint32_t ring_level(void) {
    return (ring_head - ring_tail) & (RING_FRAMES - 1);
}

/* Called from BTstack callbacks (the producer's context): pump_audio drops
 * everything written before this moment on its next run. Remembering where
 * "now" is (ring_head) means frames the decoder pushes before pump_audio gets
 * there belong to the new stream and are kept, not thrown away with the old. */
static void ring_reset(void) {
    reset_point = ring_head;         /* written before the flag: the consumer reads it after */
    reset_requested = true;
}

/* Consumer side: drop the old stream's frames, up to reset_point. Interrupts
 * are off so the producer can't push or request another reset halfway through. */
static void ring_apply_reset(void) {
    uint32_t irq = save_and_disable_interrupts();
    uint32_t level      = (ring_head - ring_tail) & (RING_FRAMES - 1);
    uint32_t to_restart = (reset_point - ring_tail) & (RING_FRAMES - 1);
    /* Normally reset_point lies between tail and head: skip to it. If pump_audio
     * was mid-loop when the reset was requested it may already have read past it
     * (into the new stream); then leave the tail, rather than replay those frames. */
    if (to_restart <= level) ring_tail = reset_point;
    reset_requested = false;
    restore_interrupts(irq);
    playing = false;                 /* prebuffer the new stream again */
}

static inline void ring_push(int16_t left, int16_t right) {
    /* Full is measured from the real ring_tail even while a reset is pending:
     * never overwrite frames the consumer hasn't read, it may be reading them now */
    if (ring_level() == RING_FRAMES - 1) {   /* full: drop newest */
        stat_overflow_frames++;
        return;
    }
    ring[ring_head] = ((uint32_t)(uint16_t)right << 16) | (uint16_t)left;
    ring_head = (ring_head + 1) & (RING_FRAMES - 1);
}

/* ====================================================================== */
/* I2S output                                                             */
/* ====================================================================== */

struct audio_buffer_pool *audio_init(void) {
    static audio_format_t audio_format = {
        .format = AUDIO_BUFFER_FORMAT_PCM_S16,
        .sample_freq = SAMPLE_RATE,
        .channel_count = 2,
    };
    static struct audio_buffer_format producer_format = {
        .format = &audio_format,
        .sample_stride = 4,                 /* 2 channels x 16 bits */
    };

    struct audio_buffer_pool *pool =
        audio_new_producer_pool(&producer_format, NUM_I2S_BUFFERS, SAMPLES_PER_BUFFER);

    struct audio_i2s_config config = {
        .data_pin = I2S_DATA_PIN,
        .clock_pin_base = I2S_CLOCK_PIN_BASE,
        .dma_channel = 0,
        .pio_sm = 0,
    };

    if (!audio_i2s_setup(&audio_format, &config)) {
        panic("Unable to set up I2S audio\n");
    }
    if (!audio_i2s_connect(pool)) {
        panic("Unable to connect audio buffer pool\n");
    }
    audio_i2s_set_enabled(true);
    return pool;
}

/*
 * Move decoded PCM from the ring buffer into free I2S buffers, applying the
 * volume set with the buttons. If no buffer is handed over, the I2S driver
 * plays silence on its own.
 *
 * The source's clock and the Pico's I2S clock never match exactly, so the
 * ring slowly fills or drains. When it's too full we skip one frame per
 * buffer; when it's too empty we repeat one frame. That is inaudible and
 * keeps latency roughly constant.
 */
void pump_audio(struct audio_buffer_pool *pool) {
    if (reset_requested) ring_apply_reset();

    if (!playing) {
        if (ring_level() < PREBUFFER_FRAMES) return;
        playing = true;
        printf("[AUDIO] Playback started (buffer %lu frames)\n", (unsigned long)ring_level());
    }

    const int32_t gain = volume * MAX_GAIN_PERCENT / VOLUME_MAX;   /* percent */
    uint32_t buffers_taken = 0;
    bool i2s_full = false;

    while (ring_level() >= SAMPLES_PER_BUFFER) {
        struct audio_buffer *buffer = take_audio_buffer(pool, false);
        if (!buffer) {          /* all I2S buffers queued; try again next loop */
            i2s_full = true;
            break;
        }
        buffers_taken++;

        int16_t *samples = (int16_t *)buffer->buffer->bytes;
        uint32_t level = ring_level();
        uint32_t frames = buffer->max_sample_count;

        if (level > DRIFT_HIGH_FRAMES) {
            ring_tail = (ring_tail + 1) & (RING_FRAMES - 1);     /* skip one frame */
        }
        bool repeat_one = level < DRIFT_LOW_FRAMES;

        for (uint32_t i = 0; i < frames; i++) {
            uint32_t frame = ring[ring_tail];
            if (!(repeat_one && i == 0)) {
                ring_tail = (ring_tail + 1) & (RING_FRAMES - 1);
            }
            int32_t left  = (int16_t)(frame & 0xFFFF);
            int32_t right = (int16_t)(frame >> 16);
            samples[2 * i]     = (int16_t)(left  * gain / 100);
            samples[2 * i + 1] = (int16_t)(right * gain / 100);
            /* LED visualizer sees exactly what goes to the speakers (mono mix) */
            spectrum_add_sample((int16_t)((samples[2 * i] + samples[2 * i + 1]) / 2));
        }

        buffer->sample_count = frames;
        give_audio_buffer(pool, buffer);
        stat_frames_played += frames;
    }

    /* While a buffer is playing, at most NUM_I2S_BUFFERS - 1 can be free.
     * Taking all of them means the queue was empty and I2S played silence.
     * Printed only now, after the buffers have been refilled, so the printf
     * doesn't cause another gap. */
    if (buffers_taken >= NUM_I2S_BUFFERS) {
        stat_i2s_starved++;
#if APP_DEBUG_STATS
        printf("[AUDIO] I2S buffers ran empty (%lu times)\n", (unsigned long)stat_i2s_starved);
#endif
    }
    if (i2s_full) return;

    /* Ran dry while playing: wait to refill before resuming (avoids stutter) */
    if (ring_level() < SAMPLES_PER_BUFFER) {
        stat_underruns++;
        playing = false;
    }
}

/* ====================================================================== */
/* SBC decoding                                                           */
/* ====================================================================== */

static const btstack_sbc_decoder_t   *sbc_decoder;
static btstack_sbc_decoder_bluedroid_t sbc_decoder_context;

static void handle_pcm_data(int16_t *data, int num_frames, int num_channels,
                            int sample_rate, void *context) {
    (void)sample_rate;
    (void)context;
    for (int i = 0; i < num_frames; i++) {
        if (num_channels == 2) {
            ring_push(data[2 * i], data[2 * i + 1]);
        } else {
            ring_push(data[i], data[i]);    /* mono: same signal on both speakers */
        }
    }
}

void media_init(void) {
    sbc_decoder = btstack_sbc_decoder_bluedroid_init_instance(&sbc_decoder_context);
    sbc_decoder->configure(&sbc_decoder_context, SBC_MODE_STANDARD, handle_pcm_data, NULL);
    ring_reset();
}

/*
 * Called by BTstack for every received media packet:
 *   12-byte RTP header | 1-byte SBC header | one or more SBC frames
 */
void handle_media_packet(uint8_t seid, uint8_t *packet, uint16_t size) {
    (void)seid;
    const int rtp_header_len = 12;
    const int sbc_header_len = 1;
    if (!sbc_decoder || size <= rtp_header_len + sbc_header_len) return;

    int csrc_count = packet[0] & 0x0F;            /* optional extra RTP words */
    int offset = rtp_header_len + 4 * csrc_count + sbc_header_len;
    if (offset >= size) return;

    sbc_decoder->decode_signed_16(&sbc_decoder_context, 0, packet + offset, size - offset);
}

void audio_stream_pause(void) {
    ring_reset();
}

void audio_stream_stop(void) {
    sbc_decoder = NULL;
    ring_reset();
}

void audio_print_stats(void) {
    if (sbc_decoder) {
        printf("[AUDIO] buffer %5lu/%d frames | played %lu | underruns %lu | dropped %lu | I2S starved %lu\n",
               (unsigned long)ring_level(), RING_FRAMES,
               (unsigned long)stat_frames_played, (unsigned long)stat_underruns,
               (unsigned long)stat_overflow_frames, (unsigned long)stat_i2s_starved);
    }
}
