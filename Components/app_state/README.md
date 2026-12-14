# App State Component
## Description

The app state component holds the state that the other components share: volume, LED mode, whether the source is playing or paused, the Bluetooth and Wi-Fi status, the current song title, and the pixel-art canvas.

BTstack and lwIP callbacks run in an interrupt that can cut into the main loop at any point, so this component makes that sharing safe:
- Single-word values (`mode`, `volume`, `source_playing`, `bt_connected`, `wifi_ip`) are `volatile` globals.
- Mode, volume and play/pause changes are **requests**. Buttons and the web server post a request, and only the main loop applies it, so each value has one writer. A newer request replaces an older one that hasn't been applied yet.
- Larger data (the song title, the canvas) is only accessed through functions that hold a short lock (`critical_section_t`).

## Important Functions

| Function | What it does |
|---|---|
| `app_state_request_mode(m)` / `app_state_request_next_mode()` | Ask for a specific LED mode, or the next one. Safe from any context. |
| `app_state_request_volume(v)` / `app_state_request_volume_step(delta)` | Ask for a volume (clamped to `VOLUME_MIN..VOLUME_MAX`), or a step up or down. |
| `app_state_request_play_pause()` | Ask to toggle play/pause. Two requests before the main loop sees them cancel out. |
| `app_state_take_mode_request()` / `_take_volume_request()` / `_take_play_pause_request()` | **Main loop only.** Return the pending request and clear it. |
| `app_state_target_mode()` / `_target_volume()` / `_target_playing()` | The value in effect, or about to be (a pending request wins). Used for status replies. |
| `app_state_set_title()` / `app_state_get_title()` | Store or copy the song title, and when it last changed. |
| `pixel_canvas_set()` | Apply a batch of pixel updates as one change. Returns the new `pixel_canvas_version`. |
| `pixel_canvas_copy()` | Copy the whole 16x16 canvas. |
| `pixel_canvas_reset()` | Put the default picture (a creeper face) back on the canvas. |
