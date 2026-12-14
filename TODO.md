# TODO

Code review notes for the Bluetooth speaker / LED matrix project, last updated 2026-12-14.
Open work is at the top, grouped by area. Finished items are summarized in [✅ Done](#-done) at the bottom.

Build status: the Demo, `Bluetooth_Test`, `WiFi_Test` and `LED_Matrix_Modes_Test` build. The only known warning is `led_matrix.h` declaring `static bool led_ready(void)` (see below).

---

## 🔲 Open

### 🔍 New code-review findings (2026-12-14)

- [x] **Medium: core 1 repeatedly prints the IP address instead of remaining idle.**
      [Demo_Scripts.c:78-84](Demo_Scripts.c#L78-L84) has a `printf()` loop on core 1 every second. The README and
      the TODO architecture describe core 1 as only bringing up Wi-Fi and starting the web server, and serial
      output should use `event_log()` for component/context diagnostics. Remove this hot loop or replace it with
      a one-time event-log message; otherwise core 1 competes for stdio unnecessarily and the behavior contradicts
      the documented core split.
- [ ] **Medium: the web route parser has no maximum-size check for `strtol()`/`strtoul()` inputs.**
      `/volume` and the `Content-Length` parsing in [webserver.c](Components/webserver/webserver.c) accept arbitrary
      numeric text already bounded only by the 2048-byte request buffer. A huge decimal can make `strtol()` /
      `strtoul()` set `errno == ERANGE`; the implementation also has no `errno` check and then only clamps some
      volume values. Add an explicit bounded parse helper for both fields, require complete decimal input, and
      reject negative, over-range, or malformed values with `400`.
- [ ] **Medium: malformed `Content-Length` can be treated as an unsized request or over-large request inconsistently.**
      [webserver.c:454-469](Components/webserver/webserver.c#L454-L469) calls `strtoul()` without checking whether
      parsing consumed the whole header value or whether the value overflowed. Reject missing, duplicate,
      non-numeric, negative, and overflowed `Content-Length` values before completing a request. Duplicate
      `Content-Length` headers should be rejected rather than trusting the last parser result.

### 💡 LED matrix

- [ ] **`led_matrix.h` declares `static bool led_ready(void);`** ([led_matrix.h:34](Components/led_matrix/led_matrix.h#L34)).
      Every file that includes it gets a "declared static but never defined" warning. Move the declaration into
      `led_matrix.c` (it's needed there because `led_mode_rainbow` uses it before its definition).
- [ ] **Pixel-art mode builds the whole frame before checking whether the LEDs are free.**
      [led_mode_pixel_art](Components/led_matrix/led_matrix.c#L76-L89) copies the canvas and draws 256 pixels, then
      finds out the previous frame is still sending. In mode 1 that repeats on every loop pass until the LEDs are
      free. Check `led_ready()` first, as `led_mode_rainbow` already does.
- [ ] **Rainbow runs at only 10 fps.** It only redraws on the static-mode refresh, every `LED_REFRESH_MS` (100 ms).
      Give it its own ~33 ms timer, like the spectrum (`SPECTRUM_FRAME_MS`).
- [ ] `led_frames_refused` goes up on every loop pass that retries, so it overstates dropped frames. (Mostly fixed by the pixel-art item above.)

### 🟠 Dual-core

- [ ] **Core 1 doesn't do any real work yet.** lwIP and BTstack run in core 0's background interrupt, so after
      Wi-Fi connects, core 1 only sleeps. The expensive work is all on core 0, alongside audio: the FFT, the LED
      drawing and the blocking LCD I2C writes.
      **Suggestion:** call `wifi_poll()` from core 0's main loop every ~100 ms (it is already a non-blocking state
      machine) and then `webserver_start()`, and give core 1 the visuals:
      - core 0: `pump_audio`, buttons, applying web requests, `event_log_flush`
      - core 1: `spectrum_update`, `set_led_mode` / LED refresh, `update_display` (LCD)

      What has to be passed between the cores:
      - The spectrum samples. `spectrum_add_sample()` is called from `pump_audio()` (core 0), but the FFT would run
        on core 1. Use a double buffer of `SPECTRUM_FFT_SIZE` samples plus a "ready" flag, or `queue_t`
        from `pico/util/queue.h`.
      - `mode`, `volume`, `bt_connected`, the title and the pixel canvas. These are already safe to read from
        another core through `app_state` (single-word `volatile` values, the rest behind its lock).
- [ ] **Optional:** group the `app_state.c` globals into one `app_state_t` struct. The locking is already in place, so this is only tidier.
---

## 🧭 Next steps

1. **Run the hardware checks above.**
2. **Fix the LED matrix items.** They are small, and the first one removes the last build warning.
3. **Move the visuals to core 1** (FFT, LED drawing, LCD), passing the audio samples across with a double buffer or
   `queue_t`.
4. **Measure before and after step 3.** Record worst-case loop time, underruns and `I2S starved` while streaming
   music and using the web page. These numbers are good evidence for the final report.
6. **Web page extras:** next/previous track buttons (same pattern as `/playpause`); optionally save the pixel-art
   canvas to flash so it survives a reboot.
7. **Clean up toward industry standard.**
   - Build with `-Wall -Wextra -Werror` (the files changed on 2026-12-13 are already clean with `-Wall -Wextra`).
   - Add a `.clang-format` and run it once over everything.
   - Use one naming style (e.g. a `module_` prefix on every public function and global).
   - Write Doxygen-style comments in the headers.
   - Keep a short CHANGELOG or tag releases.
8. **Host-side unit tests** (normal `gcc`) for the web server's request parsing and `/pixels/set` (the most valuable:
   they handle network input), the button state machine, the audio ring buffer (including the reset point), the
   spectrum band edges, and `set_song_title()`.

---

## ✅ Done

### Bugs

- [x] **Leaked Wi-Fi password:** the network name and password are in the git-ignored
      `Components/config/wifi_secrets.h` (template: `wifi_secrets.example.h`); `wifi.h` stops the build with
      instructions if it is missing. `WiFi_Test` joins the open campus network and needs none.
- [x] **Loop stats crash after a few hours:** shift-based running average (no division, no counter), limit computed
      from config as `I2S_QUEUE_US`, times printed in µs with `%lu`. `DEBUG` renamed to `APP_DEBUG_STATS`.
- [x] **`mode` written from two places:** the buttons and web server post requests
      (`app_state_request_mode()` / `_next_mode()`); the main loop is the only writer and reads `mode` once per pass.
      Volume and play/pause use the same pattern.
- [x] Core 1 and `audio_init()` racing for the PIO / DMA: `audio_init()` runs first, core 1 launches last.
- [x] Web server no longer overwrites the Bluetooth status LED.
- [x] Core 1 no longer prints the IP 10 times a second; the IP is shown on the LCD.
- [x] **Phones had to "Forget device" every time they reconnected:** BTstack saves each pairing key to flash, but
      the flash write needs core 1 to be pausable, and core 1 never registered itself. The SDK refused the write
      without any error (asserts are off in Release), so no key was saved and the phone's reconnect was rejected.
      Core 1 now calls `flash_safe_execute_core_init()` first ([Demo_Scripts.c](Demo_Scripts/Demo_Scripts.c#L75-L79)).
      Any other code that starts core 1 needs the same call. `Bluetooth_Test` is single-core and was not affected.

### Concurrency

- [x] **Shared state:** one `critical_section_t` in `app_state.c` (set up by a constructor). The title, its
      timestamp and the pixel canvas are private behind accessor functions; single-word flags are `volatile`. Rules
      at the top of `app_state.h`.
- [x] **`printf` in interrupts:** new `event_log` component; interrupt code formats into a 16-line ring and the main
      loop prints one line per pass.
- [x] `led_mode_pending` is a local in `main()`, no longer an `extern` in `config.h`.
- [x] `cyw43_tcpip_link_status()` is called under the lwIP lock (now inside `wifi_poll()`).
- [x] `wifi_start()` protects CYW43 STA mode and async connection calls with
      `cyw43_arch_lwip_begin()` / `cyw43_arch_lwip_end()` before the `wifi_poll()` state machine is run.

### Web server

- [x] CORS headers and the `OPTIONS` handler removed.
- [x] Actions are POST-only (`405` for GET), and a POST whose `Origin` doesn't match `Host` gets `403`.
- [x] The page is streamed from `sent_cb`, so it can be bigger than `TCP_SND_BUF`; a failed `tcp_write` aborts
      instead of sending a bare header.
- [x] Idle connections are aborted after ~4 s (`tcp_poll`); a new connection is refused when all slots are busy.
- [x] `recv_cb` handles `err`; `tcp_close` failures fall back to `tcp_abort`.
- [x] Requests split across TCP segments are collected (up to 2 KB, `431` / `413` if too big).
- [x] `/status` returns mode, volume, BT connected, playing, title (JSON-escaped), version and uptime.
- [x] The page shows the song title and volume and has volume and play/pause buttons (`POST /volume`,
      `POST /playpause`).
- [x] "Anyone on the network can control the speaker" is in the README's Known Limitations.
- [x] `webserver.h` has an include guard and only `webserver_start()`, which does the listen setup with every
      return value checked.
- [x] Wi-Fi connect code moved into a `wifi` component (`wifi_start()` / `wifi_poll()` / `wifi_ip_address()`).
- [x] `lwipopts.h` moved to `Components/config/`. The redundant `CYW43_LWIP=1` was removed. Components link the
      base `pico_cyw43_arch` and each app picks the variant (rules at the top of `components.cmake`).

### Robustness

- [x] `static_assert`s for the mode counts, `NUM_LEDS`, the audio ring size and levels, and the page's `N` /
      `BATCH` / `NUM_MODES` (copied out of `index.html` by CMake), so mismatches fail the build.
- [x] Spectrum bands with zero bins can't happen with the current settings, and `spectrum.c` guards `bins == 0`.
- [x] A stream restart no longer drops new audio: the ring is reset to the head as it was when the reset was
      requested.

### Cleanup

- [x] Pixel-art work committed. `led_fill()`, `led_colors[]` and the `led_mode_fourier` leftovers removed; the
      mode enum moved next to the mode functions.
- [x] `Demo_Scripts.c` header lists every component.
- [x] `.gitattributes` (`* text=auto eol=lf`, binaries marked); `.gitignore` ignores `.DS_Store` / `__MACOSX/`.
- [x] Old tests: `Bluetooth_Test` uses the shared components (Bluetooth only); `WiFi_Test` uses the shared
      `lwipopts.h`; `Web_Server_Test` is archived; `Speaker_Test` and `LCD_Test` stay standalone as hardware
      bring-up tests. LCD_Test's wiring comment fixed.
- [x] README rewritten: Getting Started, tests, the Demo, cores / interrupts and locking rules, web routes, CYW43
      library choice, components.


### 🔌 Hardware checks

The changes below built cleanly but haven't been run on the Pico yet. Check each one once:

- [x] Music plays without new underruns or `I2S starved` counts; the loop stats print sensible µs values.
- [x] Skipping tracks / pausing and resuming on the phone doesn't click or replay audio (stream-restart fix in `audio.c`).
- [x] Mode, Vol+ and Vol− buttons, and a long press for play/pause.
- [x] `[A2DP]` / `[AVRCP]` / `[WIFI]` messages still appear on the serial console (now printed from `event_log`).
- [x] Wi-Fi connects and the IP shows on the LCD; the Demo keeps running if Wi-Fi fails or `wifi_secrets.h` has
      the wrong password.
- [x] Web page: loads fully (it is now bigger than one send buffer), mode, volume and play/pause buttons, "Now
      playing" title, pixel painting, and two browsers staying in sync.
- [x] Leaving a few browser tabs open doesn't stop the page loading (idle-connection timeout).
- [x] The converted `Bluetooth_Test` pairs and plays.
- [x] A paired phone reconnects without "Forget device", both after a disconnect and after power-cycling the Pico
      (pairing-key fix below). Forget the speaker on the phone once after flashing the fix, since its old key
      was never saved on the Pico.


### Before this review

- [x] Init order: `audio_init()` → `cyw43_arch_init()` → other drivers → `bluetooth_init()` → core 1.
- [x] Web page served from the Pico itself (`index.html` compiled in by `components.cmake`), unknown routes `404`.
- [x] Pixel-art canvas painted from the web page, with a version number so several browsers stay in sync.
- [x] Rainbow mode animates; the Pico's IP shows on the LCD when there's no song title.
- [x] Web server integrated into the Demo (PR #2); Wi-Fi connects without blocking and the Demo runs without it.
- [x] `threadsafe_background` chosen, with the `async_context` lock around BTstack calls from the main loop and a
      single-producer / single-consumer audio ring.
- [x] `I2S starved` counter added; I2S queue doubled to 8 buffers.
- [x] AVRCP fixes (`avrcp_connect()` result, capability flags reset per connection); `STREAM_RELEASED` clears
      `source_playing`; not discoverable while connected.
- [x] `led_mode_fourier` removed from the LED driver; lwIP debug options off.
- [x] Each component in `Components/<component>/` with a `tests/` subfolder and its own include directory.
- [x] Earlier: `source_playing` defined once, the AVRCP capability check, the Modes test using shared code,
      `PI_F` defined once, the `LONG_PRESS_MS` comment, `LED_COLOR_MS` removed.
