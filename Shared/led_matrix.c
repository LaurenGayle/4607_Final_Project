/*
 * LED matrix (WS2812, driven by PIO + DMA).
 */
#include <stdio.h>
#include <math.h>
#include "pico/stdlib.h"
#include "hardware/pio.h"
#include "hardware/dma.h"
#include "hardware/clocks.h"
#include "config.h"
#include "led_matrix.h"
#include "spectrum.h"

#define SWEEP_SEC 6
#define KICKS_PER_SEC 2

/* WS2812 PIO program (same as the pico-examples ws2812.pio, pre-assembled)
 * .side_set 1 ; T1=2 T2=5 T3=3
 * bitloop: out x,1 side 0 [2] ; jmp !x do_zero side 1 [1]
 * do_one:  jmp bitloop side 1 [4]
 * do_zero: nop side 0 [4]                                                  */
static const uint16_t ws2812_instr[] = {
    0x6221, // out x, 1        side 0 [2]
    0x1123, // jmp !x, 3       side 1 [1]
    0x1400, // jmp 0           side 1 [4]
    0xa442, // nop             side 0 [4]
};
static const struct pio_program ws2812_program = {
    .instructions = ws2812_instr,
    .length = 4,
    .origin = -1,
};

static PIO      led_pio;
static uint     led_sm;
static int      led_dma = -1;
static uint32_t led_frame[NUM_LEDS];   /* DMA reads this: one word per LED, GRB in the top 24 bits */
static uint32_t led_draw[NUM_LEDS];    /* back buffer that led_set_pixel() writes */

/* Scales a color by BRIGHTNESS and packs it the way the WS2812 expects (GRB, left-aligned) */
static inline uint32_t pack_grb(uint8_t r, uint8_t g, uint8_t b) {
    uint32_t rs = (uint32_t)r * BRIGHTNESS / 255;
    uint32_t gs = (uint32_t)g * BRIGHTNESS / 255;
    uint32_t bs = (uint32_t)b * BRIGHTNESS / 255;
    return (gs << 24) | (rs << 16) | (bs << 8);
}

/* (x, y) with (0, 0) bottom-left -> position along the data line (see config.h) */
static inline int led_index(int x, int y) {
#if LED_FLIP_X
    x = LED_WIDTH - 1 - x;
#endif
#if LED_FLIP_Y
    y = LED_HEIGHT - 1 - y;
#endif
#if LED_WIRED_BY_COLUMNS
    int strip = x, pos = y, len = LED_HEIGHT;
#else
    int strip = y, pos = x, len = LED_WIDTH;
#endif
#if LED_SERPENTINE
    if (strip & 1) pos = len - 1 - pos;
#endif
    return strip * len + pos;
}

/* Creeper face, drawn as an 8x8 sprite scaled 2x to fill the 16x16 matrix.
 * Rows are listed top to bottom as you look at the matrix.
 *   'G' = light green, 'g' = dark green (skin texture), 'B' = black (eyes/mouth) */
static const char creeper_face[8][9] = {
    "GgGGgGGg",
    "gGGgGGgG",
    "GBBGgBBG",
    "gBBgGBBg",
    "GgGBBGgG",
    "gGBBBBGg",
    "GgBBBBgG",
    "gGBGgBGg",
};

bool led_mode_pixel_art(void) {
    led_clear();
    for (int row = 0; row < 8; row++) {
        for (int col = 0; col < 8; col++) {
            uint8_t r, g, b;
            switch (creeper_face[row][col]) {
                case 'G': r = 60; g = 220; b = 60; break;  /* light green */
                case 'g': r = 0;  g = 110; b = 0;  break;  /* dark green  */
                default:  r = 0;  g = 0;   b = 0;  break;  /* black       */
            }
            /* Each sprite cell covers a 2x2 block. Row 0 is the top of the
             * matrix, and y = 0 is the bottom, so flip the row index. */
            int x0 = col * 2;
            int y0 = 15 - row * 2;
            led_set_pixel(x0,     y0,     r, g, b);
            led_set_pixel(x0 + 1, y0,     r, g, b);
            led_set_pixel(x0,     y0 - 1, r, g, b);
            led_set_pixel(x0 + 1, y0 - 1, r, g, b);
        }
    }
    return led_show();
}


bool led_mode_rainbow(void) {
    led_clear();
    for(int x = 0; x < LED_WIDTH; x++) {
        for(int y = 0; y < LED_HEIGHT; y++) {
            uint8_t r = (x * 255) / (LED_WIDTH - 1);
            uint8_t g = (y * 255) / (LED_HEIGHT - 1);
            uint8_t b = 255 - ((x + y) * 255) / (LED_WIDTH + LED_HEIGHT - 2);
            led_set_pixel(x, y, r, g, b);
        }
    }
    return led_show();
}

//TODO: change to take in samples rather than generating them here
void led_mode_fourier(char *samples, int num_samples) {
    static uint64_t start_us;
    static uint64_t samples_done;
    static float sweep_phase, bass_phase;

    uint64_t now = time_us_64();
    if (start_us == 0) start_us = now;
    uint64_t target = (now - start_us) * SAMPLE_RATE / 1000000;

    if (target - samples_done > SPECTRUM_FFT_SIZE) {
        samples_done = target - SPECTRUM_FFT_SIZE;   /* only the newest samples matter */
    }

    for (; samples_done < target; samples_done++) {
        /* Sweep: frequency rises evenly on a log scale across the display range */
        float sweep_pos = (float)(samples_done % (SWEEP_SEC * SAMPLE_RATE)) / (SWEEP_SEC * SAMPLE_RATE);
        float sweep_hz = SPECTRUM_FREQ_LOW * powf(SPECTRUM_FREQ_HIGH / SPECTRUM_FREQ_LOW, sweep_pos);
        sweep_phase += 2.0f * PI_F * sweep_hz / SAMPLE_RATE;
        if (sweep_phase > 2.0f * PI_F) sweep_phase -= 2.0f * PI_F;

        /* Kick: 60 Hz tone that starts loud and dies away */
        float kick_t = (float)(samples_done % (SAMPLE_RATE / KICKS_PER_SEC)) / SAMPLE_RATE;
        float kick_env = expf(-kick_t * 10.0f);
        bass_phase += 2.0f * PI_F * 60.0f / SAMPLE_RATE;
        if (bass_phase > 2.0f * PI_F) bass_phase -= 2.0f * PI_F;

        float s = 0.3f * sinf(sweep_phase) + 0.5f * kick_env * sinf(bass_phase);
        spectrum_add_sample((int16_t)(s * 32767.0f));
    }

    spectrum_update();
}

