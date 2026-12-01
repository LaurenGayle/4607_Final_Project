/*
 * LED matrix (WS2812, driven by PIO + DMA).
 */
#ifndef DEMO_LED_MATRIX_H
#define DEMO_LED_MATRIX_H

#include <stdint.h>

typedef struct { const char *name; uint8_t r, g, b; } color_t;

#define NUM_LED_COLORS 8
extern const color_t led_colors[NUM_LED_COLORS];

/* Claims a free PIO state machine and a DMA channel for the matrix.
 * Call after audio_init() so I2S gets its fixed PIO/DMA first. */
void led_init(void);

/* Sets every LED to one color. Skipped if the previous frame is still being sent. */
void led_fill(const color_t *color);

#endif /* DEMO_LED_MATRIX_H */
