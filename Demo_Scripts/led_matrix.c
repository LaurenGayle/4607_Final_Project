/*
 * LED matrix (WS2812, driven by PIO + DMA).
 */
#include <stdio.h>
#include "pico/stdlib.h"
#include "hardware/pio.h"
#include "hardware/dma.h"
#include "hardware/clocks.h"
#include "config.h"
#include "led_matrix.h"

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
static uint32_t led_frame[NUM_LEDS];   /* one word per LED, GRB in the top 24 bits */

const color_t led_colors[NUM_LED_COLORS] = {
    { "Red",    255,   0,   0 },
    { "Orange", 255,  80,   0 },
    { "Yellow", 255, 200,   0 },
    { "Green",    0, 255,   0 },
    { "Cyan",     0, 255, 255 },
    { "Blue",     0,   0, 255 },
    { "Purple", 140,   0, 255 },
    { "Pink",   255,   0, 120 },
};

/* The PIO is chosen at run time because I2S and the wireless chip use PIOs too */
void led_init(void) {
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

void led_fill(const color_t *color) {
    if (led_dma < 0 || dma_channel_is_busy(led_dma)) return;

    uint32_t r = color->r * BRIGHTNESS / 255;
    uint32_t g = color->g * BRIGHTNESS / 255;
    uint32_t b = color->b * BRIGHTNESS / 255;
    uint32_t grb = (g << 24) | (r << 16) | (b << 8);   /* WS2812 order, left-aligned */

    for (int i = 0; i < NUM_LEDS; i++) led_frame[i] = grb;
    dma_channel_transfer_from_buffer_now(led_dma, led_frame, NUM_LEDS);
}
