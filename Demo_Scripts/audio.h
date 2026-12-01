/*
 * Audio path: PCM ring buffer, SBC decoding and I2S output.
 *
 *   SBC frames -> SBC decoder -> PCM ring buffer -> I2S buffer pool
 */
#ifndef DEMO_AUDIO_H
#define DEMO_AUDIO_H

#include <stdint.h>
#include "pico/audio_i2s.h"

/* Sets up I2S output. Call first: it claims DMA channel 0 and PIO0 SM0. */
struct audio_buffer_pool *audio_init(void);

/* Moves decoded PCM into free I2S buffers. Call every main-loop iteration. */
void pump_audio(struct audio_buffer_pool *pool);

/* Starts the SBC decoder for a new stream and empties the buffer. */
void media_init(void);

/* BTstack media handler: decodes one received A2DP media packet. */
void handle_media_packet(uint8_t seid, uint8_t *packet, uint16_t size);

/* Stream paused: drops buffered audio, decoder stays ready. */
void audio_stream_pause(void);

/* Stream closed: stops the decoder and drops buffered audio. */
void audio_stream_stop(void);

/* Prints buffer statistics to serial (only while a stream is active). */
void audio_print_stats(void);

#endif /* DEMO_AUDIO_H */
