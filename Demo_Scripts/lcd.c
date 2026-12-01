/*
 * LCD driver: 16x2 HD44780 behind a PCF8574 I2C expander.
 *
 * PCF8574 bit layout on the common backpack:
 *   P0 = RS, P1 = RW, P2 = EN, P3 = backlight, P4..P7 = D4..D7
 * The LCD runs in 4-bit mode, so every byte is sent as two nibbles.
 *
 * A whole line is sent in ONE I2C transaction (~6 ms at 100 kHz). Each I2C
 * byte takes ~90 us, which is longer than the EN pulse and the LCD's
 * command time, so no extra delays are needed between characters.
 */
#include <stdio.h>
#include <string.h>
#include "pico/stdlib.h"
#include "hardware/i2c.h"
#include "config.h"
#include "lcd.h"

#define LCD_RS         0x01
#define LCD_EN         0x04
#define LCD_BACKLIGHT  0x08

#define LCD_CMD_CLEAR        0x01
#define LCD_CMD_ENTRY_MODE   0x06  /* cursor moves right, no display shift */
#define LCD_CMD_DISPLAY_ON   0x0C  /* display on, cursor off, blink off */
#define LCD_CMD_FUNCTION_SET 0x28  /* 4-bit bus, 2 lines, 5x8 font */
#define LCD_CMD_SET_DDRAM    0x80

static uint8_t lcd_addr = LCD_ADDR;
static char    lcd_shadow[2][17];              /* what is currently on screen */
static absolute_time_t lcd_retry_at;           /* skip writes until this time after an error */
static uint32_t lcd_fail_count;

static void pcf_write(uint8_t value) {
    i2c_write_timeout_us(LCD_I2C, lcd_addr, &value, 1, false, 10000);
}

/* Used only during the init sequence, which needs real delays */
static void lcd_write_nibble_slow(uint8_t nibble, uint8_t rs) {
    uint8_t data = (uint8_t)((nibble << 4) | rs | LCD_BACKLIGHT);
    pcf_write(data | LCD_EN);
    sleep_us(1);
    pcf_write(data);
    sleep_us(50);
}

static void lcd_command_slow(uint8_t cmd) {
    lcd_write_nibble_slow(cmd >> 4, 0);
    lcd_write_nibble_slow(cmd & 0x0F, 0);
    if (cmd == LCD_CMD_CLEAR) sleep_ms(2);
}

/* Adds one LCD byte (2 nibbles x EN high/low = 4 I2C bytes) to buf */
static int lcd_append_byte(uint8_t *buf, int n, uint8_t byte, uint8_t rs) {
    uint8_t hi = (uint8_t)((byte & 0xF0) | rs | LCD_BACKLIGHT);
    uint8_t lo = (uint8_t)((byte << 4) | rs | LCD_BACKLIGHT);
    buf[n++] = hi | LCD_EN;
    buf[n++] = hi;
    buf[n++] = lo | LCD_EN;
    buf[n++] = lo;
    return n;
}

void lcd_print_line(int row, const char *text) {
    char line[17];
    snprintf(line, sizeof line, "%-16.16s", text);
    if (memcmp(line, lcd_shadow[row], 16) == 0) return;      /* nothing to do */
    if (!time_reached(lcd_retry_at)) return;                 /* recovering from an error */

    uint8_t buf[17 * 4];
    int n = lcd_append_byte(buf, 0, LCD_CMD_SET_DDRAM | (row == 0 ? 0x00 : 0x40), 0);
    for (int i = 0; i < 16; i++) {
        n = lcd_append_byte(buf, n, (uint8_t)line[i], LCD_RS);
    }

    int ret = i2c_write_timeout_us(LCD_I2C, lcd_addr, buf, (size_t)n, false, 20000);
    if (ret == n) {
        memcpy(lcd_shadow[row], line, sizeof line);
    } else {
        if (++lcd_fail_count <= 5) {
            printf("[LCD] I2C write to 0x%02X failed (ret=%d)\n", lcd_addr, ret);
        }
        lcd_retry_at = make_timeout_time_ms(LCD_RETRY_MS);
    }
}

/* Finds the backpack: LCD_ADDR first, then the PCF8574 / PCF8574A address ranges */
static void lcd_find_address(void) {
    uint8_t dummy;
    if (i2c_read_timeout_us(LCD_I2C, LCD_ADDR, &dummy, 1, false, 5000) >= 0) {
        lcd_addr = LCD_ADDR;
        printf("[LCD] Found at 0x%02X\n", lcd_addr);
        return;
    }
    for (int addr = 0x20; addr <= 0x3F; addr++) {
        if (addr == 0x28) addr = 0x38;       /* skip the gap between the two ranges */
        if (i2c_read_timeout_us(LCD_I2C, (uint8_t)addr, &dummy, 1, false, 5000) >= 0) {
            lcd_addr = (uint8_t)addr;
            printf("[LCD] Found at 0x%02X\n", lcd_addr);
            return;
        }
    }
    printf("[LCD] Not found on the I2C bus - check wiring. Using 0x%02X anyway.\n", lcd_addr);
}

void lcd_init(void) {
    i2c_init(LCD_I2C, 100 * 1000);   /* 100 kHz (PCF8574 maximum) */
    gpio_set_function(LCD_SDA_PIN, GPIO_FUNC_I2C);
    gpio_set_function(LCD_SCL_PIN, GPIO_FUNC_I2C);
    /* No internal pull-ups: the backpack has its own on SDA/SCL. */

    sleep_ms(50);                    /* LCD power-up time */
    lcd_find_address();

    /* Standard HD44780 reset sequence to force 4-bit mode */
    lcd_write_nibble_slow(0x03, 0);
    sleep_ms(5);
    lcd_write_nibble_slow(0x03, 0);
    sleep_us(150);
    lcd_write_nibble_slow(0x03, 0);
    lcd_write_nibble_slow(0x02, 0);

    lcd_command_slow(LCD_CMD_FUNCTION_SET);
    lcd_command_slow(LCD_CMD_DISPLAY_ON);
    lcd_command_slow(LCD_CMD_CLEAR);
    lcd_command_slow(LCD_CMD_ENTRY_MODE);

    memset(lcd_shadow, ' ', sizeof lcd_shadow);   /* screen is blank after clear */
    lcd_retry_at = get_absolute_time();
}
