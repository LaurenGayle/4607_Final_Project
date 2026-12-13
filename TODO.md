# TODO

Code review notes for the Bluetooth speaker / LED matrix project, last updated 2026-12-13.
These reflect commit `46e369a` (merge of `rainbow_wave`) **plus the uncommitted pixel-art work** in the working tree
(web-page canvas, `/pixels` routes, `pixel_canvas` in `app_state`, IP address on the LCD).
Items are grouped by priority. Check them off as they are done.

Build status: not rebuilt for this review. Known warnings: `webserver.h` and `led_matrix.h` declare `static`
functions that other files never define, the `%u` formats in the loop stats, and the unused `pico_ip` / `ip_print`
variables on core 1.

Items ticked last time but not actually done are reopened below and marked **(reopened)**. Items found in this
review are marked **(new)**.

---

## 🔴 Bugs

- [x] **(new) A real Wi-Fi password is still in the repository.** The "passwords are fake" commit (`d93f559`) only
      changed `webserver.h`. The earlier real password is still in the current code at
      [Web_Server_Test.c:8](Components/webserver/tests/Web_Server_Test/Web_Server_Test.c#L8) (and in the history from
      `364801a`), and it has been pushed to `origin/main`.
      **Fix:** change that hotspot's password (simpler than rewriting git history, and clones already have the old
      copy). Then move the network name and password into a git-ignored `wifi_secrets.h`, commit a
      `wifi_secrets.example.h`, and use it in the Demo, `Web_Server_Test` and `WiFi_Test`.
      **Secrets file done 2026-12-13:** `Components/config/wifi_secrets.h` holds `WIFI_SSID` / `WIFI_PASSWORD` and is
      git-ignored (root `.gitignore`); `wifi_secrets.example.h` is the committed template. `wifi.h` includes it (and
      stops the build with instructions if it is missing), and `Web_Server_Test` uses it too. `WiFi_Test` is left as is:
      it joins the open campus network, which has no password. Note: the current "Phrog Phone" values were committed in
      `webserver.h` (`d93f559`), so they are in the history too; if that password is real, change it.

- [x] **(reopened) The loop stats will crash after a few hours, and the threshold is out of date.**
      Fixed 2026-12-13 in [Demo_Scripts.c](Demo_Scripts/Demo_Scripts.c) (`#if DEBUG` stats block): shift-based running
      average, limit computed as `I2S_QUEUE_US`, times printed in µs with `%lu`. Original notes:
      - `average_iteration + 1` wraps to `0` after 2³² iterations. The loop runs about 10⁵ times a second,
        so that's a few hours in, and the next average is then **divided by zero**.
        Use a running average with no division and no counter: `average_us += ((int32_t)current_run - (int32_t)average_us) / 64;`.
        This also removes a 64-bit division from every loop pass.
      - The `23000` limit is from 4 I2S buffers. `NUM_I2S_BUFFERS` is now 8 (about 46 ms). Compute the limit from config:
        `#define I2S_QUEUE_US (NUM_I2S_BUFFERS * SAMPLES_PER_BUFFER * 1000000ull / SAMPLE_RATE)`,
        and update the comment on line 224.
      - Times are printed as `/ 1000` → whole **ms**, so normal loop times show as "0 ms". Print µs instead.
      - `%u` with `uint32_t` gives format warnings on this toolchain. Use `%lu` with a cast, or `PRIu32`.

