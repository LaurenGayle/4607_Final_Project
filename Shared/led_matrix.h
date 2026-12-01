/*
 * LED matrix (WS2812, driven by PIO + DMA).
 */
#ifndef DEMO_LED_MATRIX_H
#define DEMO_LED_MATRIX_H

#include <stdbool.h>
#include <stdint.h>

typedef struct { const char *name; uint8_t r, g, b; } color_t;

#define NUM_LED_COLORS 8
extern const color_t led_colors[NUM_LED_COLORS];

/* Claims a free PIO state machine and a DMA channel for the matrix.
 * Call after audio_init() so I2S gets its fixed PIO/DMA first. */
void led_init(void);

/* Sets every LED to one color. Returns false (nothing changes) if the previous
 * frame is still being sent. */
bool led_fill(const color_t *color);

/* Drawing: set pixels in a back buffer, then led_show() sends it.
 * x = 0..LED_WIDTH-1 (left to right), y = 0..LED_HEIGHT-1 (bottom to top).
 * Colors are 0-255 and scaled by BRIGHTNESS. Out-of-range pixels are ignored. */
void led_clear(void);
void led_set_pixel(int x, int y, uint8_t r, uint8_t g, uint8_t b);

/* Sends the back buffer to the matrix. Returns false (and sends nothing) if the
 * previous frame is still going out; the drawing is kept for the next call. */
bool led_show(void);

#endif /* DEMO_LED_MATRIX_H */
