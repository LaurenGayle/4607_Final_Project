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

## Important Functions

| Function | What it does |
|---|---|
| `webserver_start()` | Starts listening for HTTP connections. Call once, after Wi-Fi is connected, from thread context (not from an lwIP callback). Returns false if lwIP ran out of memory or the port is taken. |

The app must link an lwIP CYW43 arch library (`pico_cyw43_arch_lwip_*`).
