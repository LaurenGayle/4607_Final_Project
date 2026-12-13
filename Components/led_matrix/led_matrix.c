/*
 * LED matrix (WS2812, driven by PIO + DMA).
 */
#include <assert.h>
#include <stdio.h>
#include "pico/stdlib.h"
#include "hardware/pio.h"
#include "hardware/dma.h"
#include "hardware/clocks.h"
#include "config.h"
#include "led_matrix.h"
#include "app_state.h"
#include "spectrum.h"

/* App modes (config.h, 1..NUM_MODES) map onto led_mode as (led_mode)(mode - 1),
 * see set_led_mode() callers. Keep the two lists in step. */
static_assert(NUM_MODES == NUM_LED_MODES, "NUM_MODES (config.h) must equal NUM_LED_MODES (led_matrix.h)");
static_assert(MODE_SPECTRUM - 1 == fourier, "MODE_SPECTRUM (config.h) must be the mode number of led_mode fourier");
static_assert(NUM_LEDS == LED_WIDTH * LED_HEIGHT, "NUM_LEDS must equal LED_WIDTH * LED_HEIGHT");

#define RAINBOW_PERIOD_MS 3000   /* time for the rainbow to scroll one full cycle */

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

/* Draws pixel_canvas (app_state.c): the creeper face by default, or whatever was
 * painted on the web page. Canvas row 0 is the top of the matrix and y = 0 is
 * the bottom, so the row index is flipped. */
bool led_mode_pixel_art(void) {
    /* The web server paints the canvas from an IRQ: draw from a consistent copy,
     * so a frame never shows half of an edit */
    static uint8_t canvas[LED_HEIGHT][LED_WIDTH][3];
    pixel_canvas_copy(canvas);

    for (int row = 0; row < LED_HEIGHT; row++) {
        for (int col = 0; col < LED_WIDTH; col++) {
            const uint8_t *px = canvas[row][col];
            led_set_pixel(col, LED_HEIGHT - 1 - row, px[0], px[1], px[2]);
        }
    }
    return led_show();
}

/* hue 0-255 -> fully saturated RGB */
static void hue_to_rgb(uint8_t hue, uint8_t *r, uint8_t *g, uint8_t *b) {
    uint8_t region = hue / 43;
    uint8_t rem = (hue - region * 43) * 6;   /* 0..252 */
    switch (region) {
        case 0:  *r = 255;       *g = rem;       *b = 0;         break;
        case 1:  *r = 255 - rem; *g = 255;       *b = 0;         break;
        case 2:  *r = 0;         *g = 255;       *b = rem;       break;
        case 3:  *r = 0;         *g = 255 - rem; *b = 255;       break;
        case 4:  *r = rem;       *g = 0;         *b = 255;       break;
        default: *r = 255;       *g = 0;         *b = 255 - rem; break;
    }
}


/* Call every loop while in rainbow mode. Returns true when a frame was sent. */
bool led_mode_rainbow(void) {
    if (!led_ready()) return false;   /* previous frame still going out */

    /* Time-based phase, so the speed doesn't depend on how often you call this */
    uint32_t ms = to_ms_since_boot(get_absolute_time());
    uint8_t phase = ((ms % RAINBOW_PERIOD_MS) * 256) / RAINBOW_PERIOD_MS;

    for (int x = 0; x < LED_WIDTH; x++) {
        for (int y = 0; y < LED_HEIGHT; y++) {
            /* x + y makes diagonal bands; use just x for vertical bands */
            uint8_t hue = ((x + y) * 256) / (LED_WIDTH + LED_HEIGHT) - phase;
            uint8_t r, g, b;
            hue_to_rgb(hue, &r, &g, &b);
            led_set_pixel(x, y, r, g, b);
        }
    }
    return led_show();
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

/* The PIO is chosen at run time because I2S and the wireless chip use PIOs too */
void led_init(void) {
    pixel_canvas_reset();   /* mode 1 starts out showing the creeper */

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
