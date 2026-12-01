/*
 * Demo script for the sound-reactive speaker (Pico 2 W)
 *
 * Combines the individual tests into one program:
 *   - Bluetooth: the Pico shows up as a speaker ("Pico Speaker XX:XX:...").
 *     Audio arrives over A2DP (SBC), is decoded to 16-bit stereo PCM and sent
 *     over I2S to the two MAX98357A amps / DACs (L -> Spk L, R -> Spk R).
 *     AVRCP is used to read the title of the song that is playing.
 *   - LCD (16x2, I2C):
 *       line 1: "Mode N"           (Mode button cycles 1 -> 2 -> 3 -> 1)
 *       line 2: song title          (scrolls if longer than 16 characters)
 *               "Volume: N/10"     for a few seconds after Vol+ / Vol- is pressed
 *   - LED matrix (WS2812): modes 1 and 2 show a solid color (next color on
 *     every Mode press); mode 3 shows the audio spectrum of the music.
 *
 * Wiring:
 *   I2S:     BCLK -> GP26, LRC -> GP27, DIN -> GP28 (shared by both amps)
 *   LCD:     SDA -> GP4, SCL -> GP5
 *   Buttons: Vol+ -> GP13, Mode -> GP14, Vol- -> GP15 (to GND, internal pull-ups)
 *   LEDs:    DIN -> GP16
 *
 * Everything runs from one main loop (pico_cyw43_arch_poll), so no locking
 * is needed. The loop never sleeps: Bluetooth and audio need constant polling.
 * The LED matrix is fed by DMA and the LCD is only written when its text
 * changes, so neither stalls the audio.
 *
 * Data flow:
 *   BTstack media callback -> SBC decoder -> PCM ring buffer -> I2S buffer pool
 *
 * Components (each a .h interface + .c implementation, see README):
 *   config.h          pins, timings, sizes (header only)
 *   app_state.h/.c    state shared between components (mode, volume, song title)
 *   audio.h/.c        PCM ring buffer, SBC decoding, I2S output
 *   song_title.h/.c   UTF-8 -> LCD-safe ASCII song title
 *   bt_speaker.h/.c   A2DP sink + AVRCP controller
 *   lcd.h/.c          HD44780 / PCF8574 LCD driver
 *   display.h/.c      what text goes on the LCD
 *   buttons.h/.c      debounced buttons
 *   led_matrix.h/.c   WS2812 matrix via PIO + DMA
 *   spectrum.h/.c     FFT of the playing audio -> bars on the LED matrix
 *
 * These files live in ../Shared so every project uses the same copy.
 */

#include <stdio.h>
#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"

#include "config.h"
#include "app_state.h"
#include "audio.h"
#include "bt_speaker.h"
#include "lcd.h"
#include "display.h"
#include "buttons.h"
#include "led_matrix.h"
#include "spectrum.h"

int main(void) {
    stdio_init_all();
    printf("\n=== Demo_Scripts starting ===\n");

    /* Set up I2S first: it claims DMA channel 0 and PIO0 SM0 by number,
     * and the other drivers then take whatever is still free. */
    struct audio_buffer_pool *pool = audio_init();

    if (cyw43_arch_init()) {
        printf("CYW43 (wireless chip) init failed\n");
        return 1;
    }

    lcd_init();
    led_init();
    spectrum_init();

    button_t btn_up, btn_down, btn_mode;
    button_init(&btn_up, BTN_VOL_UP_PIN);
    button_init(&btn_down, BTN_VOL_DOWN_PIN);
    button_init(&btn_mode, BTN_MODE_PIN);

    bluetooth_init();

    uint led_color = 0;
    bool led_fill_pending = true;     /* solid color still has to be sent */

    absolute_time_t next_led     = make_timeout_time_ms(LED_COLOR_MS);
    absolute_time_t next_display = get_absolute_time();
    absolute_time_t next_stats   = make_timeout_time_ms(5000);

    while (true) { // Put delays empircally
        cyw43_arch_poll();          /* runs BTstack: receive + decode */
        pump_audio(pool);           /* feed decoded audio to the speakers */

        /* Buttons and LED Matrix */
        if (button_was_pressed(&btn_mode)) {
            mode = (mode % NUM_MODES) + 1;          /* 1 -> 2 -> 3 -> 1 */
            printf("[BTN] Mode %d\n", mode);
            if (mode == MODE_SPECTRUM) {
                spectrum_reset();
            } else {
                led_color = (led_color + 1) % NUM_LED_COLORS;
                led_fill_pending = true;
            }
        }

        if (mode == MODE_SPECTRUM) {
            spectrum_update();                      /* ~30 fps, about 1 ms each */
        } else if (led_fill_pending) {
            /* retried until the DMA is free (a spectrum frame may still be going out) */
            led_fill_pending = !led_fill(&led_colors[led_color]);
        }
        bool up = button_was_pressed(&btn_up);
        bool down = button_was_pressed(&btn_down);
        if (up || down) {
            if (up && volume < VOLUME_MAX) volume++;
            if (down && volume > VOLUME_MIN) volume--;
            display_show_volume();
            next_display = get_absolute_time();     /* show it right away */
            printf("[BTN] Volume %d\n", volume);
        }

        /* LCD (only writes when the text actually changes) */
        if (time_reached(next_display)) {
            next_display = make_timeout_time_ms(LCD_REFRESH_MS);
            update_display();
        }

        /* Serial stats */
        if (time_reached(next_stats)) {
            next_stats = make_timeout_time_ms(5000);
            audio_print_stats();
        }
    }
}