- [x] **`mode` is changed from two places at once, and there are now more of them.**
      Fixed 2026-12-13: the button and the web server call `app_state_request_mode()` /
      `app_state_request_next_mode()`, and the main loop applies the request with `app_state_take_mode_request()`,
      the only write to `mode`. It reads `mode` once per pass (`current_mode`). `/status` and `/mode` reply with
      `app_state_target_mode()`, so they include a pending change. Original notes: The lwIP callback runs in a
      low-priority interrupt on core 0 and writes `mode` and `led_mode_pending` in three places:
      `show_canvas()` ([webserver.c:92-93](Components/webserver/webserver.c#L92-L93), used by `/pixels/set` and
      `/pixels/reset`) and `/mode` ([webserver.c:167-168](Components/webserver/webserver.c#L167-L168)). The main loop
      also writes `mode` ([Demo_Scripts.c:165](Demo_Scripts/Demo_Scripts.c#L165)) and reads it three times per pass
      (lines 175, 177, 183), so it can change between those reads (one frame of the wrong mode). If the interrupt lands
      during the main loop's own `mode = ...`, one change is lost. `led_mode_pending` is a plain, non-`volatile`
      `bool`.
      **Fix:** the web server shouldn't write `mode` itself. Have it post a request instead, e.g.
      `volatile int8_t web_mode_request` (0 = none, or the mode to switch to), and let the main loop apply it the same
      way the buttons do. Then `mode` only ever has one writer. Read `mode` once into a local at the top of each pass.
      Do the same for volume, play/pause and so on when those routes are added.

- [x] **Core 1 and `audio_init()` race for the same PIO state machine and DMA channel.** Fixed: `audio_init()` now
      runs first and `multicore_launch_core1()` last.
- [x] **The web server overwrites the Bluetooth status LED.** Fixed: the web server no longer touches the LED.
- [x] **Core 1 prints the IP address 10 times a second.** Fixed (commented out; the IP is now shown on the LCD).
      Delete the commented-out block and the unused `pico_ip` / `ip_print` variables.

---

## 🟠 Dual-core and concurrency

The core-0 / IRQ split is well documented: the header comment in `Demo_Scripts.c`, the single-producer /
single-consumer notes in `audio.c`, and the `*_locked()` wrappers in `bt_speaker.c` are all good.

- [ ] **Core 1 doesn't do any real work yet.** lwIP and BTstack run in core 0's background interrupt,
      so after Wi-Fi connects, core 1 only sleeps. The expensive work is still all
      on core 0, alongside audio: the FFT, the LED drawing and the blocking LCD I2C writes.
      **Suggestion:** do the Wi-Fi bring-up as a small state machine in core 0's main loop (it's just a status
      check: `wifi_poll()` in `wifi.c` is already that state machine, so the main loop can call it every
      ~100 ms and then `webserver_start()`), and give core 1 the visuals:
      - core 0: `pump_audio`, buttons, applying web requests
      - core 1: `spectrum_update`, `set_led_mode` / LED refresh, `update_display` (LCD)

      What has to be passed between the cores:
      - The spectrum samples. `spectrum_add_sample()` is called from `pump_audio()` (core 0), but the FFT would run
        on core 1. Use a double buffer of `SPECTRUM_FFT_SIZE` samples plus a "ready" flag, or `queue_t`
        from `pico/util/queue.h`.
      - `mode`, `volume`, `song_title`, `bt_connected` and `pixel_canvas`, which core 1 reads (see the next item).

      Do this **after** the `mode` fix and the shared-state item below: once two cores read the state, those races
      matter much more.
- [x] **Make shared state safe to read from another context.**
      Fixed 2026-12-13 (except the `app_state_t` struct): one `critical_section_t` in `app_state.c`, set up by a
      constructor so no project needs an init call. `song_title`, `title_changed_at` and `pixel_canvas` are now
      private, reached only through `app_state_set_title` / `_get_title` and `pixel_canvas_set` / `_copy` /
      `_reset`. The single-word flags are `volatile`. See the rules at the top of `app_state.h`. Original notes:
      `bt_connected`, `source_playing`, `song_title` and `title_changed_at` are written in the BTstack interrupt, and
      `pixel_canvas` in the lwIP interrupt. All are read by the main loop, and soon by core 1:
      - Mark the flags and counters `volatile`.
      - `song_title` can be read while half-written (e.g. a title change during a display update). Today that is
        only a garbled LCD line for one refresh (the last byte is never written, so `strlen` stays in bounds), but
        on core 1 it gets worse. Either keep a second copy and swap them, or hold a `critical_section_t` /
        `spin_lock` while copying it.
      - `title_changed_at` is 64 bits, so reading it isn't atomic on a 32-bit CPU. Protect it the same way.
      - `pixel_canvas` can be drawn while a `/pixels/set` request is half-applied (one frame with part of the edit).
      - Grouping all of this in one `app_state_t` with one lock (the TODO in `app_state.h`) makes the rules
        easy to follow.
- [x] **`printf` now runs inside interrupts.** Fixed 2026-12-13: new `Components/event_log/` component.
      `bt_speaker.c`, `set_song_title()` and `webserver.c` call `event_log()`, which only formats into a 16-line
      ring; the main loop prints one line per pass with `event_log_flush()`. Original notes:
      With `threadsafe_background`, every `printf` in the BTstack callbacks
      (`[A2DP]`, `[AVRCP]`, `set_song_title`) and in `webserver.c` runs in the low-priority interrupt. USB serial
      output from an interrupt can be dropped or block, and it delays SBC decoding. Keep them behind `#if DEBUG`, or
      have the callbacks record the event and let the main loop print it.
- [x] **`led_mode_pending` is declared in `config.h`** Fixed 2026-12-13: it is now a local variable in `main()`
      (nothing outside the main loop needs it any more), and the `extern` and the commented-out copy are gone.
      Original notes: ([config.h:84](Components/config/config.h#L84)), which is meant to
      hold constants only. Move the `extern` to `app_state.h` (it's defined in `app_state.c`), mark it
      `volatile`, and delete the commented-out copy at [Demo_Scripts.c:145](Demo_Scripts/Demo_Scripts.c#L145).
- [x] **(new) `cyw43_tcpip_link_status()` is called from core 1 without the lock** Fixed 2026-12-13: wrapped in
      `cyw43_arch_lwip_begin()` / `cyw43_arch_lwip_end()`. Original notes:
      ([Demo_Scripts.c:82](Demo_Scripts/Demo_Scripts.c#L82)). It most likely reads lwIP state without locking
      (not verified). Wrap it in `cyw43_arch_lwip_begin()` / `cyw43_arch_lwip_end()`; it's cheap.

---

## 🌐 Web server (`Components/webserver/webserver.c`)

### Security and robustness

- [x] **(new) Drop the cross-site (CORS) headers.** [webserver.c:17-18](Components/webserver/webserver.c#L17-L18) sends
      `Access-Control-Allow-Origin: *` and `Access-Control-Allow-Private-Network: true`. The page is now served by the
      Pico itself, so it doesn't need them. Those two headers let any website a visitor has open read replies from
      the Pico. Remove both headers and the `OPTIONS` handler.
- [x] **Use `POST` for actions** Done 2026-12-13: `/mode`, `/pixels/set` (pixels now in the body) and `/pixels/reset`
      are POST-only (GET gets `405`), and a POST whose `Origin` doesn't match `Host` gets `403`, which is what actually
      stops other websites (a plain HTML form can POST too). The page uses `fetch(..., {method: 'POST'})`.
      Original notes: (`/mode`, `/pixels/set`, `/pixels/reset`, and later `/volume`, `/playpause`,
      `/next`, `/prev`). Today any website can trigger them with a plain `GET` (an `<img src>` is enough), and
      browsers may prefetch them.
- [x] **(new) The page is close to the largest response the server can send.** Done 2026-12-13: the page is
      streamed in pieces from `sent_cb` as the send buffer frees up, so it can grow past `TCP_SND_BUF`; if `tcp_write`
      fails the connection is aborted instead of sending a bare header. (No build-time size check needed any more.)
      Original notes: `index.html` is 10,537 bytes and the
      send buffer is 11,680 bytes (`TCP_SND_BUF`, [lwipopts.h:30](Components/config/lwipopts.h#L30)). If the page grows
      by about 1 KB, `tcp_write` fails. [send_response_ex](Components/webserver/webserver.c#L22-L33) logs the error but
      still sends the header and closes the connection, so the browser gets a page with no content.
      **Fix:** send the body in pieces as earlier ones are delivered (the `tcp_sent` callback, keeping the position
      with `tcp_arg`). At the very least, add a build-time check in `components.cmake` that the page fits, and send
      `500` instead of a bare header when `tcp_write` fails.
- [x] **(new) Connections that never send anything are never closed** Done 2026-12-13: `tcp_poll` every 2 s;
      a connection with no progress for 2 polls (~4 s) is aborted. Each connection gets one of `MEMP_NUM_TCP_PCB`
      static slots; when all are busy a new connection is refused. Original notes: (replaces "DDOS from web server"). There is no
      `tcp_poll` timeout, and lwIP has only a few connection slots (`MEMP_NUM_TCP_PCB`, 5 by default). A few
      connections that open and send nothing fill them, and the web page stops loading.
      **Fix:** in `accept_cb`, call `tcp_poll(newpcb, cb, 4)` (about 2 s) and `tcp_abort` the connection in that
      callback (return `ERR_ABRT`).
- [x] **`recv_cb` ignores `err`** Done 2026-12-13. Original notes:, so on error the pbuf is never freed: `if (err != ERR_OK) { if (p) pbuf_free(p); return err; }`.
- [x] **`tcp_close` return values aren't checked.** Done 2026-12-13 (`conn_close` falls back to `tcp_abort`).
      Original notes: If `tcp_close` fails, call `tcp_abort(pcb)` and return `ERR_ABRT`.
- [x] **Requests split across TCP segments aren't handled.** Done 2026-12-13: each connection collects up to 2 KB
      until the headers and `Content-Length` bytes of body have arrived (`431` / `413` if too big). Original notes: `recv_cb` only looks at the first pbuf it gets. Fine for
      today's short `GET`s, but a `POST` body will need a per-connection buffer (`tcp_arg`) that waits for
      `Content-Length` bytes.
- [x] **`/status` should return real state:** Done 2026-12-13: `{mode, volume, volume_max, bt_connected, playing,
      title, version, uptime_ms}`, title JSON-escaped. (The page doesn't show the new fields yet.) Original notes: `{mode, volume, bt_connected, playing, title, version}`, not only the
      mode, canvas version and uptime. Escape quotes and backslashes in `title` before putting it in JSON.
- [x] **Anyone on the network can control the speaker** Written up in a "Known Limitations" section of the README,
      ready to copy into the report. Original notes: (no password), and Bluetooth pairing accepts anyone nearby
      ("Just Works" / PIN `0000`). Note both as known limitations in the report.

### Module structure

- [x] **Fix `webserver.h`.** Done 2026-12-13 (with the listen-setup and `wifi.c` items below): it now has an include
      guard and only `webserver_start()`, and the includes and `recv_cb` / `accept_cb` are private to `webserver.c`.
      `WIFI_SSID` / `WIFI_PASSWORD` moved out, to the git-ignored `Components/config/wifi_secrets.h` (see the 🔴 item).
      Original notes: Right now it:
      - declares a `static` prototype for `recv_cb` (gives a "declared static but never defined" warning in
        `Demo_Scripts.c`);
      - hard-codes `WIFI_SSID` / `WIFI_PASSWORD` (see the 🔴 item);
      - includes lwIP and the SDK, which callers don't need;
      - has **no include guard**.

      A header should only have the public API, e.g.:
      ```c
      #ifndef WEBSERVER_H
      #define WEBSERVER_H
      void webserver_start(void);    /* call once the Wi-Fi link is up */
      #endif
      ```
      Move the includes and the static prototype into `webserver.c`.
- [x] **Move the listen setup into the web server module.** Fixed 2026-12-13: `bool webserver_start(void)` in
      `webserver.c` takes the lwIP lock, checks `tcp_new_ip_type`, `tcp_bind` and `tcp_listen_with_backlog`, frees the
      pcb on failure and logs why. `accept_cb` is `static` now. The Demo calls it once the link is up and only shows
      the IP on the LCD if it succeeded. Original notes: The `tcp_new` / `tcp_bind` / `tcp_listen` / `tcp_accept`
      code is in [Demo_Scripts.c:89-92](Demo_Scripts/Demo_Scripts.c#L89-L92), so `accept_cb` has to be public. Put it in
      `webserver_start()` in `webserver.c`, and check every return value: if `tcp_new_ip_type` or
      `tcp_listen_with_backlog` returns `NULL`, today's code calls `tcp_accept(NULL, …)` and crashes.
- [x] **Optional:** move the Wi-Fi connect code (core 1 in `Demo_Scripts.c`) into a `wifi.c` with `wifi_start()` /
      `wifi_poll()`, the same way. Done 2026-12-13: new `Components/wifi/` component (`components_wifi`).
      `wifi_start(ssid, password)` (password `NULL` = open network), `wifi_poll()` returns
      `WIFI_CONNECTING` / `WIFI_CONNECTED` / `WIFI_FAILED` and logs each change once, `wifi_ip_address()`.
      Core 1 in the Demo is now ~15 lines.
- [x] **Move the CMake settings into `Components/`.** Done 2026-12-13:
      - [x] `lwipopts.h` moved from `Demo_Scripts/` to `Components/config/`, next to `btstack_config.h`.
      - [x] **(new)** `CYW43_LWIP=1` was set on the Demo target only. It turned out to be redundant: the SDK's
        `pico_cyw43_arch_lwip_*` libraries already define it. Removed from the Demo; `webserver.c` now stops the
        build with a clear `#error` if the app's arch library has no lwIP.
      - [x] `components_bt_speaker` and `components_webserver` now link only the base `pico_cyw43_arch`, and each app
        picks the variant (the Demo links `pico_cyw43_arch_lwip_threadsafe_background`). A Bluetooth-only app links
        `pico_cyw43_arch_none` and builds no lwIP (checked with a throwaway project). Not
        `pico_cyw43_arch_threadsafe_background` on its own: the CYW43 driver defaults `CYW43_LWIP` to 1, so that
        variant needs lwIP. The rules are in the comment at the top of `components.cmake`.

---

## 💡 LED matrix

- [ ] **(new) `led_matrix.h` declares `static bool led_ready(void);`** ([led_matrix.h:41](Components/led_matrix/led_matrix.h#L41)).
      Every file that includes it gets a "declared static but never defined" warning. Move the declaration into
      `led_matrix.c` (it's needed there because `led_mode_rainbow` uses it before its definition).
- [ ] **(new) Pixel-art mode builds the whole frame before checking whether the LEDs are free.**
      [led_mode_pixel_art](Components/led_matrix/led_matrix.c#L72-L80) draws 256 pixels and then finds out the previous
      frame is still sending. In mode 1 that repeats on every loop pass until the LEDs are free, and each failed try
      adds to `led_frames_refused`. Check `led_ready()` first, as `led_mode_rainbow` already does.
- [ ] **(new) Rainbow runs at only 10 fps.** It now animates, but it only redraws on the static-mode refresh, every
      `LED_REFRESH_MS` (100 ms). Give it its own ~33 ms timer, like the spectrum (`SPECTRUM_FRAME_MS`).
- [ ] `led_frames_refused` goes up on every loop pass that retries, so it overstates dropped frames.

---

## 🟡 Medium priority

- [ ] **Add `static_assert`s** so the configuration values can't silently disagree:
      - `NUM_MODES == NUM_LED_MODES` and `MODE_SPECTRUM - 1 == fourier` (`Demo_Scripts.c` casts `(led_mode)(mode - 1)`)
      - `(RING_FRAMES & (RING_FRAMES - 1)) == 0` in `audio.c`
      - `PIXELS_PER_REQUEST` in `webserver.c` matches `BATCH` in `index.html` (at least a comment on both sides)
- [x] **Spectrum bands with zero bins.** With the current settings `spectrum_init()` already gives every band at
      least one bin (the highest edge is ~bin 371, below the `N / 2` clamp), so this can't happen today. A
      `bins == 0` guard in [spectrum.c:174-175](Components/spectrum/spectrum.c#L174-L175) or an assert in
      `spectrum_init()` would protect against a future config change.
- [ ] **`audio.c`: a stream restart can drop a little new audio.** `media_init()` (in the BTstack interrupt) only
      *requests* the reset. If the decoder pushes new frames before `pump_audio()` handles the request,
      `ring_apply_reset()` throws those new frames away too. This loses at most a few ms at the start of a stream,
      so it's low priority. If it's ever audible, store the reset point in `ring_head` when the request is made, and
      move `ring_tail` there rather than to the current head.

---

## 🟢 Cleanup

- [x] **(new) Commit the pixel-art work** (about 585 changed lines across the web page, `webserver.c`, `lcd.c` and
      `app_state.c`, plus the staged deletions of `display/` and `song_title/`), ideally on a branch with a PR.
- [x] **(reopened) `led_fill()`, `led_colors[]` and `NUM_LED_COLORS` are still there**
      ([led_matrix.c:130](Components/led_matrix/led_matrix.c#L130), [:191](Components/led_matrix/led_matrix.c#L191),
      [led_matrix.h:10-21](Components/led_matrix/led_matrix.h#L10-L21)), and nothing uses them.
- [x] **(reopened) Leftovers from `led_mode_fourier`:** `#include <math.h>` and `SWEEP_SEC` / `KICKS_PER_SEC`
      in [led_matrix.c:5-16](Components/led_matrix/led_matrix.c#L5-L16).
- [x] Move the `/* Modes: ... */` enum in `led_matrix.h` next to the mode functions, and fix the trailing whitespace.
- [x] Rename `DEBUG` in `config.h` to something like `APP_DEBUG_STATS`. A bare `DEBUG` macro can clash with
      libraries and build systems.
- [ ] Add the web server to the component list in the `Demo_Scripts.c` header comment.
- [ ] Add a `.gitattributes` with `* text=auto eol=lf`. Git status currently shows many `.vscode` files changed
      only by line endings, and git warns it will convert LF to CRLF.
- [ ] **Old test projects:** `Web_Server_Test` is now covered by the Demo: delete it or mark it as archived (it also
      holds the leaked password). `Bluetooth_Test`, `Speaker_Test` and `LCD_Test` still keep their own copies of
      the shared code, and `Web_Server_Test` / `WiFi_Test` their own `lwipopts.h`.
- [ ] **The README is out of date.** It says the web app "still needs to be merged in" and lists `Web_Server_Test` as
      in progress. Document the dual-core / interrupt layout, the web routes (`/`, `/status`, `/mode`, `/pixels`,
      `/pixels/set`, `/pixels/reset`), and that the page is served by the Pico at the IP shown on the LCD.

---

## ✅ Done

- [x] Init order fixed: `audio_init()` → `cyw43_arch_init()` → other drivers → `bluetooth_init()` → core 1.
- [x] Web server no longer touches the onboard LED (it belongs to the Bluetooth status).
- [x] Web page served from the Pico itself (`GET /`, `index.html` compiled in by `components.cmake`), with unknown
      routes returning `404`.
- [x] Pixel-art canvas painted from the web page (`/pixels`, `/pixels/set`, `/pixels/reset`), with a version number
      so several browsers stay in sync; malformed requests are rejected before anything changes.
- [x] Rainbow mode animates (time-based phase).
- [x] Pico's IP address shown on the LCD when a phone is connected but there is no song title.
- [x] Web server integrated into the Demo: `Components/webserver/webserver.c`, `CYW43_LWIP=1`, `components_webserver` in CMake,
      and a "Change mode" button on the web page (PR #2).
- [x] Wi-Fi connects **without blocking** (`cyw43_arch_wifi_connect_async` + polling the link status), and the Demo
      keeps running if Wi-Fi fails.
- [x] Chose `threadsafe_background` and added the locking it needs: the `async_context` lock around
      every BTstack call from the main loop, `cyw43_arch_lwip_begin/end` around lwIP setup, and a single-producer /
      single-consumer audio ring with `volatile` indices and a reset done by the consumer.
- [x] `I2S starved` counter added to the audio stats; I2S queue doubled to 8 buffers.
- [x] `avrcp_connect()` result handled correctly (no longer sets `avrcp_cid` early).
- [x] AVRCP capability flags are `static` and reset on each connection.
- [x] `STREAM_RELEASED` sets `source_playing = false`.
- [x] Not discoverable while connected, discoverable again after disconnect.
- [x] `led_mode_fourier` removed from the LED driver.
- [x] lwIP debug options are off in the Demo's `lwipopts.h`.
- [x] Each component is in `Components/<component>/` with a `tests/` subfolder, and each library in
      `components.cmake` has its own include directory.
- [x] Earlier: `source_playing` defined once, the AVRCP capability check, the Modes test using shared code,
      `PI_F` defined once, the `LONG_PRESS_MS` comment, `LED_COLOR_MS` removed.

---

## 🧭 Next steps

1. ~~**Change the leaked Wi-Fi password** and add the git-ignored `wifi_secrets.h`.~~ Done.
2. **Fix the loop-stats rollover.** It is the only remaining bug that can crash a live demo.
3. **Make the main loop the only code that changes `mode`**, using requests from the web server and the buttons.
   Then put the shared state in one `app_state_t` with one lock (`critical_section_t`).
4. **Harden the web server:** move setup into `webserver_start()` with checked return values, drop the CORS headers,
   switch actions to `POST`, add the idle-connection timeout, send large responses in pieces, and add a full
   `/status` (volume, title, BT connected).
5. **Move the visuals to core 1** (FFT, LED drawing, LCD), passing the audio samples across with a double buffer or
   `queue_t`. Do this after step 3.
6. **Measure after each big change** (after the `mode` fix, and after moving the visuals to core 1). Record
   worst-case loop time, underruns and `I2S starved` while streaming music and using the web page. These numbers
   are good evidence for the final report.
7. **Add a `README.md` to each component folder.** It should cover: what it does, its public functions, **which core
   or interrupt it runs in**, what shared state it reads or writes, and the hardware it claims (pins, PIO, DMA).
8. **Web page extras:** volume, play/pause and next/previous buttons driven by the full `/status`; optionally save
   the pixel-art canvas to flash so it survives a reboot.
9. **Clean up toward industry standard.**
   - Build with `-Wall -Wextra -Werror` (the static-prototype and `%u` format warnings are a good first pass).
   - Add a `.clang-format` and run it once over everything.
   - Use one naming style (e.g. a `module_` prefix on every public function and global: `webserver_start`,
     `app_state_get_mode`).
   - Write Doxygen-style comments in the headers.
   - Remove dead code and commented-out lines.
   - Keep a short CHANGELOG or tag releases.
10. **Host-side unit tests** (normal `gcc`) for `pixels_set()` (the most valuable one: it parses network input), the
    button state machine, the audio ring buffer, the spectrum band edges, and `set_song_title()`.
