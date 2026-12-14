# Config Component

## Description

This is where all the configuration for the project lives: pin numbers, timings, buffer sizes and library settings. It has no code of its own; the other components include these headers.

| File | What it holds |
|---|---|
| `config.h` | Project settings: LCD I2C pins and address, button pins and debounce/long-press times, volume range and gain, song-title scrolling, LED matrix pin, size, brightness and wiring layout, spectrum settings, Bluetooth device name, I2S pins, sample rate and audio buffer sizes. |
| `btstack_config.h` | BTstack settings: HCI buffer sizes and memory pool limits, sized for one A2DP sink plus AVRCP. Unused features (RFCOMM, HFP, HID) are set to zero. Paired-device link keys are stored in flash. |
| `lwipopts.h` | lwIP (TCP/IP stack) settings for the Wi-Fi web server: heap size, TCP buffers, DHCP and DNS. |
| `wifi_secrets.example.h` | Template for `wifi_secrets.h`, with placeholder values. Committed. |
| `wifi_secrets.h` | The Wi-Fi network name and password. Git-ignored, so passwords are never committed. |

## Setup

Copy `wifi_secrets.example.h` to `wifi_secrets.h` in this folder and fill in your network. The Wi-Fi component stops the build with an error if this file is missing.

## Changing Settings

- If the LED matrix looks mirrored, upside down or zig-zagged, change `LED_SERPENTINE`, `LED_WIRED_BY_COLUMNS`, `LED_FLIP_X` or `LED_FLIP_Y`.
- `NUM_MODES` must match the number of LED modes in `led_matrix.h`, and `RING_FRAMES` must be a power of 2. Both are checked at compile time.
- Set `APP_DEBUG_STATS` to 0 to turn off serial statistics.