/* Shows the first frame of a mode. Returns false if the previous frame is still
 * being sent: call it again (e.g. next loop) until it returns true.
 * Does NOT call led_init(): that must only run once at startup. */
bool set_led_mode(led_mode mode) {
    switch (mode) {
        case pixel_art: return led_mode_pixel_art();
        case rainbow:   return led_mode_rainbow();
        case fourier:   spectrum_reset(); return true;   /* spectrum_update() draws from here on */
        default:        return true;
    }
}


const color_t led_colors[NUM_LED_COLORS] = {
    { "Red",    255,   0,   0 },
    { "Orange", 255,  80,   0 },
    { "Yellow", 255, 200,   0 },
    { "Green",    0, 255,   0 },
    { "Cyan",     0, 255, 255 },
    { "Blue",     0,   0, 255 },
    { "Purple", 140,   0, 255 },
    { "Pink",   255,   0, 120 },
};

/* The PIO is chosen at run time because I2S and the wireless chip use PIOs too */
void led_init(void) {
    uint offset;
    if (!pio_claim_free_sm_and_add_program_for_gpio_range(&ws2812_program, &led_pio, &led_sm,
                                                           &offset, LED_PIN, 1, true)) {
        printf("[LED] No free PIO state machine - LED matrix disabled\n");
        return;
    }

    pio_gpio_init(led_pio, LED_PIN);
    pio_sm_set_consecutive_pindirs(led_pio, led_sm, LED_PIN, 1, true);

    pio_sm_config c = pio_get_default_sm_config();
    sm_config_set_wrap(&c, offset + 0, offset + 3);
    sm_config_set_sideset(&c, 1, false, false);
    sm_config_set_sideset_pins(&c, LED_PIN);
    sm_config_set_out_shift(&c, false, true, 24);    /* MSB first, autopull 24 bits (RGB) */
    sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);

    const int cycles_per_bit = 2 + 5 + 3;            /* T1 + T2 + T3 */
    sm_config_set_clkdiv(&c, clock_get_hz(clk_sys) / (800000.0f * cycles_per_bit));

    pio_sm_init(led_pio, led_sm, offset, &c);
    pio_sm_set_enabled(led_pio, led_sm, true);

    /* DMA streams a whole frame into the PIO, so the CPU never waits on the LEDs */
    led_dma = dma_claim_unused_channel(true);
    dma_channel_config dc = dma_channel_get_default_config(led_dma);
    channel_config_set_transfer_data_size(&dc, DMA_SIZE_32);
    channel_config_set_read_increment(&dc, true);
    channel_config_set_write_increment(&dc, false);
    channel_config_set_dreq(&dc, pio_get_dreq(led_pio, led_sm, true));
    dma_channel_configure(led_dma, &dc, &led_pio->txf[led_sm], led_frame, NUM_LEDS, false);
}

/* A frame takes 24 bits x 1.25 us per LED to send, and the LEDs only latch it
 * after the line has been low for the reset time (>280 us on newer WS2812s).
 * DMA "not busy" only means the last words reached the PIO FIFO, so wait for
 * the whole frame plus the reset gap before starting the next one. */
#define LED_FRAME_US  ((NUM_LEDS * 24 * 5) / 4)
#define LED_RESET_US  300
static absolute_time_t led_next_ok;
static uint32_t led_frames_sent, led_frames_refused;

static bool led_ready(void) {
    return led_dma >= 0 && !dma_channel_is_busy(led_dma) && time_reached(led_next_ok);
}

bool led_fill(const color_t *color) {
    if (!led_ready()) return false;

    uint32_t grb = pack_grb(color->r, color->g, color->b);
    for (int i = 0; i < NUM_LEDS; i++) led_draw[i] = grb;
    return led_show();
}

void led_clear(void) {
    for (int i = 0; i < NUM_LEDS; i++) led_draw[i] = 0;
}

void led_set_pixel(int x, int y, uint8_t r, uint8_t g, uint8_t b) {
    if (x < 0 || x >= LED_WIDTH || y < 0 || y >= LED_HEIGHT) return;
    led_draw[led_index(x, y)] = pack_grb(r, g, b);
}

bool led_show(void) {
    if (!led_ready()) { led_frames_refused++; return false; }
    led_frames_sent++;

    /* Copy so drawing the next frame can't change LEDs that are still being sent */
    for (int i = 0; i < NUM_LEDS; i++) led_frame[i] = led_draw[i];
    dma_channel_transfer_from_buffer_now(led_dma, led_frame, NUM_LEDS);
    led_next_ok = make_timeout_time_us(LED_FRAME_US + LED_RESET_US);
    return true;
}

void led_print_stats(void) {
    printf("[LED] init %s | frames sent %lu | refused (busy) %lu\n",
           led_dma >= 0 ? "ok" : "FAILED",
           (unsigned long)led_frames_sent, (unsigned long)led_frames_refused);
}
