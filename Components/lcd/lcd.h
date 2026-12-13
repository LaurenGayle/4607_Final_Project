/*
 * LCD: everything that writes to the 16x2 HD44780 LCD behind a PCF8574 I2C expander.
 *
 *   Driver        - I2C setup and writing whole lines to the screen
 *   Display       - decides what text goes on each line:
 *                     line 1: "Mode N"
 *                     line 2: song title (scrolls if longer than 16 characters), or
 *                             "Volume: N/10" for a few seconds after Vol+ / Vol- is pressed, or
 *                             the Pico's IP address when BT is connected but there is no song title
 *                             (once Wi-Fi is up; "Waiting for BT" until a phone connects)
 *   Song title    - converts the AVRCP song title (UTF-8) to LCD-safe ASCII.
 *                   The title itself lives in app_state (app_state_set_title / _get_title).
 *                   set_song_title() and clear_song_title() are safe to call from the BTstack IRQ.
 */
#ifndef DEMO_LCD_H
#define DEMO_LCD_H

#include <stdint.h>

/* ---- Driver ---- */

/* Sets up I2C, finds the backpack's address and initialises the LCD. */
void lcd_init(void);

/* Writes a full 16-character line (padded with spaces), only if it changed.
 * row is 0 or 1. */
void lcd_print_line(int row, const char *text);

/* ---- Display contents ---- */

/* Shows the volume on line 2 for VOLUME_SHOW_MS. */
void display_show_volume(void);

/* Recomputes both lines and sends any changes to the LCD. */
void update_display(void);

/* ---- Song title ---- */

/* Stores a UTF-8 title as ASCII: curly quotes -> straight, other non-ASCII -> '?' */
void set_song_title(const uint8_t *utf8, int len);

/* Clears the title (e.g. on disconnect). */
void clear_song_title(void);

#endif /* DEMO_LCD_H */
