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
 *   bt_bluetooth.h/bluetooth.c  A2DP sink + AVRCP controller
 *   lcd.h/.c          LCD driver, what text goes on it, UTF-8 -> ASCII song title
 *   buttons.h/.c      debounced buttons
 *   led_matrix.h/.c   WS2812 matrix via PIO + DMA
 *   spectrum.h/.c     FFT of the playing audio -> bars on the LED matrix
 *   wifi.h/.c         joins the Wi-Fi network without blocking (core 1)
 *   webserver.h/.c    web page + /status, /mode, /pixels routes (lwIP IRQ)
 *   event_log.h/.c    printf that is safe from interrupts; the main loop prints it
 *
 * Each lives in its own folder, ../Components/<name>/ (config.h is in ../Components/config/),
 * so every project uses the same copy.
 */

#include <stdio.h>
#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"
#include "pico/multicore.h"
#include "pico/flash.h"

#include "config.h"
#include "app_state.h"
#include "audio.h"
#include "bt_bluetooth.h"
#include "lcd.h"
#include "buttons.h"
#include "led_matrix.h"
#include "spectrum.h"
#include "wifi.h"
#include "webserver.h"
#include "event_log.h"

/* Core 1: joins Wi-Fi, then starts the web server. The Demo keeps running
 * (Bluetooth, LCD, LEDs) if either fails; the log says why. */
