#include <math.h>
#include <stdio.h>

#include "app_state.h"
#include "config.h"
#include "led_matrix.h"
#include "pico/stdlib.h"
#include "spectrum.h"

#define SWEEP_SEC       6
#define KICKS_PER_SEC   2
#define AUTO_CYCLE_MS   5000

static void fourier_test_update(void) {
    static uint64_t start_us;
    static uint64_t samples_done;
    static float sweep_phase;
    static float bass_phase;

    uint64_t now = time_us_64();
    if (start_us == 0) start_us = now;
    uint64_t target = (now - start_us) * SAMPLE_RATE / 1000000;

    if (target - samples_done > SPECTRUM_FFT_SIZE) {
        samples_done = target - SPECTRUM_FFT_SIZE;
    }

    for (; samples_done < target; samples_done++) {
        float sweep_pos = (float)(samples_done % (SWEEP_SEC * SAMPLE_RATE)) /
                          (SWEEP_SEC * SAMPLE_RATE);
        float sweep_hz = SPECTRUM_FREQ_LOW *
                         powf(SPECTRUM_FREQ_HIGH / SPECTRUM_FREQ_LOW, sweep_pos);
        sweep_phase += 2.0f * PI_F * sweep_hz / SAMPLE_RATE;
        if (sweep_phase > 2.0f * PI_F) sweep_phase -= 2.0f * PI_F;

        float kick_t = (float)(samples_done % (SAMPLE_RATE / KICKS_PER_SEC)) / SAMPLE_RATE;
        float kick_env = expf(-kick_t * 10.0f);
        bass_phase += 2.0f * PI_F * 60.0f / SAMPLE_RATE;
        if (bass_phase > 2.0f * PI_F) bass_phase -= 2.0f * PI_F;

        float sample = 0.3f * sinf(sweep_phase) +
                       0.5f * kick_env * sinf(bass_phase);
        spectrum_add_sample((int16_t)(sample * 32767.0f));
    }

    spectrum_update();
}

int main(void) {
    stdio_init_all();

    led_init();
    spectrum_init();

    absolute_time_t next_cycle = make_timeout_time_ms(AUTO_CYCLE_MS);

    printf("[State] Mode %d / %d\n", mode, NUM_MODES);

    while (true) {
        if (time_reached(next_cycle)) {
            int next = app_state_request_next_mode();
            printf("[State] Requested mode %d\n", next);
            next_cycle = make_timeout_time_ms(AUTO_CYCLE_MS);
        }

        int requested = app_state_take_mode_request();
        if (requested != 0) {
            mode = requested;
            spectrum_reset();
            led_clear();
            set_led_mode((led_mode)(mode - 1));
            printf("[State] Showing mode %d / %d\n", mode, NUM_MODES);
        }

        switch ((led_mode)(mode - 1)) {
            case pixel_art:
                led_mode_pixel_art();
                break;
            case rainbow:
                led_mode_rainbow();
                break;
            case fourier:
                fourier_test_update();
                break;
            default:
                break;
        }

        sleep_ms(1);
    }
}
