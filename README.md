# 4607_Final_Project

## Project Goal
The goal of this project is to design and implement a sound-reactive speaker that connects to a laptop over bluetooth to play audio files, changing the behavior of an LCD matrix based on the audio file played. As a popular kind of product on the market right now, we believe that it would be very beneficial to our learning to see how this speaker works at a low level, along with learning about communication protocols, audio analysis, multiprocessing, and the manipulation of inputs and outputs to control a device.

## Components
![Block Diagram of Project Components](wiring.png)


<details>
<summary>Text version of the wiring diagram</summary>

**Power:** A 5V LiPo board with an on/off switch powers the Pico 2 W over a USB cable. The Pico's VBUS (pin 40) and GND (pin 38) feed a shared 5V rail and ground for the amps, the LED matrix, the LCD and the level shifter.

| Pico 2 W pin | Connects to | Notes |
|---|---|---|
| GP26 (pin 31) | BCLK on Amp L and Amp R | I2S bit clock, shared by both amps |
| GP27 (pin 32) | LRC on Amp L and Amp R | I2S left/right clock, shared by both amps |
| GP28 (pin 34) | DIN on Amp L and Amp R | I2S data, shared by both amps |
| GP16 (pin 21) | 74AHCT125 input 1A | Level shifter: its output 1Y (5V) drives the 16x16 LED matrix DIN through a 330Ω resistor |
| GP4 (pin 6) | LCD1602 I2C SDA | |
| GP5 (pin 7) | LCD1602 I2C SCL | |
| GP13 (pin 17) | Vol + button | |
| GP14 (pin 19) | Mode button | |
| GP15 (pin 20) | Vol − button | |
| VBUS (pin 40) | 5V rail | |
| GND (pin 38) | Common ground | |

**Speakers:** Amp L drives Spk L and Amp R drives Spk R, each over two wires.

</details>

## Getting Started
1. **Wi-Fi credentials.** Copy `Components/config/wifi_secrets.example.h` to `Components/config/wifi_secrets.h` (same folder) and fill in the network the Pico should join (`WIFI_PASSWORD` = `NULL` for an open network). `wifi_secrets.h` is git-ignored, so the password never gets committed; the build stops with instructions if it is missing.
2. **Build and flash** `Demo_Scripts/` with the Raspberry Pi Pico VS Code extension (Pico SDK 2.3.1 + Pico Extras, board `pico2_w`), then copy `Demo_Scripts.uf2` to the Pico.
3. **Pair** a phone or laptop with "Pico Speaker XX:XX:..." over Bluetooth and play music.
4. **Open the web page:** while a device is connected and no song title is showing, line 2 of the LCD shows the Pico's IP address. Open `http://<that address>/` in a browser on the same network.

## Current Layout
### Folder Layout
```
Demo_Scripts/                 the demo that combines every component
Components/
  components.cmake            turns each component into a CMake library
  config/                     headers only: config.h (pins, timings, sizes), btstack_config.h,
                              lwipopts.h, wifi_secrets.h (git-ignored) + wifi_secrets.example.h
  <component>/                one folder per component, e.g. lcd/
    <component>.h, .c
    tests/                    test projects for this component, e.g. lcd/tests/LCD_Test/
  webserver/frontend/         the web page (index.html), compiled into the firmware
```

### Test Scripts
Each test project is in the `tests/` folder of the component it tests:
- *Speaker_Test* (`Components/audio/tests/`) - Plays tones from each speaker over I2S, with no Bluetooth, to check that the amps and speakers work individually and together. A standalone hardware bring-up test. (**Working**)
- *LCD_Test* (`Components/lcd/tests/`) - Use the buttons to display Mode and Volume on the LCD, with I2C diagnostics (bus scan, pin levels, error counts). A standalone hardware bring-up test. (**Working**)
- *Bluetooth_Test* (`Components/bluetooth/tests/`) - Pair a phone or laptop and play audio (e.g. `channel_test.wav`) through the speakers; prints the song title. Uses the shared `bluetooth` and `audio` components, Bluetooth only (no Wi-Fi). (**Working**)
- *LED_Matrix_Test* (`Components/led_matrix/tests/`) - Flash a pattern on the LED matrix. (**Working**)
- *LED_Matrix_Modes_Test* (`Components/led_matrix/tests/`) - Mode button cycles the LED matrix modes (pixel art, rainbow, fourier). Fourier mode shows the audio spectrum of a generated test signal, which also checks the matrix orientation. (**Working**)
- *WiFi_Test* (`Components/webserver/tests/`) - Joins an open network and prints the IP address and MAC (for networks that register devices by MAC). (**Working**)
- *Web_Server_Test* (`Components/webserver/tests/`) - **Archived**: the first web server experiment (onboard LED on/off). Replaced by the Demo's web server; kept for reference.

