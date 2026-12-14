/*
 * Bluetooth test for the Pico 2 W + two MAX98357A amps
 *
 * The Pico shows up as a Bluetooth speaker ("Pico Speaker XX:XX:...").
 * Pair a laptop/phone with it, then play any audio (e.g. channel_test.wav in the
 * repository root): the LEFT channel should come out of Spk L only and the RIGHT
 * channel out of Spk R only. The song title (AVRCP) is printed when it changes.
 *
 * Uses the same shared components as the Demo (bluetooth, audio), so this tests
 * the real Bluetooth / audio code, just without the LCD, LEDs and Wi-Fi.
 * Bluetooth only: links pico_cyw43_arch_none, so lwIP isn't built.
 *
 * Wiring (matches the project wiring diagram / Speaker_Test):
 *   BCLK -> GP26, LRC -> GP27, DIN -> GP28 (shared by both amps)
 *
 * Serial output: Bluetooth events ([A2DP], [AVRCP]), the song title, and buffer
 * statistics every 5 s while a stream is active ([AUDIO]).
 */
#include <stdio.h>
#include <string.h>
#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"
#include "config.h"
#include "app_state.h"
#include "audio.h"
#include "bt_bluetooth.h"
#include "event_log.h"

int main(void) {
    stdio_init_all();
    printf("\n=== Bluetooth_Test starting ===\n");

    /* I2S first: it claims DMA channel 0 and PIO0 SM0 by number (see Demo_Scripts) */
    struct audio_buffer_pool *pool = audio_init();

    if (cyw43_arch_init()) {
        printf("CYW43 (wireless chip) init failed\n");
        return 1;
    }
    bluetooth_init();

    static char title[TITLE_MAX + 1], shown[TITLE_MAX + 1];
    absolute_time_t next_check = get_absolute_time();
    absolute_time_t next_stats = make_timeout_time_ms(5000);

    while (true) {
        pump_audio(pool);           /* never sleep: audio needs constant feeding */
        event_log_flush();          /* Bluetooth events logged from the BTstack IRQ */

        if (time_reached(next_check)) {
            next_check = make_timeout_time_ms(200);
            app_state_get_title(title, NULL);
            if (strcmp(title, shown) != 0) {
                strcpy(shown, title);
                printf("[TEST] Title: %s\n", title[0] ? title : "(none)");
            }
        }
        if (time_reached(next_stats)) {
            next_stats = make_timeout_time_ms(5000);
            audio_print_stats();
        }
    }
}
