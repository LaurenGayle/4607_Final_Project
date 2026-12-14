# LED Matrix Component

## Description

The LED matrix component drives the 16x16 WS2812 ("NeoPixel") matrix. A PIO state machine generates the WS2812 signal and DMA feeds it the pixel data, so sending a frame doesn't hold up the CPU.

Drawing uses a back buffer: set pixels, then call `led_show()` to send the whole frame. Coordinates are `x` = 0 (left) to 15, `y` = 0 (bottom) to 15. The wiring layout (serpentine, flipped and so on) is handled for you using the settings in `config.h`, and colors are scaled by `BRIGHTNESS` to limit current draw.

The matrix has three modes, chosen with the Mode button or the web page:

| Mode | `led_mode` | What it shows |
|---|---|---|
| 1 | `pixel_art` | The pixel-art canvas painted from the web page (stored in `app_state`). |
| 2 | `rainbow` | A scrolling rainbow. |
| 3 | `fourier` | The audio spectrum (drawn by the spectrum component). |

## Important Functions

| Function | What it does |
|---|---|
| `led_init()` | Claims a free PIO state machine and DMA channel. Call after `audio_init()`, so I2S gets its fixed PIO/DMA first. |
| `led_clear()` | Clears the back buffer. |
| `led_set_pixel(x, y, r, g, b)` | Sets one pixel in the back buffer. Out-of-range pixels are ignored. |
| `led_show()` | Sends the back buffer to the matrix. Returns false (and keeps the drawing) if the previous frame is still going out. |
| `set_led_mode(mode)` | Draws one frame of the given mode. |
| `led_mode_pixel_art()` / `led_mode_rainbow()` | Draw the pixel-art canvas or the rainbow. |
| `led_print_stats()` | Prints frame counters over serial, to tell lost frames from frames never sent. |
