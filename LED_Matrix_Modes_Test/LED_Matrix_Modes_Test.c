/*
 * LED matrix modes test.
 *
 * The Mode button (GP14) cycles pixel art -> rainbow -> fourier.
 *
 * Fourier mode runs the shared spectrum visualizer (Shared/spectrum.c) on a
 * generated test signal instead of Bluetooth audio, so it needs no phone or
 * speakers:
 *   - a tone sweeping from low to high pitch every 6 s: one lit column should
 *     move from the LEFT edge to the RIGHT edge, bars growing UPWARD
 *   - a bass "kick" twice a second: the left columns should pulse
 * If the bars move the wrong way or grow sideways, fix the LED_* geometry
 * settings in Shared/config.h.
 */
#include <stdio.h>
#include <math.h>
#include "pico/stdlib.h"
#include "config.h"
#include "led_matrix.h"
#include "buttons.h"
#include "spectrum.h"

#define PI_F         3.14159265f
#define SWEEP_SEC    6       /* time for one low -> high sweep */
#define KICKS_PER_SEC 2

enum led_mode {
    pixel_art,
    rainbow,
    fourier,
    NUM_LED_MODES
};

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


void led_mode_pixel_art(void) {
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
    led_show();
}

void led_mode_rainbow(void) {
    led_clear();
    for(int x = 0; x < LED_WIDTH; x++) {
        for(int y = 0; y < LED_HEIGHT; y++) {
            uint8_t r = (x * 255) / (LED_WIDTH - 1);
            uint8_t g = (y * 255) / (LED_HEIGHT - 1);
            uint8_t b = 255 - ((x + y) * 255) / (LED_WIDTH + LED_HEIGHT - 2);
            led_set_pixel(x, y, r, g, b);
        }
    }
    led_show();
}

/* Generates the test signal in real time (SAMPLE_RATE samples per second)
 * and feeds it to the spectrum, which draws ~30 frames per second. */
void led_mode_fourier(void) {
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

int main()
{
    stdio_init_all();

    led_init();
    spectrum_init();

    enum led_mode current_mode = pixel_art;
    bool clear_pending = true;      /* blank the matrix when a mode starts */

    button_t mode_button;
    button_init(&mode_button, BTN_MODE_PIN);

    while (true) {
        if (button_was_pressed(&mode_button)) {
            current_mode = (enum led_mode)((current_mode + 1) % NUM_LED_MODES);
            printf("[LED] Mode %d\n", current_mode);
            spectrum_reset();
            clear_pending = true;
        }

        if (clear_pending) {
            led_clear();
            clear_pending = !led_show();    /* retry if a frame is still being sent */
        }

        switch (current_mode) {
            case pixel_art: led_mode_pixel_art(); break;
            case rainbow:   led_mode_rainbow();   break;
            case fourier:   led_mode_fourier();   break;
            default: break;
        }
    }
}
