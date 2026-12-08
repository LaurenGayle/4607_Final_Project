# TODO

Code review notes for the Bluetooth speaker / LED matrix project, last updated 2026-12-04.
These reflect commit `c19fa1f` ("dual core now"): the Demo now runs BTstack and lwIP with
`pico_cyw43_arch_lwip_threadsafe_background`, and core 1 brings up Wi-Fi and the web server.
Items are grouped by priority. Check them off as they are done.

Build status: `Demo_Scripts` and all of `Components/` compile (syntax-only check with the Demo's own
compile flags). There are warnings in `webserver.h` (static prototypes with no definition), the `printf`
formats in the loop stats, and unused callback parameters.

Several items ticked last time are only partly done; they are reopened below and marked **(reopened)**.

---

## 🔴 Bugs

- [x] **Core 1 and `audio_init()` race for the same PIO state machine and DMA channel.**
      [Demo_Scripts.c:117-126](Demo_Scripts/Demo_Scripts.c#L117-L126) now runs `cyw43_arch_init()` →
      `multicore_launch_core1()` → `audio_init()`. The I2S driver claims **PIO0 SM0 and DMA channel 0 by
      number** (`pio_sm_claim` / `dma_channel_claim` in pico-extras `audio_i2s.c`). If they are already
      taken, it panics. The CYW43 driver claims a *free* PIO state machine and two free DMA channels
      (`cyw43_spi_init()` in the SDK) when the chip first powers up. Core 1's
      `cyw43_arch_enable_sta_mode()` does that power-up, **at the same moment** core 0 runs
      `audio_init()`. Whichever core gets there first wins, so a boot can panic at random. The comment
      on line 124 ("Set up I2S first") no longer matches the code.
      **Fix:** call `audio_init()` first, then `cyw43_arch_init()`, then the other drivers, and call
      `multicore_launch_core1()` last, after `bluetooth_init()`. `cyw43_arch_init()` only has to happen before
      core 1 starts, not before `audio_init()`.

- [ ] **The web server overwrites the Bluetooth status LED.** `bt_speaker.c` uses the onboard LED to show
      the connection (on = connected, [bt_speaker.c:87](Components/bt_speaker/bt_speaker.c#L87) /
      [:120](Components/bt_speaker/bt_speaker.c#L120)). [webserver.c:37](Components/webserver/webserver.c#L37) sets the LED to
      `led_on` on **every** request, including `/mode` and `/status`. One button press on the web page turns
      the "connected" light off. Pick one owner: drop `/led/on|off` (it was only for the test), or only
      touch the LED on those two routes and give the BT status a different indicator.

- [ ] **`mode` is changed from two places at once.** The lwIP callback runs in a low-priority interrupt on
      core 0 ([webserver.c:34](Components/webserver/webserver.c#L34)), and the main loop runs on the same core
      ([Demo_Scripts.c:161](Demo_Scripts/Demo_Scripts.c#L161)). Both do `mode = (mode % NUM_MODES) + 1`. If
      the interrupt lands in the middle of the main loop's update, one change is lost. Also, `mode` is
      read three times per loop pass (lines 171, 173, 179) and can change between those reads.
      **Fix:** the web server shouldn't write `mode` itself. Have it set a request instead, e.g.
      `volatile bool web_next_mode_requested`, and let the main loop apply it (the same way the buttons
      do). Then `mode` only ever has one writer. Do the same for volume, play/pause and so on
      when those routes are added.

- [ ] **The loop stats will crash after a few hours, and the threshold is out of date.**
      In [Demo_Scripts.c:224-236](Demo_Scripts/Demo_Scripts.c#L224-L236):
      - `average_iteration + 1` wraps to `0` after 2³² iterations. The loop runs about 10⁵ times a second,
        so that's a few hours in, and the next average is then **divided by zero**.
        Use a running average with no division and no counter: `average_us += ((int32_t)current_run - (int32_t)average_us) / 64;`.
        This also removes a 64-bit division from every loop pass.
      - The `23000` limit is from 4 I2S buffers. `NUM_I2S_BUFFERS` is now 8 (about 46 ms). Compute the limit from config:
        `#define I2S_QUEUE_US (NUM_I2S_BUFFERS * SAMPLES_PER_BUFFER * 1000000ull / SAMPLE_RATE)`,
        and update the comment on line 220.
      - Times are printed as `/ 1000` → whole **ms**, so normal loop times show as "0 ms". Print µs instead.
      - `%u` with `uint32_t` gives format warnings on this toolchain. Use `%lu` with a cast, or `PRIu32`.

- [ ] **Core 1 prints the IP address 10 times a second.** With `DEBUG` on,
      [Demo_Scripts.c:99-105](Demo_Scripts/Demo_Scripts.c#L99-L105) runs on every 100 ms pass, and prints
      `0.0.0.0` until Wi-Fi connects. This floods the serial output and competes for the USB connection with the
      audio stats. Print it once, when the link comes up.

---

## 🟠 Dual-core and concurrency

The core-0 / IRQ split is well documented: the header comment in `Demo_Scripts.c`, the single-producer /
single-consumer notes in `audio.c`, and the `*_locked()` wrappers in `bt_speaker.c` are all good.

- [ ] **Core 1 doesn't do any real work yet.** lwIP and BTstack run in core 0's background interrupt (the comment
      at line 106 says so), so after Wi-Fi connects, core 1 only sleeps. The expensive work is still all
      on core 0, alongside audio: the FFT, the LED drawing and the blocking LCD I2C writes.
      **Suggestion:** do the Wi-Fi bring-up as a small state machine in core 0's main loop (it's just a status
      check), and give core 1 the visuals:
      - core 0: `pump_audio`, buttons, applying web requests
      - core 1: `spectrum_update`, `set_led_mode` / LED refresh, `update_display` (LCD)

      What has to be passed between the cores:
      - The spectrum samples. `spectrum_add_sample()` is called from `pump_audio()` (core 0), but the FFT would run
        on core 1. Use a double buffer of `SPECTRUM_FFT_SIZE` samples plus a "ready" flag, or `queue_t`
        from `pico/util/queue.h`.
      - `mode`, `volume`, `song_title` and `bt_connected`, which core 1 reads (see the next item).
- [ ] **Make shared state safe to read from another context** (this replaces the old "app_state struct" item).
      `bt_connected`, `source_playing`, `song_title` and `title_changed_at` are written in the BTstack interrupt and
      read by the main loop, and soon by core 1:
      - Mark the flags and counters `volatile`.
      - `song_title` can be read while half-written (e.g. a title change during a display update). Either
        keep a second copy and swap them, or hold a `critical_section_t` / `spin_lock` while copying it.
      - `title_changed_at` is 64 bits, so reading it isn't atomic on a 32-bit CPU. Protect it the same way.
      - Grouping all of this in one `app_state_t` with one lock (the TODO in `app_state.h`) makes the rules
        easy to follow.
- [ ] **`printf` now runs inside interrupts.** With `threadsafe_background`, every `printf` in the BTstack callbacks
      (`[A2DP]`, `[AVRCP]`, `set_song_title`) and in `webserver.c` runs in the low-priority interrupt. USB serial
      output from an interrupt can be dropped or block, and it delays SBC decoding. Keep them behind `#if DEBUG`, or
      have the callbacks record the event and let the main loop print it.
- [ ] **`led_mode_pending` is declared in `config.h`** ([config.h:84](Components/config/config.h#L84)), which is meant to
      hold constants only. Move the `extern` to `app_state.h` (it's defined in `app_state.c`), mark it
      `volatile`, and delete the commented-out copy at [Demo_Scripts.c:141](Demo_Scripts/Demo_Scripts.c#L141).

---

## 🌐 Web server (`Components/webserver/webserver.c`)

### Module structure

- [ ] **Fix `webserver.h`.** Right now it:
      - defines `static bool led_on` (every file that includes it gets its own copy);
      - declares `static` prototypes for `send_response` / `recv_cb` (gives "declared static but never defined"
        warnings in `Demo_Scripts.c`);
      - hard-codes `WIFI_SSID`;
      - has **no include guard**.

      A header should only have the public API, e.g.:
      ```c
      #ifndef WEBSERVER_H
      #define WEBSERVER_H
      #include <stdbool.h>
      void webserver_start(void);    /* call once the Wi-Fi link is up */
      #endif
      ```
      Move the includes, `led_on` and the static prototypes into `webserver.c`.
- [ ] **Move the listen setup into the web server module.** The `tcp_new` / `tcp_bind` / `tcp_listen` / `tcp_accept`
      code is in `Demo_Scripts.c`, so `accept_cb` has to be public. Put it in `webserver_start()` in
      `webserver.c`, and check every return value (`tcp_listen_with_backlog` returns `NULL` on failure).
      The Wi-Fi connect code could similarly be a `wifi.c` with `wifi_start()` / `wifi_poll()`.
- [ ] **Move the CMake settings into `Components/`.**
      - [x] `lwipopts.h` moved from `Demo_Scripts/` to `Components/config/`, next to `btstack_config.h`.
      - `components_bt_speaker` and `components_webserver` both link `pico_cyw43_arch_lwip_threadsafe_background`, so any
        project that uses Bluetooth is now also forced to build lwIP. Let each app's `CMakeLists.txt` choose the
        arch library, and have the shared libraries only depend on what they actually use.

### Carried over from the `Web_Server_Test` review (still open in `webserver.c`)

- [ ] **`recv_cb` ignores `err`**, so on error the pbuf is never freed: `if (err != ERR_OK) { if (p) pbuf_free(p); return err; }`.
- [ ] **`tcp_write` / `tcp_close` return values aren't checked.** If `tcp_close` fails, call `tcp_abort(pcb)` and return `ERR_ABRT`.
- [ ] **Every path returns `200 OK`.** Match routes properly and return `404` for unknown ones.
- [ ] **`/status` should return real state:** `{mode, volume, bt_connected, playing, title}`, not only the LED
      and uptime. Escape quotes and backslashes in `title` before putting it in JSON.
- [ ] **Use `POST` for actions** (`/mode`, `/volume`, `/playpause`, `/next`, `/prev`) and add
      `Access-Control-Allow-Methods` / `-Headers` to the `OPTIONS` response.
- [ ] **Don't hard-code the Wi-Fi name and password.** `WIFI_SSID` is hard-coded and only open networks are supported.
      Use a git-ignored `wifi_secrets.h` (with a committed `wifi_secrets.example.h`) that also allows
      `CYW43_AUTH_WPA2_AES_PSK` with a password, for a phone hotspot.
- [ ] **Anyone on the network can control the speaker** (no password, `Access-Control-Allow-Origin: *`).
      Note it as a known limitation in the report.

---

## 🟡 Medium priority

- [ ] **Add `static_assert`s** so the configuration values can't silently disagree:
      - `NUM_MODES == NUM_LED_MODES` and `MODE_SPECTRUM - 1 == fourier` (`Demo_Scripts.c` casts `(led_mode)(mode - 1)`)
      - `(RING_FRAMES & (RING_FRAMES - 1)) == 0` in `audio.c`
- [ ] **(reopened) Spectrum bands can still end up with zero bins.** The `bins == 0` guard was never added:
      [spectrum.c:174-175](Components/spectrum/spectrum.c#L174-L175) still divides by `bins`. Add
      `if (bins == 0) bins = 1;`, or check once in `spectrum_init()`.
- [ ] **`audio.c`: a stream restart can drop a little new audio.** `media_init()` (in the BTstack interrupt) only
      *requests* the reset. If the decoder pushes new frames before `pump_audio()` handles the request,
      `ring_apply_reset()` throws those new frames away too. This loses at most a few ms at the start of a stream,
      so it's low priority. If it's ever audible, store the reset point in `ring_head` when the request is made, and
      move `ring_tail` there rather than to the current head.

---

## 🟢 Cleanup

- [ ] **(reopened) `led_fill()`, `led_colors[]` and `NUM_LED_COLORS` are still there**
      ([led_matrix.c:131](Components/led_matrix/led_matrix.c#L131), [:190](Components/led_matrix/led_matrix.c#L190),
      [led_matrix.h:12-21](Components/led_matrix/led_matrix.h#L12-L21)), and nothing uses them.
- [ ] **(reopened) Leftovers from `led_mode_fourier`:** `#include <math.h>` and `SWEEP_SEC` / `KICKS_PER_SEC`
      in [led_matrix.c:5-15](Components/led_matrix/led_matrix.c#L5-L15).
- [ ] Move the `/* Modes: ... */` enum in `led_matrix.h` next to the mode functions, and fix the trailing whitespace.
- [ ] Pixel art uses the literal numbers `15` and `8`. Use `LED_HEIGHT - 1` and a `SPRITE_SIZE` define.
- [ ] `led_frames_refused` goes up on every loop pass that retries, so it overstates dropped frames.
- [ ] Rename `DEBUG` in `config.h` to something like `APP_DEBUG_STATS`. A bare `DEBUG` macro can clash with
      libraries and build systems.
- [ ] Add the web server to the component list in the `Demo_Scripts.c` header comment.
- [ ] Add a `.gitattributes` with `* text=auto eol=lf`.
- [ ] **Old test projects:** `web_server_test_2` has been deleted. `Web_Server_Test` is now covered by the Demo:
      delete it or mark it as archived. `Bluetooth_Test`,
      `Speaker_Test` and `LCD_Test` still keep their own copies of the shared code.
- [ ] **The README is out of date.** It says the web app "still needs to be merged in" and lists `Web_Server_Test` as
      in progress. Document the dual-core / interrupt layout, the web routes, and how to open `Components/webserver/frontend/index.html`.

---

## ✅ Done

- [x] Web server integrated into the Demo: `Components/webserver/webserver.c`, `CYW43_LWIP=1`, `components_webserver` in CMake,
      and a "Change mode" button on the web page (PR #2).
- [x] Wi-Fi connects **without blocking** (`cyw43_arch_wifi_connect_async` + polling the link status), and the Demo
      keeps running if Wi-Fi fails.
- [x] Chose `threadsafe_background` and added the locking it needs: the `async_context` lock around
      every BTstack call from the main loop, `cyw43_arch_lwip_begin/end` around lwIP setup, and a single-producer /
      single-consumer audio ring with `volatile` indices and a reset done by the consumer.
- [x] Loop timing measures real per-pass time, with worst case and average (fix the issues above).
- [x] `I2S starved` counter added to the audio stats; I2S queue doubled to 8 buffers.
- [x] `avrcp_connect()` result handled correctly (no longer sets `avrcp_cid` early).
- [x] AVRCP capability flags are `static` and reset on each connection.
- [x] `STREAM_RELEASED` sets `source_playing = false`.
- [x] Not discoverable while connected, discoverable again after disconnect.
- [x] `led_mode_fourier` removed from the LED driver.
- [x] lwIP debug options are off in the Demo's `lwipopts.h`.
- [x] Earlier: `source_playing` defined once, the AVRCP capability check, the Modes test using shared code,
      `PI_F` defined once, the `LONG_PRESS_MS` comment, `LED_COLOR_MS` removed.

---

## 🧭 Next steps

1. **Fix the 🔴 bugs first.** The init-order race in particular can make a demo fail to boot.
2. **Reorganize the repository: one folder per component, each with its `.h` / `.c` files and a `.md` explaining it.**
   - [x] Each component is now in `Components/<component>/` with a `tests/` subfolder for its test projects, and each
     library in `components.cmake` has its own include directory.
   - [ ] Add a `README.md` to each component folder. It should cover: what it does, its public functions, **which core or interrupt it runs
     in**, what shared state it reads or writes, and the hardware it claims (pins, PIO, DMA).
3. **Make the web page easier to use, and add custom pixel art.**
   - Serve `index.html` from the Pico itself (lwIP `httpd` with `makefsdata`, or a `GET /` route that returns a
     string compiled into the firmware). Then there's no IP entry box and no CORS.
   - Show live state by polling `/status` once a second (mode, volume, title, connected), with
     buttons for mode, volume, play/pause and next/previous.
   - **Pixel art:** a 16×16 grid of clickable cells with a color picker, sent as `POST /pixels` with
     768 bytes of RGB (or 1536 hex characters). That's bigger than the current 128-byte `req` buffer and can
     arrive in several TCP segments, so keep a per-connection buffer (`tcp_arg`) and wait until
     `Content-Length` bytes have arrived. Copy the pixels into a `custom_art[256]` buffer and set a
     "pending" flag. The LED code (on core 1, if you move it) then draws it like the creeper sprite. Optionally save it to
     flash so it survives a reboot.
4. **Turn the rainbow LED mode into an animation.**
   - Compute a hue per pixel, `hue = (x + y) * k + t`, with `t` increasing with time, and convert HSV to RGB.
   - Redraw at a fixed frame rate (e.g. every 33 ms, like the spectrum) instead of every `LED_REFRESH_MS`. The
     refresh timer for static modes already gives you the place to do it.
   - Each frame is 256 pixels of integer math, which is very cheap.
5. **Clean up toward industry standard.**
   - Build with `-Wall -Wextra -Werror` (the warnings listed above are a good first pass).
   - Add a `.clang-format` and run it once over everything.
   - Use one naming style (e.g. a `module_` prefix on every public function and global: `webserver_start`,
     `app_state_get_mode`).
   - Write Doxygen-style comments in the headers.
   - Remove dead code and commented-out lines.
   - Keep a short CHANGELOG or tag releases.
6. **Measure after each big change** (after fixing the init order, and after moving the visuals to core 1). Record
   worst-case loop time, underruns and `I2S starved` while streaming music and using the web page. These numbers
   are good evidence for the final report.
7. **Host-side unit tests** (normal `gcc`) for `song_title`, the button state machine, the ring buffer, the
   spectrum band math, and the web request parser (especially once `POST /pixels` exists).
8. DDOS from web server

