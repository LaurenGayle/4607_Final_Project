/*
 * Demo script for the sound-reactive speaker (Pico 2 W)
 *
 * Combines the individual tests into one program:
 *   - Bluetooth: the Pico shows up as a speaker ("Pico Speaker XX:XX:...").
 *     Audio arrives over A2DP (SBC), is decoded to 16-bit stereo PCM and sent
 *     over I2S to the two MAX98357A amps / DACs (L -> Spk L, R -> Spk R).
 *     AVRCP is used to read the title of the song that is playing.
 *   - LCD (16x2, I2C):
 *       line 1: "Mode N"           (Mode button cycles 1 -> 2 -> 3 -> 1;
 *                                   holding Mode pauses / resumes the music)
 *       line 2: song title          (scrolls if longer than 16 characters)
 *               IP address         when a phone is connected but there is no song title
 *                                   (open it in a browser)
 *               "Volume: N/10"     for a few seconds after Vol+ / Vol- is pressed
 *                                   (holding Vol+ / Vol- skips to the next / previous song)
 *   - LED matrix (WS2812): mode 1 = pixel art, mode 2 = rainbow, mode 3 = spectrum analyzer (FFT of the audio)
 *
 * Wiring:
 *   I2S:     BCLK -> GP26, LRC -> GP27, DIN -> GP28 (shared by both amps)
 *   LCD:     SDA -> GP4, SCL -> GP5
 *   Buttons: Vol+ -> GP13, Mode -> GP14, Vol- -> GP15 (to GND, internal pull-ups)
 *   LEDs:    DIN -> GP16
 *
 * Uses pico_cyw43_arch_lwip_threadsafe_background: BTstack and lwIP run from a
 * low-priority IRQ on core 0 (the core that called cyw43_arch_init), so the
 * main loop no longer polls them. Code outside that IRQ (the main loop, core 1)
 * must hold the async-context lock (cyw43_arch_lwip_begin/end) before calling
 * into BTstack or lwIP. Core 0's main loop moves audio to I2S, reads the
 * buttons and drives the LCD and LEDs; core 1 brings up Wi-Fi and the web server.
 * The main loop never sleeps: audio needs constant feeding.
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
 * Each lives in its own folder, ../Components/<name>/ (config.h is in ../Components/config/),
 * so every project uses the same copy.
 */

#include <stdio.h>
#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"
#include "pico/multicore.h"

#include "config.h"
#include "app_state.h"
#include "audio.h"
#include "bt_speaker.h"
#include "lcd.h"
#include "display.h"
#include "buttons.h"
#include "led_matrix.h"
#include "spectrum.h"
#include "webserver.h"

void webserver_core1(){
    uint32_t pico_ip = 0;
    uint32_t ip_print = 0;

    // Connecting to Wi-Fi (CYW43 was initialized above).
    cyw43_arch_enable_sta_mode();
    bool wifi_failed_reported = cyw43_arch_wifi_connect_async(WIFI_SSID, WIFI_PASSWORD, CYW43_AUTH_WPA2_AES_PSK) != 0;
    //cyw43_arch_wifi_connect_async(WIFI_SSID, NULL, CYW43_AUTH_OPEN) != 0;
    if (wifi_failed_reported) {
        printf("Failed to start Wi-Fi connection; continuing without the web server\n");
    }
    bool web_server_started = false;

    while(true){
        if (!web_server_started && !wifi_failed_reported) {
            int wifi_status = cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA);
            if (wifi_status == CYW43_LINK_UP) {
                printf("connection successful\n");
                //printf("IP: %s\n", ip4addr_ntoa(netif_ip4_addr(netif_default)));
                cyw43_arch_lwip_begin();
                pico_ip = ip4_addr_get_u32(netif_ip4_addr(netif_default));
                wifi_ip = pico_ip;              /* shown on the LCD when there is no song title */
                struct tcp_pcb *pcb = tcp_new_ip_type(IPADDR_TYPE_ANY);
                tcp_bind(pcb, IP_ANY_TYPE, 80);
                pcb = tcp_listen_with_backlog(pcb, 4);
                tcp_accept(pcb, accept_cb);
                cyw43_arch_lwip_end();
                web_server_started = true;
            } else if (wifi_status == CYW43_LINK_FAIL ||
                       wifi_status == CYW43_LINK_BADAUTH) {
                printf("Wi-Fi connection failed; continuing without the web server\n");
                wifi_failed_reported = true;
            }
        }

        // if( web_server_started && ip_print < 1000000) {
        //     ip_print++;
        //     printf("[STATS] IP: %d.%d.%d.%d\n",
        //         (pico_ip >> 0) & 0xFF,
        //         (pico_ip >> 8) & 0xFF,
        //         (pico_ip >> 16) & 0xFF,
        //         (pico_ip >> 24) & 0xFF);
        // }

        /* Nothing time-critical here: lwIP runs in core 0's background IRQ.
         * Sleeping keeps core 1 from hammering the shared async-context lock. */
        sleep_ms(100);
    }

}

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
    update_display();
    led_init();
    spectrum_init();

    button_t btn_up, btn_down, btn_mode;
    button_init(&btn_up, BTN_VOL_UP_PIN);
    button_init(&btn_down, BTN_VOL_DOWN_PIN);
    button_init(&btn_mode, BTN_MODE_PIN);

    bluetooth_init();

    multicore_launch_core1(webserver_core1);  /* core 1 runs the web server */

    // bool led_mode_pending = true;     /* show mode 1 at startup too */
    absolute_time_t next_led_refresh = get_absolute_time();

    absolute_time_t next_display = get_absolute_time();
