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

### Demo Script (In Progress)
- Currently combines all components sans the Web App
    - Both the web app and avrcp for song title display need worked on.

#### Demo_Scripts Code Layout
Each component has a `.h` file (the functions other files can call) and a `.c` file (the implementation). `Demo_Scripts.c` only sets everything up and runs the main loop.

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
| `led_matrix.h/.c` | 16x16 WS2812 LED matrix driven by PIO + DMA |
| `btstack_config.h` | BTstack (Bluetooth library) settings |

Data flow for audio: `bt_speaker` receives packets -> `audio` decodes SBC into a ring buffer -> `audio` sends the buffer over I2S to the speakers.

New `.c` files must be added to `add_executable` in `Demo_Scripts/CMakeLists.txt`.


### Final Script (TODO)
- This will be the adapted from the demo script, cleaned and organized for the final product.
