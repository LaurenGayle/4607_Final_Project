# 4607_Final_Project

## Project Goal
The goal of this project is to design and implement a sound-reactive speaker that connects to a laptop over bluetooth to play audio files, changing the behavior of an LCD matrix based on the audio file played. As a popular kind of product on the market right now, we believe that it would be very beneficial to our learning to see how this speaker works at a low level, along with learning about communication protocols, audio analysis, multiprocessing, and the manipulation of inputs and outputs to control a device.

## Components
![Block Diagram of Project Components](component_layout.png)

## Current Layout
### Test Scripts
Currently, we are testing the components of the speaker individually
- *Speaker_Test* - Plays tones from each speaker to ensure that they can be controlled by the Pico individually and together. (**Working**)
- *LCD_Test* - Use the buttons to display Mode and Volume on the LCD screen connected to an I2C breakout board. (**Working**)
- *Bluetooth_Test* - connect to the pico via bluetooth and play a audio file from the speakers. (**Working**)
- *LED_Matrix_Test* - flash a pattern on the LED matrix (**Working**)
- *Web_Server_Test* - Turn off and on the onboard LED via a python webapp. (**In progress**)
- *LED_Matrix_Modes_Test* - Mode button cycles the LED matrix modes (pixel art, rainbow, fourier). Fourier mode shows the audio spectrum of a generated test signal, which also checks the matrix orientation. (**In progress**)

### Demo Script (In Progress)
- Currently combines all components sans the Web App
    - Both the web app and avrcp for song title display need worked on.

#### Shared Components (`Shared/`)
Each component has a `.h` file (the functions other files can call) and a `.c` file (the implementation). They live **once** in `Shared/` and every project uses them from there. Do not copy them into a project folder.

`Shared/shared.cmake` turns each component into a CMake library (`shared_<name>`). A project uses components like this (see `LED_Matrix_Modes_Test/CMakeLists.txt`):

```cmake
pico_sdk_init()
include(${CMAKE_CURRENT_LIST_DIR}/../Shared/shared.cmake)
add_executable(My_Test My_Test.c)
target_link_libraries(My_Test pico_stdlib shared_led_matrix shared_buttons)
```

Linking a component also brings in its `.c` file, the `Shared/` include path, the SDK libraries it needs and the other components it uses (e.g. `shared_audio` brings `shared_app_state` and `shared_spectrum`). New components need an entry in `shared.cmake`.

`Demo_Scripts.c` only sets everything up and runs the main loop.

| File | Purpose |
|---|---|
| `Demo_Scripts.c` | `main()`: initializes each component, then loops forever polling Bluetooth, feeding audio, reading buttons and refreshing the LCD |
| `config.h` | All pin numbers, timings and buffer sizes in one place (header only) |
| `app_state.h/.c` | State shared between components: mode, volume, Bluetooth connection status, song title |
| `audio.h/.c` | PCM ring buffer, SBC decoding and I2S output to the MAX98357A amps, including volume scaling |
| `bt_speaker.h/.c` | Bluetooth A2DP sink (receives audio) and AVRCP controller (reads the song title), plus pairing |
| `song_title.h/.c` | Converts the UTF-8 song title from AVRCP to plain ASCII the LCD can show |
| `lcd.h/.c` | Low-level driver for the 16x2 LCD behind the PCF8574 I2C backpack |
| `display.h/.c` | Decides what each LCD line shows (mode, volume, song title with scrolling) |
| `buttons.h/.c` | Debounced Vol+, Vol- and Mode buttons |
| `led_matrix.h/.c` | 16x16 WS2812 LED matrix driven by PIO + DMA: solid fills and per-pixel drawing |
| `spectrum.h/.c` | Audio spectrum visualizer: FFT of the audio going to the speakers -> 16 bars on the LED matrix (Mode 3) |
| `btstack_config.h` | BTstack (Bluetooth library) settings |

Data flow for audio: `bt_speaker` receives packets -> `audio` decodes SBC into a ring buffer -> `audio` sends the buffer over I2S to the speakers.

Data flow for the visualizer: `audio` passes every sample it sends to the speakers to `spectrum` -> every 33 ms `spectrum` runs a 1024-point FFT on the newest samples, groups the bins into 16 log-spaced bands (50 Hz - 16 kHz, bass on the left) and draws them as bars (green -> yellow -> red, white peak dots). The scale adjusts to the song's loudness. Tuning values (`SPECTRUM_*`) and the matrix wiring (`LED_SERPENTINE`, `LED_FLIP_X`, ...) are in `config.h`.

The Pico SDK only builds files listed in CMake: new `.c` files in `Shared/` need an entry in `Shared/shared.cmake`, and `.c` files inside a project folder must be added to its `add_executable`.


### Final Script (TODO)
- This will be the adapted from the demo script, cleaned and organized for the final product.
