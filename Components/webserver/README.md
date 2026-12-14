# Web Server Component

## Description

The web server lets a phone or laptop on the same Wi-Fi network control the speaker from a browser. It listens on port 80 using lwIP's raw TCP API and serves a control page (`frontend/index.html`, compiled into the firmware) plus a small JSON API. From the page you can change the LED mode, set the volume, play/pause, and paint the pixel-art canvas.

Its callbacks run in lwIP's interrupt, so it never changes state directly. It posts requests to `app_state` and logs with `event_log`.

### Routes

| Method | Path | What it does |
|---|---|---|
| GET | `/`, `/index.html` | The control page. |
| GET | `/status` | JSON: mode, volume, Bluetooth connection, playing, song title, canvas version, uptime. |
| POST | `/mode` | Switch to the next LED mode (like the Mode button). |
| POST | `/volume` | Body `up`, `down` or a number from 0 to `VOLUME_MAX`. |
| POST | `/playpause` | Play/pause the connected phone. Returns 409 if none is connected. |
| GET | `/pixels` | The whole canvas as hex `RRGGBB...`, row by row. |
| POST | `/pixels/set` | Body `IIRRGGBB...` (pixel index and color, up to 64 pixels per request). Switches to mode 1. |
| POST | `/pixels/reset` | Restore the default creeper face. Switches to mode 1. |

### Safety

- Actions are POST-only (a GET gets 405).
- A POST from another website (its `Origin` doesn't match `Host`) gets 403, so other pages can't control the speaker.
- Idle connections are closed after about 4 seconds, so they can't use up the connection slots.
- The canvas has a version number that goes up with each change, so a page can tell when someone else has drawn and fetch the new picture.

### Pixel Art Mode Breakdown

A painted pixel goes from the browser to the LED matrix in five stages:

```
Browser grid ──POST /pixels/set──▶ webserver.c (lwIP IRQ, core 0)
                                       │ pixel_canvas_set()  [locked]
                                       ▼
                                app_state.c  pixel_canvas[16][16][3] + version++
                                       │ app_state_request_mode(1)
                                       ▼
                         main loop (Demo_Scripts.c) ─▶ led_mode_pixel_art()
                                       │ pixel_canvas_copy()  [locked]
                                       ▼
                     led_matrix.c: led_draw[] ─▶ led_frame[] ─DMA─▶ PIO ─▶ GPIO 16 ─▶ LEDs
```

#### 1. Browser: painting and batching ([frontend/index.html](frontend/index.html))

- The page keeps a local copy of the canvas, `pixels[256]`, as `"#rrggbb"` strings. Index = `row * 16 + col`, with row 0 at the top.
- `paintAt()` colors the cell on screen right away. `queue(i)` then adds the index to the `dirty` set and calls `pump()`.
- `pump()` sends one request at a time. It takes up to `BATCH` (64) dirty pixels, encodes each one as 8 hex characters `IIRRGGBB` (for example `1aff0000` = pixel 26, red), joins them into one body and POSTs it to `/pixels/set`. A fast drag therefore becomes a few requests instead of one per pixel.
- If a request fails, its pixels go back into `dirty` and the page retries after 1 second.

#### 2. Web server: receiving and parsing ([webserver.c](webserver.c))

- `recv_cb()` collects TCP segments into the connection's request buffer. `try_handle_request()` waits until the headers and the full `Content-Length` body have arrived, then calls `route()`.
- `route()` checks that the request is a POST from the same origin. Otherwise it replies 405 or 403.
- `pixels_set()` reads the body 8 characters at a time. Every character must be hex, every index must be below 256, and there can be at most `PIXELS_PER_REQUEST` (64) groups. If anything is wrong it replies 400 and changes nothing.
- The parsed `{index, r, g, b}` updates go to `pixel_canvas_set()` as one batch. `show_canvas()` then asks for mode 1, and the reply is `{"ok":true,"set":n,"version":V}`.

All of this runs in lwIP's interrupt on core 0, so the web server never draws to the LEDs itself. It only updates shared state and posts a request.

#### 3. Shared canvas ([app_state.c](../app_state/app_state.c))

- `pixel_canvas[16][16][3]` holds the picture as RGB, with row 0 at the top.
- `pixel_canvas_set()` writes the whole batch inside a critical section and increments `pixel_canvas_version` once, so nothing ever sees half a batch.
- `pixel_canvas_copy()` takes a consistent snapshot under the same lock. The LED code and `GET /pixels` both read the canvas this way.
- `pixel_canvas_reset()` restores the default 8×8 creeper face, scaled to fill the matrix.

#### 4. Main loop: picking up the change ([Demo_Scripts.c](../../Demo_Scripts/Demo_Scripts.c))

- `app_state_take_mode_request()` returns the pending mode 1. The loop sets `mode` and marks a redraw as pending, so it redraws even if pixel art was already showing.
- `set_led_mode(pixel_art)` calls `led_mode_pixel_art()`. If the previous frame is still being sent, the loop tries again on its next pass.
- Pixel art is also redrawn every `LED_REFRESH_MS`, so a lost frame fixes itself.

#### 5. LED driver: canvas to light ([led_matrix.c](../led_matrix/led_matrix.c))

- `led_mode_pixel_art()` copies the canvas and calls `led_set_pixel(col, LED_HEIGHT - 1 - row, r, g, b)` for each pixel. The row is flipped because the driver's y = 0 is the bottom row.
- `led_set_pixel()` scales the color by `BRIGHTNESS` and packs it as GRB, the byte order WS2812 LEDs expect (`pack_grb()`). `led_index()` maps (x, y) to the LED's position along the data line, which handles the serpentine wiring. The result goes into the back buffer `led_draw[]`.
- `led_show()` copies `led_draw[]` into `led_frame[]` and starts a DMA transfer into the PIO's FIFO. The PIO program sends 24 bits per LED at 800 kHz on `LED_PIN`. The next frame isn't started until this one has finished and the LEDs' latch (reset) gap has passed.

#### Keeping several browsers in sync

- Each `/pixels/set` reply includes the new canvas `version`. If it isn't exactly one more than the version the page last saw, someone else drew in between. The page then fetches `GET /pixels` (all 256 pixels as one `RRGGBB...` string).
- `applyCanvas()` updates the grid from that fetch. It skips pixels the page hasn't sent yet and briefly flashes the pixels someone else changed.
- The page also polls `/status` every second, and its `version` field shows other people's edits even when this page isn't drawing.
- `POST /pixels/reset` restores the creeper and replies with the full canvas, in the same format as `GET /pixels`.

#### Build-time check

`webserver.c` uses `static_assert` to check that the page's JavaScript constants `BATCH` and `N` (copied out of `index.html` by `components.cmake`) match `PIXELS_PER_REQUEST` and `LED_WIDTH`/`LED_HEIGHT`. If the page and the firmware disagree, the build fails.

## Important Functions

| Function | What it does |
|---|---|
| `webserver_start()` | Starts listening for HTTP connections. Call once, after Wi-Fi is connected, from thread context (not from an lwIP callback). Returns false if lwIP ran out of memory or the port is taken. |

The app must link an lwIP CYW43 arch library (`pico_cyw43_arch_lwip_*`).
