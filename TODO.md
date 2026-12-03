# TODO

Code review notes for the Bluetooth speaker / LED matrix project, last updated 2026-12-03.
These reflect the staged changes on top of commit `b947987` (merge of `web_server_development`).
Items are grouped by priority. Check them off as they are done.

Build status: `Demo_Scripts`, `LED_Matrix_Modes_Test` and all of `Shared/` compile. A syntax-only check
gives two warnings (the unused parameters of `led_mode_fourier`). `Web_Server_Test` has no build folder yet,
so it was reviewed by reading only.

---

## 🔴 New bug

- [x] **The `avrcp_connect()` success check is inverted.** In
      [bt_speaker.c:45](Shared/bt_speaker.c#L45):
      ```c
      if (avrcp_connect(source_addr, &cid)) { avrcp_cid = cid; }
      ```
      `avrcp_connect()` returns a status code, and `ERROR_CODE_SUCCESS` is `0`, so this branch only runs
      when the connect **fails**. Then `avrcp_cid` gets an invalid value, and play/pause/next/previous
      send commands on a connection that doesn't exist. Don't set `avrcp_cid` here at all:
      `AVRCP_SUBEVENT_CONNECTION_ESTABLISHED` already sets it once the connection is actually up.
      ```c
      uint16_t cid;
      uint8_t status = avrcp_connect(source_addr, &cid);
      if (status != ERROR_CODE_SUCCESS) {
          printf("[AVRCP] avrcp_connect failed, status 0x%02x\n", status);
      }
      ```

- [ ] **The AVRCP support flags are never reset.** In [bt_speaker.c:33](Shared/bt_speaker.c#L33),
      `supports_track_changed` and `supports_play_status` are never set back to `false`. If a device that
      supported an event disconnects and one that doesn't connects, the code still tries to enable it.
      Reset both to `false` in `AVRCP_SUBEVENT_CONNECTION_ESTABLISHED`, before
      `avrcp_controller_get_supported_events()`. Also make them `static`: right now they are global
      symbols that any other file could clash with.

---

## 🟠 High priority

- [ ] **The loop-timing stat doesn't measure loop time.** In [Demo_Scripts.c:154](Demo_Scripts/Demo_Scripts.c#L154),
      `absolute_time_diff_us(get_absolute_time(), worst_case)` gives *(time of last reset − now)*,
      so it always prints about **−5,000,000 µs**, and nothing updates `worst_case` inside the loop.
      Time each pass and keep the maximum:
      ```c
      uint32_t loop_max_us = 0;
      while (true) {
          uint32_t loop_start = time_us_32();
          /* ... loop body ... */
          uint32_t dt = time_us_32() - loop_start;
          if (dt > loop_max_us) loop_max_us = dt;
          // in the stats block:
          //   printf("[STATS] loop worst case %lu us\n", (unsigned long)loop_max_us);
          //   loop_max_us = 0;
      }
      ```
      Goal: stay well under **~23 ms** (4 I2S buffers × 256 frames at 44.1 kHz). The main risks are
      LCD writes (about 6 ms per line, blocking I2C at 100 kHz) and the FFT. Once Wi-Fi is added, lwIP
      work joins that list too. Play music for about 10 minutes while pressing buttons, and watch the max
      loop time and the underrun count.

- [ ] **Move the fake-signal generator out of the LED driver.** [led_matrix.c:119](Shared/led_matrix.c#L119)
      still has `led_mode_fourier(char *samples, int num_samples)`. It ignores both parameters
      (compiler warning), duplicates `led_mode_fourier_test()` in the Modes test, and makes
      `led_matrix` include `spectrum.h`, while `spectrum` already depends on `led_matrix` in CMake.
      Nothing calls it. Delete it, its prototype in [led_matrix.h:41](Shared/led_matrix.h#L41),
      `SWEEP_SEC` / `KICKS_PER_SEC`, and `<math.h>` if no longer needed.
      - [ ] Consider moving the modes (`set_led_mode`, pixel art, rainbow) into their own `led_modes.c`,
            so `led_matrix.c` is only the pixel/DMA driver. If `set_led_mode` stays, it still needs
            `spectrum_reset()`, which is the reason for the include.

- [ ] **Feed the visualizer audio from before the volume is applied.** [audio.c:122](Shared/audio.c#L122) passes
      samples to `spectrum_add_sample()` *after* volume scaling, so the matrix goes dark at volume 0 and
      nearly dark at volume 1-2. Pass `(left + right) / 2` from before the gain.

- [ ] **Check the LED matrix hardware.** `LED_REFRESH_MS` exists to hide lost frames. WS2812s shouldn't
      drop frames with a clean signal, so check:
      - level shifting from 3.3 V to 5 V on DIN (e.g. 74AHCT125)
      - a resistor of about 330 Ω in series on DIN
      - a large capacitor (about 1000 µF) across the matrix supply
      - a common ground between the Pico and the matrix supply
      - the power budget: at `BRIGHTNESS 16`, a full-white frame is still close to 1 A

---

## 🌐 Web server (`Web_Server_Test`)

This is a good start: a small raw-TCP lwIP server, with JSON responses and CORS headers so the
`frontend/index.html` page can call it from a laptop. Most of the items below are about making it
fit into the Demo.

### Merging it into the Demo

- [ ] **Choose one CYW43 arch library.** The web test links `pico_cyw43_arch_lwip_threadsafe_background`.
      The Demo links `pico_cyw43_arch_poll` and depends on "everything runs from one loop, so no locking"
      (the audio ring buffer, `app_state`, the BTstack callbacks). A program can only link one arch
      variant. **Recommended: `pico_cyw43_arch_lwip_poll`.** lwIP and BTstack then both run inside
      `cyw43_arch_poll()` in the existing loop, and none of the lock-free assumptions change. If you
      choose `threadsafe_background` instead, the BTstack and lwIP callbacks run in the background (interrupt
      context), and the ring buffer and shared state need protection.
- [ ] **Change the build flags.** The Demo sets `CYW43_LWIP=0`. Change that, move `lwipopts.h` into `Shared/`
      (next to `btstack_config.h`), and add a `shared_web_server` library in `shared.cmake`.
- [ ] **Don't block the loop on Wi-Fi.** `cyw43_arch_wifi_connect_timeout_ms(..., 30000)` can block for 30 s,
      and audio would stop for that whole time. In the Demo, use `cyw43_arch_wifi_connect_async()` and check
      `cyw43_tcpip_link_status()` from the main loop. The `sleep_ms(3000)` at startup should not move over
      either.
- [ ] **Test Wi-Fi and Bluetooth together early.** Both radios share the CYW43439 chip and antenna. Stream music over
      A2DP while you send requests to the web server, and watch the underrun count and loop time.
      If audio stutters, try fewer requests, or have the web page poll less often.
- [ ] **Turn into a `Shared/web_server.c` component** with a small API built on the existing app state.
      For example:
      - `GET /status` returns `{mode, volume, bt_connected, playing, title}`
      - `POST /volume?v=N`, `POST /mode?m=N`, `POST /playpause`, `POST /next`, `POST /prev`

      These call the same functions the buttons use (`bluetooth_toggle_play_pause()`, `display_show_volume()`, ...),
      so the buttons and the web page behave the same.

### Fixes in `Web_Server_Test.c`

- [ ] **`recv_cb` ignores `err`**, so on error the pbuf is never freed. Add:
      `if (err != ERR_OK) { if (p) pbuf_free(p); return err; }`.
- [ ] **Return values aren't checked.**
      - `tcp_write()` can fail with `ERR_MEM`.
      - `tcp_close()` can fail; on failure call `tcp_abort(pcb)` and return `ERR_ABRT` from the callback.
      - `tcp_new_ip_type()`, `tcp_bind()` and `tcp_listen_with_backlog()` can all fail (`tcp_listen` returns
        `NULL`); log it instead of continuing with a bad pcb.
- [ ] **Every path returns `200 OK`.** `/status`, `/favicon.ico` and typos all get the default response.
      Match routes properly and return `404 Not Found` for unknown ones.
- [ ] **Each request is assumed to arrive in one TCP segment.** That's fine for this test, but for the real
      API, wait until the request line (`\r\n`) has arrived before parsing it.
- [ ] **Use `POST` for actions instead of `GET`.** Browsers and link previews can prefetch GET URLs. Note
      that a POST from the page triggers a CORS preflight, so the `OPTIONS` response also needs
      `Access-Control-Allow-Methods: GET, POST, OPTIONS` and `Access-Control-Allow-Headers: Content-Type`.
- [ ] **Don't hard-code the Wi-Fi name and password.** `WIFI_SSID "wustl-guest-2.0"` is in the code, and a
      hotspot would also need a password. Put both in a git-ignored `wifi_secrets.h`, or pass them with
      `-DWIFI_SSID=... -DWIFI_PASSWORD=...` in CMake, and commit a `wifi_secrets.example.h`.
      Campus guest networks often block devices from talking to each other, so the laptop may not reach
      the Pico there. The `172.20.10.x` placeholder suggests a phone hotspot, which avoids that.
- [ ] **Anyone on the network can control the speaker.** With `Access-Control-Allow-Origin: *` and no
      password, any device on the network, or any web page open in a browser on it, can send commands.
      That's acceptable for a demo on your own hotspot; mention it in the report as a known limitation.
- [ ] **Small cleanups:**
      - `pico_lwip_http` is linked but not used. Remove it, or use its `httpd` to serve `index.html`
        from the Pico itself, which avoids the IP-entry box and CORS entirely.
      - `printf("connection successful")` is missing its `\n`.
      - `lwipopts.h` has `LWIP_DEBUG` / `LWIP_STATS` on in debug builds. Turn them off in the Demo to save
        RAM and time.
      - The unused `arg` / `err` parameters in the callbacks.

---

## 🟡 Medium priority

- [ ] **Add `static_assert`s** so the configuration values can't silently disagree:
      - `NUM_MODES == NUM_LED_MODES` and `MODE_SPECTRUM - 1 == fourier`
        (`Demo_Scripts.c` casts `(led_mode)(mode - 1)`)
      - `(RING_FRAMES & (RING_FRAMES - 1)) == 0` in `audio.c` (the ring index math needs a power of 2)
- [ ] **Spectrum bands can end up with zero bins.** The `if (edge_hz < bin_hz)` line in
      [spectrum.c](Shared/spectrum.c) repeats the existing `if (bin < 1)` check. The real gap is
      at the top end: after `if (bin > N / 2) bin = N / 2;` two edges can be equal. Then
      `bins == 0` in `compute_bars()`, which divides by zero and gives NaN. This can't happen with the
      current settings, but add a guard (`if (bins == 0) bins = 1;`) or a startup check.
- [ ] **`STREAM_RELEASED` sets `source_playing = true`** ([bt_speaker.c:106](Shared/bt_speaker.c#L106)).
      A released stream means nothing is playing, so `false` seems more accurate.
- [ ] **Stop being discoverable while connected.** Call `gap_discoverable_control(0)` when A2DP connects,
      and `1` again on disconnect, so other devices don't see the speaker while it's in use.
- [ ] **Replace the app_state globals with a struct** (the TODO is already in `app_state.h`). This becomes
      required if work moves to the second core or to `threadsafe_background`, because shared state then
      needs `volatile`/atomics or a lock. The web server will also read and write this state.

---

## 🟢 Cleanup

- [ ] Remove the now-unused `led_fill()` and `led_colors[]` / `NUM_LED_COLORS` (nothing outside
      `led_matrix.c` uses them since the modes change).
- [ ] Move the `/* Modes: ... */` enum in `led_matrix.h` next to the mode functions at the bottom,
      and fix the trailing whitespace on `led_mode_pixel_art`.
- [ ] Pixel art uses the literal numbers `15` and `8`. Use `LED_HEIGHT - 1` and a `SPRITE_SIZE` define.
- [ ] `led_frames_refused` goes up on every loop pass that retries, so it overstates dropped frames.
- [ ] Add a `.gitattributes` with `* text=auto eol=lf`. Right now `core.autocrlf=true` makes about 50 files
      show as modified that only have line-ending changes, which hides the real changes.
- [ ] `Bluetooth_Test` (and `Speaker_Test` / `LCD_Test`) keep their own copies of the audio and LCD code.
      Either switch them to the `Shared/` libraries or mark them in the README as archived prototypes.
- [ ] Update the README: `Web_Server_Test` is still listed as "In progress", and the frontend and how to
      run it (open `frontend/index.html`, enter the Pico's IP) aren't documented.

---

## ✅ Done

- [x] `source_playing` is defined once in `app_state.c`, and the `static` copy in `bt_speaker.c` is gone (build fixed).
- [x] The AVRCP capability check uses the per-event `AVRCP_SUBEVENT_GET_CAPABILITY_EVENT_ID` correctly
      (build fixed; the flags still need resetting, see the new bug above).
- [x] `avrcp_connect()`'s return value is now checked (but the check is inverted, see the new bug above).
- [x] `LED_Matrix_Modes_Test` uses the shared `led_mode_pixel_art()` / `led_mode_rainbow()` and the
      shared `led_mode` enum.
- [x] `PI_F` is defined only once, in `config.h`.
- [x] `LONG_PRESS_MS` comment now covers all three buttons.
- [x] `LED_COLOR_MS` removed.
- [x] `STREAM_SUSPENDED` now sets `source_playing = false` as a fallback signal.
- [x] The unclear `// Put delays empircally` comment is gone.
- [x] Web server test: an lwIP TCP server on port 80 with JSON responses, CORS, and an HTML control page
      (merged in PR #1).

---

## 🧭 Next steps

1. **Fix the new bug and commit** the staged changes.
2. **Measure:** fix the loop timer, then record worst-case loop time and underruns while playing
   music. This gives a baseline before adding Wi-Fi.
3. **Merge the web server into the Demo** (see the 🌐 section): change to `pico_cyw43_arch_lwip_poll`,
   connect to Wi-Fi without blocking, add a `Shared/web_server.c` with a `/status` endpoint first, then the
   control endpoints. Measure again with Wi-Fi and Bluetooth both running.
4. **Use both cores** (one of the project's learning goals):
   - core 0: Bluetooth, Wi-Fi, audio, buttons
   - core 1: FFT, LED matrix, LCD
   - pass samples through a lock-free ring or the inter-core FIFO

   This also removes the risk of LCD and FFT work making the audio stall.
5. **Host-side unit tests** (normal `gcc`, no Pico) for the pure-logic modules: `song_title`
   (UTF-8 edge cases), the button state machine (fake clock), the ring buffer and drift logic,
   the spectrum band and dB math, and, once it exists, the web server's request parsing.
6. **Final script:** clean Demo_Scripts up into the final app and remove dead code.
