/*
 * LCD: everything that writes to the 16x2 HD44780 LCD behind a PCF8574 I2C expander.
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
#include "app_state.h"
#include "event_log.h"
#include "lcd.h"

/* ========================================================================
 * Driver
 * ======================================================================== */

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
static bool    lcd_resync_needed;              /* a write failed part-way: the LCD may be out of step */

/*
 * The timeout is per byte, not per line. The main loop can be interrupted
 * for several ms in the middle of a line (BTstack, the web server, a flash
 * write). The I2C hardware simply holds the bus while it waits, so that is
 * harmless, but a whole-line timeout used to expire and cut the line off
 * part-way. That left the LCD halfway through a byte in 4-bit mode, and
 * every later character came out as garbage.
 */
static void pcf_write(uint8_t value) {
    i2c_write_timeout_per_char_us(LCD_I2C, lcd_addr, &value, 1, false, LCD_I2C_BYTE_TIMEOUT_US);
}

/* Used only by the setup sequence (lcd_configure), which needs real delays */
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

/*
 * Puts the LCD into 4-bit mode and sets it up, without clearing it.
 * The 0x3, 0x3, 0x3, 0x2 nibble sequence brings it back into step from any
 * state, including halfway through a byte after an interrupted write.
 */
static void lcd_configure(void) {
    lcd_write_nibble_slow(0x03, 0);
    sleep_ms(5);
    lcd_write_nibble_slow(0x03, 0);
    sleep_us(150);
    lcd_write_nibble_slow(0x03, 0);
    lcd_write_nibble_slow(0x02, 0);

    lcd_command_slow(LCD_CMD_FUNCTION_SET);
    lcd_command_slow(LCD_CMD_DISPLAY_ON);
    lcd_command_slow(LCD_CMD_ENTRY_MODE);
}

void lcd_print_line(int row, const char *text) {
    if (!time_reached(lcd_retry_at)) return;                 /* recovering from an error */

    if (lcd_resync_needed) {
        lcd_resync_needed = false;
        lcd_configure();                                     /* ~6 ms, only after an error */
        memset(lcd_shadow, 0, sizeof lcd_shadow);            /* screen unknown: redraw both lines */
    }

    char line[17];
    snprintf(line, sizeof line, "%-16.16s", text);
    if (memcmp(line, lcd_shadow[row], 16) == 0) return;      /* nothing to do */

    uint8_t buf[17 * 4];
    int n = lcd_append_byte(buf, 0, LCD_CMD_SET_DDRAM | (row == 0 ? 0x00 : 0x40), 0);
    for (int i = 0; i < 16; i++) {
        n = lcd_append_byte(buf, n, (uint8_t)line[i], LCD_RS);
    }

    int ret = i2c_write_timeout_per_char_us(LCD_I2C, lcd_addr, buf, (size_t)n, false,
                                            LCD_I2C_BYTE_TIMEOUT_US);
    if (ret == n) {
        memcpy(lcd_shadow[row], line, sizeof line);
    } else {
        if (++lcd_fail_count <= 5) {
            printf("[LCD] I2C write to 0x%02X failed (ret=%d)\n", lcd_addr, ret);
        }
        lcd_resync_needed = true;    /* part of the line may have reached the LCD */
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

    lcd_configure();
    lcd_command_slow(LCD_CMD_CLEAR);

    memset(lcd_shadow, ' ', sizeof lcd_shadow);   /* screen is blank after clear */
    lcd_retry_at = get_absolute_time();
}

/* ========================================================================
 * Display contents: decides what text goes on each LCD line
 * ======================================================================== */

static bool volume_visible;
static absolute_time_t volume_hide_at;

void display_show_volume(void) {
    volume_visible = true;
    volume_hide_at = make_timeout_time_ms(VOLUME_SHOW_MS);
}

/* Fills out[17] with the 16-character window of title to show now.
 * changed_at is when the title last changed (the scroll starts from there). */
static void title_window(char *out, const char *title, absolute_time_t changed_at) {
    int len = (int)strlen(title);
    if (len <= 16) {
        snprintf(out, 17, "%s", title);
        return;
    }

    /* Long title: scroll it, pausing briefly at the start of each pass */
    const int gap = (int)strlen(SCROLL_GAP);
    const int cycle = len + gap;
    int step = (int)(absolute_time_diff_us(changed_at, get_absolute_time()) /
                     (SCROLL_STEP_MS * 1000));
    int pos = step % (cycle + SCROLL_HOLD);
    pos = pos < SCROLL_HOLD ? 0 : pos - SCROLL_HOLD;

    for (int i = 0; i < 16; i++) {
        int k = (pos + i) % cycle;
        out[i] = k < len ? title[k] : SCROLL_GAP[k - len];
    }
    out[16] = '\0';
}

void update_display(void) {
    char line[17];

    /* The title is written from the BTstack interrupt: take a consistent copy */
    static char title[TITLE_MAX + 1];
    absolute_time_t title_changed_at;
    app_state_get_title(title, &title_changed_at);

    snprintf(line, sizeof line, "Mode %d", mode);
    lcd_print_line(0, line);

    if (volume_visible && time_reached(volume_hide_at)) {
        volume_visible = false;
    }

    if (volume_visible) {
        snprintf(line, sizeof line, "Volume: %d/%d", volume, VOLUME_MAX);
    } else if (bt_connected && title[0] == '\0' && wifi_ip != 0) {
        /* Connected but no song title: show the address of the web page instead */
        uint32_t ip = wifi_ip;
        snprintf(line, sizeof line, "%u.%u.%u.%u",
                 (unsigned)(ip & 0xFF), (unsigned)((ip >> 8) & 0xFF),
                 (unsigned)((ip >> 16) & 0xFF), (unsigned)((ip >> 24) & 0xFF));
    } else if (!bt_connected) {
        snprintf(line, sizeof line, "Waiting for BT");
    } else if (title[0] == '\0') {
        snprintf(line, sizeof line, "BT connected");
    } else {
        title_window(line, title, title_changed_at);
    }
    lcd_print_line(1, line);
}

/* ========================================================================
 * Song title (from AVRCP metadata), converted to LCD-safe ASCII
 * ======================================================================== */

/*
 * Titles arrive as UTF-8. The LCD only has ASCII, so curly quotes are
 * replaced with straight ones and any other non-ASCII character with '?'.
 */
void set_song_title(const uint8_t *utf8, int len) {
    /* Converted into a local copy first, then stored in one locked step,
     * so the display never sees a half-written title.
     * Static to keep it off the small IRQ stack (only BTstack calls this, one at a time). */
    static char title[TITLE_MAX + 1];
    int n = 0;
    for (int i = 0; i < len && n < TITLE_MAX; i++) {
        uint8_t c = utf8[i];
        if (c >= 0x20 && c < 0x7F) {
            title[n++] = (char)c;
        } else if (c == 0xE2 && i + 2 < len && utf8[i + 1] == 0x80 &&
                   utf8[i + 2] >= 0x98 && utf8[i + 2] <= 0x9D) {
            title[n++] = utf8[i + 2] <= 0x9B ? '\'' : '"';   /* ' ' or " " */
            i += 2;
        } else if (c >= 0xC0) {
            title[n++] = '?';      /* start of another multi-byte character */
        }
        /* 0x80-0xBF (continuation bytes) and control characters are skipped */
    }
    title[n] = '\0';
    app_state_set_title(title);
    event_log("[AVRCP] Now playing: %s\n", title);   /* called from the BTstack IRQ */
}

void clear_song_title(void) {
    app_state_set_title("");
}