### Demo Script
`Demo_Scripts/` combines every component:
- **Bluetooth speaker:** A2DP audio over I2S to the two speakers; AVRCP for the song title and for play/pause and next/previous track.
- **LCD:** line 1 shows the mode; line 2 shows the scrolling song title, the volume for a few seconds after it changes, or the Pico's IP address.
- **Buttons:** Mode (short press = next mode, long press = play/pause), Vol+ / Vol- (short press = volume, long press = next / previous track).
- **LED matrix modes:** 1 = pixel art (drawn from the web page), 2 = animated rainbow, 3 = audio spectrum analyzer.
- **Web page:** served by the Pico. It shows the song title, play state and volume; has play/pause, volume and mode buttons; and has a 16x16 canvas for drawing on the matrix, kept in sync between everyone who has the page open.

### How It Runs (cores and interrupts)
The Demo links `pico_cyw43_arch_lwip_threadsafe_background`, so the Bluetooth (BTstack) and Wi-Fi (lwIP) stacks run in a low-priority interrupt on core 0 rather than being polled.

| Where | What runs there |
|---|---|
| Core 0, main loop | Feeds audio to I2S (never sleeps), reads the buttons, applies mode / volume / play-pause requests, draws the LED matrix, updates the LCD, prints logged messages |
| Core 0, low-priority IRQ | BTstack (Bluetooth events, SBC decoding into the audio ring buffer, song title) and lwIP (the web server's callbacks) |
| Core 1 | Joins Wi-Fi and starts the web server, then idles |

Rules that keep this safe (details at the top of `app_state.h`):
- **One writer:** `mode` and `volume` are only changed by the main loop. The buttons and the web page post a *request*, and the main loop applies it.
- **One lock for shared data:** the song title, the pixel canvas and pending requests are only read or written through `app_state` functions that hold a lock while copying.
- **No `printf` in interrupts:** interrupt code calls `event_log()`, which stores the message; the main loop prints it.
- **BTstack / lwIP calls from outside their interrupt** take the CYW43 async-context lock (`bluetooth.c`, `wifi.c` and `webserver_start()` do this).

### Web Page and Routes
Open `http://<pico-ip>/`. Every action is `POST`, and a `POST` from another website is refused (`403`).

| Route | What it does |
|---|---|
| `GET /` | The control page (`Components/webserver/frontend/index.html`, compiled into the firmware) |
| `GET /status` | JSON: mode, volume, volume_max, bt_connected, playing, title, canvas version, uptime |
| `POST /mode` | Next LED matrix mode (like the Mode button) |
| `POST /volume` | Body `up`, `down` or a number 0-10 |
| `POST /playpause` | Play / pause the connected phone (`409` if none is connected) |
| `GET /pixels` | The pixel-art canvas as hex RGB, row by row |
| `POST /pixels/set` | Body `IIRRGGBB...` (pixel index + color, up to 64 pixels); switches to mode 1 |
| `POST /pixels/reset` | Puts the default creeper face back; switches to mode 1 |

The page's grid size, pixels per request and number of modes are checked against the firmware at build time, so changing one side without the other fails the build.

#### Components (`Components/`)
Each component has a `.h` file (the functions other files can call) and a `.c` file (the implementation). Each component has its own folder, `Components/<component>/`, and every project uses it from there. Do not copy them into a project folder. Test projects for a component go in its `tests/` subfolder.

`Components/components.cmake` turns each component into a CMake library (`components_<name>`). A project uses components like this (see `Demo_Scripts/CMakeLists.txt`):

```cmake
pico_sdk_init()
include(${CMAKE_CURRENT_LIST_DIR}/../Components/components.cmake)
add_executable(My_Test My_Test.c)
target_link_libraries(My_Test pico_stdlib components_led_matrix components_buttons)
```

A test project inside `Components/<component>/tests/<Test>/` is three folders below `Components/`, so it uses `include(${CMAKE_CURRENT_LIST_DIR}/../../../components.cmake)` (see `Components/led_matrix/tests/LED_Matrix_Modes_Test/CMakeLists.txt`).

Linking a component also brings in its `.c` file, the include path of its folder, the SDK libraries it needs and the other components it uses (e.g. `components_audio` brings `components_app_state` and `components_spectrum`). A component can only include the headers of the components it links. New components need a folder and an entry in `components.cmake`.

**Wireless chip:** `components_bluetooth`, `components_wifi` and `components_webserver` leave the choice of CYW43 library to the project. Link exactly one: `pico_cyw43_arch_lwip_threadsafe_background` for Bluetooth + Wi-Fi (the Demo), or `pico_cyw43_arch_none` for Bluetooth only (Bluetooth_Test).

`Demo_Scripts.c` only sets everything up and runs the main loop.

| File | Purpose |
|---|---|
| `Demo_Scripts.c` | `main()`: initializes each component, starts core 1, then loops forever feeding audio, reading buttons, applying requests and refreshing the LEDs and LCD |
| `config/config.h` | All pin numbers, timings and buffer sizes in one place (header only) |
| `app_state.h/.c` | State shared between components and contexts (mode, volume, Bluetooth status, song title, pixel canvas), the lock that protects it, and the mode / volume / play-pause requests |
| `audio.h/.c` | PCM ring buffer, SBC decoding and I2S output to the MAX98357A amps, including volume scaling |
| `bt_bluetooth.h, bluetooth.c` | Bluetooth A2DP sink (receives audio) and AVRCP controller (song title, play/pause, next/previous), plus pairing |
| `lcd.h/.c` | Everything for the 16x2 LCD: the driver for the PCF8574 I2C backpack, what each line shows (mode, volume, song title with scrolling, IP address), and converting the UTF-8 song title from AVRCP to plain ASCII the LCD can show |
| `buttons.h/.c` | Debounced Vol+, Vol- and Mode buttons with short / long press |
| `led_matrix.h/.c` | 16x16 WS2812 LED matrix driven by PIO + DMA: per-pixel drawing, the pixel-art and rainbow modes |
| `spectrum.h/.c` | Audio spectrum visualizer: FFT of the audio going to the speakers -> 16 bars on the LED matrix (Mode 3) |
| `wifi.h/.c` | Joins the Wi-Fi network without blocking (credentials from `config/wifi_secrets.h`) |
| `webserver.h/.c` | The web server: serves the page and the routes above |
| `event_log.h/.c` | `printf` that is safe to call from interrupts; the main loop prints the messages |
| `config/btstack_config.h` | BTstack (Bluetooth library) settings |
| `config/lwipopts.h` | lwIP (TCP/IP library) settings |

Data flow for audio: `bluetooth` receives packets -> `audio` decodes SBC into a ring buffer -> `audio` sends the buffer over I2S to the speakers.

Data flow for the visualizer: `audio` passes every sample it sends to the speakers to `spectrum` -> every 33 ms `spectrum` runs a 1024-point FFT on the newest samples, groups the bins into 16 log-spaced bands (50 Hz - 16 kHz, bass on the left) and draws them as bars (green -> yellow -> red, white peak dots). The scale adjusts to the song's loudness. Tuning values (`SPECTRUM_*`) and the matrix wiring (`LED_SERPENTINE`, `LED_FLIP_X`, ...) are in `config.h`.

The Pico SDK only builds files listed in CMake: new `.c` files in `Components/<component>/` need an entry in `Components/components.cmake`, and `.c` files inside a project folder must be added to its `add_executable`.

## Known Limitations
- **Anyone on the same Wi-Fi network can control the speaker.** The web page has no password: anyone who can reach the Pico's IP address can change the LED mode, volume and play/pause, and draw on the matrix. Requests from *other websites* are refused (actions must be `POST`, and a `POST` whose `Origin` doesn't match the Pico is rejected with `403`), but a person on the network can still use the page or send requests directly. The connection is plain HTTP, so it is not encrypted either.
- **Anyone nearby can pair over Bluetooth while the speaker is discoverable.** Pairing uses "Just Works" (no confirmation) or the fixed PIN `0000`, because the speaker has no screen or keypad to confirm a code. The speaker stops being discoverable once a device is connected and becomes discoverable again when it disconnects.
- **Limited simultaneous web connections.** lwIP holds a few TCP connections at once (`MEMP_NUM_TCP_PCB`, 5 by default). Connections that stay idle are dropped after about 4 seconds so they can't use up the slots, but a flood of active requests can still make the page slow to load.

## AI use statement
- AI tools were used to act as a code reviwer, creating a TODO.md file with identified issues for us to fix, formatting code to be consistent across theh project, and overall suggesting improvements to make our project follow a more industry standard embedded system design. It was also used to generate things like the webpage the pico hosts, as to make it neatly formatted and not pure html.