static void webserver_core1(void) {
    /* Let core 0 pause this core while it writes flash. BTstack saves each
     * phone's pairing key to flash; without this the write is refused, the
     * key is lost, and the phone has to "forget" the speaker to reconnect. */
    flash_safe_execute_core_init();

    wifi_start(WIFI_SSID, WIFI_PASSWORD);           /* CYW43 was initialized by core 0 */

    while (wifi_poll() == WIFI_CONNECTING) {
        /* Nothing time-critical here: lwIP runs in core 0's background IRQ.
         * Sleeping keeps core 1 from hammering the shared async-context lock. */
        sleep_ms(100);
    }

    /* Tried once: webserver_start() only fails if lwIP is out of memory,
     * which a retry won't fix */
    if (wifi_poll() == WIFI_CONNECTED && webserver_start()) {
        wifi_ip = wifi_ip_address();    /* shown on the LCD when there is no song title */
    } else {
        event_log("[WIFI] Continuing without the web server\n");
    }

    /* Done: core 1 is free for other work from here (see TODO.md) */
    while (true) {
        // printf("Wifi IP: %u.%u.%u.%u\n",
        //        (unsigned)(wifi_ip & 0xFF), (unsigned)((wifi_ip >> 8) & 0xFF),
        //        (unsigned)((wifi_ip >> 16) & 0xFF), (unsigned)((wifi_ip >> 24) & 0xFF));
        sleep_ms(1000);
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

    /* Draw the current mode's first frame (true at startup, so mode 1 shows right away) */
    bool led_mode_pending = true;
    absolute_time_t next_led_refresh = get_absolute_time();

    absolute_time_t next_display = get_absolute_time();
#if APP_DEBUG_STATS
    /* Audio queued in the I2S buffers (~46 ms with 8 x 256 frames at 44.1 kHz).
     * A loop pass longer than this lets the speakers run dry. */
    #define I2S_QUEUE_US ((uint32_t)(NUM_I2S_BUFFERS * SAMPLES_PER_BUFFER * 1000000ull / SAMPLE_RATE))
    /* Running average weight: each pass moves the average 1/2^AVG_SHIFT of the way */
    #define AVG_SHIFT 6

    absolute_time_t next_stats = make_timeout_time_ms(5000);
    uint32_t loop_start, current_run;
    uint32_t worst_case = 0, wc_iteration = 0;
    uint32_t iteration = 0;      /* only a label for the printouts; wrapping is harmless */
    uint32_t average_scaled = 0; /* running average in us, times 2^AVG_SHIFT (keeps the fraction) */
#endif

    while (true) { 
#if APP_DEBUG_STATS
        loop_start = time_us_32();
#endif
        pump_audio(pool);           /* feed decoded audio to the speakers */
        event_log_flush();          /* print one message logged from an interrupt, if any */

        /* Buttons and LED Matrix */
        /* Mode: short press (on release) = next mode, long press = play / pause */
        button_event_t mode_evt = button_poll(&btn_mode);
        if (mode_evt == BUTTON_SHORT) {
            int next = app_state_request_next_mode();     /* 1 -> 2 -> 3 -> 1 */
            printf("[BTN] Mode %d\n", next);
        } else if (mode_evt == BUTTON_LONG) {
            printf("[BTN] Mode long press: play/pause\n");
            app_state_request_play_pause();               /* applied below */
        }

        /* Apply a mode change asked for by the button or the web page. This is the
         * only place `mode` is written, so it can't change under us mid-pass. */
        int requested_mode = app_state_take_mode_request();
        if (requested_mode) {
            mode = requested_mode;
            led_mode_pending = true;    /* redraw even if it is the same mode (new canvas) */
        }
        const int current_mode = mode;

        /* Draw the mode's frame: retried every loop until the DMA accepts it,
         * and resent regularly in the static modes so a lost frame fixes itself */
        bool led_refresh = current_mode != MODE_SPECTRUM && time_reached(next_led_refresh);
        if (led_mode_pending || led_refresh) {
            if (set_led_mode((led_mode)(current_mode - 1))) {       /* pixel_art, rainbow, fourier */
                led_mode_pending = false;
                next_led_refresh = make_timeout_time_ms(LED_REFRESH_MS);
            }
        }

        if (current_mode == MODE_SPECTRUM) {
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
        if (up_evt == BUTTON_SHORT) app_state_request_volume_step(+1);
        if (down_evt == BUTTON_SHORT) app_state_request_volume_step(-1);

        /* Apply volume and play/pause asked for by the buttons or the web page.
         * This is the only place `volume` is written. */
        int requested_volume = app_state_take_volume_request();
        if (requested_volume >= 0) {
            volume = requested_volume;
            display_show_volume();
            next_display = get_absolute_time();     /* show it on the LCD right away */
            printf("[VOL] Volume %d\n", volume);
        }
        if (app_state_take_play_pause_request()) {
            bluetooth_toggle_play_pause();          /* takes the BTstack lock itself */
        }

        /* LCD (only writes when the text actually changes) */
        if (time_reached(next_display)) {
            next_display = make_timeout_time_ms(LCD_REFRESH_MS);
            update_display();
        }

#if APP_DEBUG_STATS
        /* Serial stats */
        if (time_reached(next_stats)) {
            next_stats = make_timeout_time_ms(5000);
            audio_print_stats();
            led_print_stats();
            printf("[STATS] loop worst case %lu us (iteration %lu), average %lu us, limit %lu us\n",
                   (unsigned long)worst_case, (unsigned long)wc_iteration,
                   (unsigned long)(average_scaled >> AVG_SHIFT), (unsigned long)I2S_QUEUE_US);
        }

        /* Measure the time it takes to run the loop */
        current_run = time_us_32() - loop_start;
        if (current_run > worst_case) {
            worst_case = current_run;
            wc_iteration = iteration;
        }

        if (current_run > I2S_QUEUE_US) {
            printf("[STATS] loop pass took %lu us (iteration %lu), longer than the %lu us of queued audio\n",
                   (unsigned long)current_run, (unsigned long)iteration, (unsigned long)I2S_QUEUE_US);
        }

        /* Exponential running average: no counter to overflow and no division.
         * Signed so the step can be negative when this pass was faster than average. */
        average_scaled += (int32_t)current_run - (int32_t)(average_scaled >> AVG_SHIFT);
        iteration++;
#endif
    }
}