#if DEBUG
    absolute_time_t next_stats   = make_timeout_time_ms(5000);
    uint32_t loop_start, current_run, average_case = 0;
    uint32_t worst_case = 0, iteration = 0, wc_iteration = 0, average_iteration = 0;
#endif

    while (true) { 
#if DEBUG
        loop_start = time_us_32();
#endif
        pump_audio(pool);           /* feed decoded audio to the speakers */

        /* Buttons and LED Matrix */
        /* Mode: short press (on release) = next mode, long press = play / pause */
        button_event_t mode_evt = button_poll(&btn_mode);
        if (mode_evt == BUTTON_SHORT) {
            mode = (mode % NUM_MODES) + 1;          /* 1 -> 2 -> 3 -> 1 */
            printf("[BTN] Mode %d\n", mode);
            led_mode_pending = true;
        } else if (mode_evt == BUTTON_LONG) {
            printf("[BTN] Mode long press: play/pause\n");
            bluetooth_toggle_play_pause();
        }

        /* Draw the mode's frame: retried every loop until the DMA accepts it,
         * and resent regularly in the static modes so a lost frame fixes itself */
        bool led_refresh = mode != MODE_SPECTRUM && time_reached(next_led_refresh);
        if (led_mode_pending || led_refresh) {
            if (set_led_mode((led_mode)(mode - 1))) {               /* pixel_art, rainbow, fourier */
                led_mode_pending = false;
                next_led_refresh = make_timeout_time_ms(LED_REFRESH_MS);
            }
        }

        if (mode == MODE_SPECTRUM) {
            spectrum_update();   
        }

        /* Vol+ / Vol-: short press (on release) = volume,
         * long press = next / previous song */
        button_event_t up_evt = button_poll(&btn_up);
        button_event_t down_evt = button_poll(&btn_down);
        if (up_evt == BUTTON_LONG) {
            printf("[BTN] Vol+ long press: next song\n");
            bluetooth_next_track();
        }
        if (down_evt == BUTTON_LONG) {
            printf("[BTN] Vol- long press: previous song\n");
            bluetooth_previous_track();
        }
        bool up = up_evt == BUTTON_SHORT;
        bool down = down_evt == BUTTON_SHORT;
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

#if DEBUG
        /* Serial stats */
        if (time_reached(next_stats)) {
            next_stats = make_timeout_time_ms(5000);
            audio_print_stats();
            led_print_stats();
            printf("[STATS] loop worst case %u ms (iteration %u)\n", worst_case / 1000, wc_iteration);
            printf("[STATS] loop average case %u ms (iteration %u)\n", average_case / 1000, average_iteration);
            //printf("[STATS] loop current case %u ms (iteration %u)\n", current_run / 1000, iteration);
            //I2S buffer holds 4, 256 samples each = 4 * 256 * 4 bytes = 4 KB, so the loop must run faster than 4 KB / (44100 samples/sec * 4 bytes/sample) = 23 ms
            // 46ms now
        }

        /* Measure the time it takes to run the loop */
        current_run = time_us_32() - loop_start;
        if (current_run > worst_case) {
            worst_case = current_run;
            wc_iteration = iteration;
        }

        if(current_run > 23000) {
            printf("[STATS] loop current case %u ms (iteration %u) exceeds 23 ms\n", current_run / 1000, iteration);
        }

        average_case = (uint32_t)(((uint64_t)average_case * average_iteration + current_run) / (average_iteration + 1));
        average_iteration++;
        iteration++;
#endif
    }
}
