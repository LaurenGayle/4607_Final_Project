# 4607_Final_Project

## Project Goal
The goal of this project is to design and implement a sound-reactive speaker that connects to a laptop over bluetooth to play audio files, changing the behavior of an LCD matrix based on the audio file played. As a popular kind of product on the market right now, we believe that it would be very beneficial to our learning to see how this speaker works at a low level, along with learning about communication protocols, audio analysis, multiprocessing, and the manipulation of inputs and outputs to control a device.

## Components
![Block Diagram of Project Components](component_layout.png)

## Current Layout
### Folder Layout
```
Demo_Scripts/                 the demo that combines every component
Components/
  components.cmake            turns each component into a CMake library
  config/                     config.h, btstack_config.h, lwipopts.h (headers only)
  <component>/                one folder per component, e.g. lcd/
    <component>.h, .c
    tests/                    test projects for this component, e.g. lcd/tests/LCD_Test/
  webserver/frontend/         the web page (index.html) that controls the speaker
```

### Test Scripts
Currently, we are testing the components of the speaker individually. Each test project is in the `tests/` folder of the component it tests:
- *Speaker_Test* (`Components/audio/tests/`) - Plays tones from each speaker to ensure that they can be controlled by the Pico individually and together. (**Working**)
- *LCD_Test* (`Components/lcd/tests/`) - Use the buttons to display Mode and Volume on the LCD screen connected to an I2C breakout board. (**Working**)
- *Bluetooth_Test* (`Components/bt_speaker/tests/`) - connect to the pico via bluetooth and play a audio file from the speakers. (**Working**)
- *LED_Matrix_Test* (`Components/led_matrix/tests/`) - flash a pattern on the LED matrix (**Working**)
- *Web_Server_Test* (`Components/webserver/tests/`) - Turn off and on the onboard LED via a python webapp. (**In progress**)
- *LED_Matrix_Modes_Test* (`Components/led_matrix/tests/`) - Mode button cycles the LED matrix modes (pixel art, rainbow, fourier). Fourier mode shows the audio spectrum of a generated test signal, which also checks the matrix orientation. (**Working**)

### Demo Script (In Progress)
- Currently combines all components except the web app
    - AVRCP is in place: the song title shows on the LCD, and the buttons send play/pause and next/previous track to the phone or laptop.
    - The web app still needs to be merged in once `Web_Server_Test` is finished.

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

`Demo_Scripts.c` only sets everything up and runs the main loop.

| File | Purpose |
|---|---|
| `Demo_Scripts.c` | `main()`: initializes each component, then loops forever polling Bluetooth, feeding audio, reading buttons and refreshing the LCD |
| `config/config.h` | All pin numbers, timings and buffer sizes in one place (header only) |
| `app_state.h/.c` | State shared between components: mode, volume, Bluetooth connection status, song title |
| `audio.h/.c` | PCM ring buffer, SBC decoding and I2S output to the MAX98357A amps, including volume scaling |
| `bt_speaker.h/.c` | Bluetooth A2DP sink (receives audio) and AVRCP controller (reads the song title), plus pairing |
| `lcd.h/.c` | Everything for the 16x2 LCD: the driver for the PCF8574 I2C backpack, what each line shows (mode, volume, song title with scrolling), and converting the UTF-8 song title from AVRCP to plain ASCII the LCD can show |
| `buttons.h/.c` | Debounced Vol+, Vol- and Mode buttons |
| `led_matrix.h/.c` | 16x16 WS2812 LED matrix driven by PIO + DMA: solid fills and per-pixel drawing |
| `spectrum.h/.c` | Audio spectrum visualizer: FFT of the audio going to the speakers -> 16 bars on the LED matrix (Mode 3) |
| `config/btstack_config.h` | BTstack (Bluetooth library) settings |

Data flow for audio: `bt_speaker` receives packets -> `audio` decodes SBC into a ring buffer -> `audio` sends the buffer over I2S to the speakers.

Data flow for the visualizer: `audio` passes every sample it sends to the speakers to `spectrum` -> every 33 ms `spectrum` runs a 1024-point FFT on the newest samples, groups the bins into 16 log-spaced bands (50 Hz - 16 kHz, bass on the left) and draws them as bars (green -> yellow -> red, white peak dots). The scale adjusts to the song's loudness. Tuning values (`SPECTRUM_*`) and the matrix wiring (`LED_SERPENTINE`, `LED_FLIP_X`, ...) are in `config.h`.

The Pico SDK only builds files listed in CMake: new `.c` files in `Components/<component>/` need an entry in `Components/components.cmake`, and `.c` files inside a project folder must be added to its `add_executable`.


### Final Script (TODO)
- This will be the adapted from the demo script, cleaned and organized for the final product.

## Known Limitations
- **Anyone on the same Wi-Fi network can control the speaker.** The web page has no password: anyone who can reach the Pico's IP address can change the LED mode and draw on the matrix. Requests from *other websites* are refused (actions must be `POST`, and a `POST` whose `Origin` doesn't match the Pico is rejected with `403`), but a person on the network can still use the page or send requests directly. The connection is plain HTTP, so it is not encrypted either.
- **Anyone nearby can pair over Bluetooth while the speaker is discoverable.** Pairing uses "Just Works" (no confirmation) or the fixed PIN `0000`, because the speaker has no screen or keypad to confirm a code. The speaker stops being discoverable once a device is connected and becomes discoverable again when it disconnects.
- **Limited simultaneous web connections.** lwIP holds a few TCP connections at once (`MEMP_NUM_TCP_PCB`, 5 by default). Connections that stay idle are dropped after about 4 seconds so they can't use up the slots, but a flood of active requests can still make the page slow to load.

## AI use Statement
- AI tools were used to