# LCD Component

## Description

The LCD component drives the 16x2 character LCD (HD44780 behind a PCF8574 I2C backpack) and decides what it shows:

- **Line 1:** `Mode N`
- **Line 2:** one of
  - `Volume: N/10` for a few seconds (`VOLUME_SHOW_MS`) after Vol+ or Vol- is pressed
  - the song title, scrolling if it is longer than 16 characters
  - the Pico's IP address when Bluetooth is connected but there is no title (once Wi-Fi is up)
  - `Waiting for BT` until a phone connects

The driver tries I2C address `0x27`, then `0x3F`, and only rewrites a line when its text changes. Song titles arrive from AVRCP as UTF-8 and are converted to characters the LCD can show (curly quotes become straight quotes; other non-ASCII characters become `?`). The title itself is stored in `app_state`.

## Important Functions

| Function | What it does |
|---|---|
| `lcd_init()` | Sets up I2C, finds the backpack's address and initialises the LCD. |
| `lcd_print_line(row, text)` | Writes a full 16-character line (padded with spaces) to row 0 or 1, only if it changed. |
| `update_display()` | Works out both lines and sends any changes to the LCD. Call regularly from the main loop. |
| `display_show_volume()` | Shows the volume on line 2 for `VOLUME_SHOW_MS`. |
| `set_song_title(utf8, len)` | Converts a UTF-8 title to LCD-safe ASCII and stores it. Safe to call from the BTstack interrupt. |
| `clear_song_title()` | Clears the title, for example on disconnect. |
