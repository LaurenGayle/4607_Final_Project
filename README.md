# 4607_Final_Project

## Project Goal
The goal of this project is to design and implement a sound-reactive speaker that connects to a laptop over bluetooth to play audio files, changing the behavior of an LCD matrix based on the audio file played. As a popular kind of product on the market right now, we believe that it would be very beneficial to our learning to see how this speaker works at a low level, along with learning about communication protocols, audio analysis, multiprocessing, and the manipulation of inputs and outputs to control a device.

## Components
![Block Diagram of Project Components](component_layout.png)

## Current Layout
### Folder Layout
```
Demo_Scripts/                 the demo that combines every component
Shared/
  shared.cmake                turns each component into a CMake library
  config/                     config.h, btstack_config.h, lwipopts.h (headers only)
  <component>/                one folder per component, e.g. lcd/
    <component>.h, .c
    tests/                    test projects for this component, e.g. lcd/tests/LCD_Test/
  webserver/frontend/         the web page (index.html) that controls the speaker
```

### Test Scripts
Currently, we are testing the components of the speaker individually. Each test project is in the `tests/` folder of the component it tests:
- *Speaker_Test* (`Shared/audio/tests/`) - Plays tones from each speaker to ensure that they can be controlled by the Pico individually and together. (**Working**)
- *LCD_Test* (`Shared/lcd/tests/`) - Use the buttons to display Mode and Volume on the LCD screen connected to an I2C breakout board. (**Working**)
- *Bluetooth_Test* (`Shared/bt_speaker/tests/`) - connect to the pico via bluetooth and play a audio file from the speakers. (**Working**)
- *LED_Matrix_Test* (`Shared/led_matrix/tests/`) - flash a pattern on the LED matrix (**Working**)
- *Web_Server_Test* (`Shared/webserver/tests/`, along with `web_server_test_2`) - Turn off and on the onboard LED via a python webapp. (**In progress**)
- *LED_Matrix_Modes_Test* (`Shared/led_matrix/tests/`) - Mode button cycles the LED matrix modes (pixel art, rainbow, fourier). Fourier mode shows the audio spectrum of a generated test signal, which also checks the matrix orientation. (**Working**)

### Demo Script (In Progress)
- Currently combines all components except the web app
    - AVRCP is in place: the song title shows on the LCD, and the buttons send play/pause and next/previous track to the phone or laptop.
    - The web app still needs to be merged in once `Web_Server_Test` is finished.

#### Shared Components (`Shared/`)
Each component has a `.h` file (the functions other files can call) and a `.c` file (the implementation). Each component has its own folder, `Shared/<component>/`, and every project uses it from there. Do not copy them into a project folder. Test projects for a component go in its `tests/` subfolder.

`Shared/shared.cmake` turns each component into a CMake library (`shared_<name>`). A project uses components like this (see `Demo_Scripts/CMakeLists.txt`):

```cmake
pico_sdk_init()
include(${CMAKE_CURRENT_LIST_DIR}/../Shared/shared.cmake)
add_executable(My_Test My_Test.c)
target_link_libraries(My_Test pico_stdlib shared_led_matrix shared_buttons)
```

A test project inside `Shared/<component>/tests/<Test>/` is three folders below `Shared/`, so it uses `include(${CMAKE_CURRENT_LIST_DIR}/../../../shared.cmake)` (see `Shared/led_matrix/tests/LED_Matrix_Modes_Test/CMakeLists.txt`).

Linking a component also brings in its `.c` file, the include path of its folder, the SDK libraries it needs and the other components it uses (e.g. `shared_audio` brings `shared_app_state` and `shared_spectrum`). A component can only include the headers of the components it links. New components need a folder and an entry in `shared.cmake`.

`Demo_Scripts.c` only sets everything up and runs the main loop.

| File | Purpose |
|---|---|
| `Demo_Scripts.c` | `main()`: initializes each component, then loops forever polling Bluetooth, feeding audio, reading buttons and refreshing the LCD |
| `config/config.h` | All pin numbers, timings and buffer sizes in one place (header only) |
| `app_state.h/.c` | State shared between components: mode, volume, Bluetooth connection status, song title |
| `audio.h/.c` | PCM ring buffer, SBC decoding and I2S output to the MAX98357A amps, including volume scaling |
| `bt_speaker.h/.c` | Bluetooth A2DP sink (receives audio) and AVRCP controller (reads the song title), plus pairing |
| `song_title.h/.c` | Converts the UTF-8 song title from AVRCP to plain ASCII the LCD can show |
| `lcd.h/.c` | Low-level driver for the 16x2 LCD behind the PCF8574 I2C backpack |
| `display.h/.c` | Decides what each LCD line shows (mode, volume, song title with scrolling) |
| `buttons.h/.c` | Debounced Vol+, Vol- and Mode buttons |
| `led_matrix.h/.c` | 16x16 WS2812 LED matrix driven by PIO + DMA: solid fills and per-pixel drawing |
| `spectrum.h/.c` | Audio spectrum visualizer: FFT of the audio going to the speakers -> 16 bars on the LED matrix (Mode 3) |
| `config/btstack_config.h` | BTstack (Bluetooth library) settings |

Data flow for audio: `bt_speaker` receives packets -> `audio` decodes SBC into a ring buffer -> `audio` sends the buffer over I2S to the speakers.

Data flow for the visualizer: `audio` passes every sample it sends to the speakers to `spectrum` -> every 33 ms `spectrum` runs a 1024-point FFT on the newest samples, groups the bins into 16 log-spaced bands (50 Hz - 16 kHz, bass on the left) and draws them as bars (green -> yellow -> red, white peak dots). The scale adjusts to the song's loudness. Tuning values (`SPECTRUM_*`) and the matrix wiring (`LED_SERPENTINE`, `LED_FLIP_X`, ...) are in `config.h`.

The Pico SDK only builds files listed in CMake: new `.c` files in `Shared/<component>/` need an entry in `Shared/shared.cmake`, and `.c` files inside a project folder must be added to its `add_executable`.


### Final Script (TODO)
- This will be the adapted from the demo script, cleaned and organized for the final product.

## How the Bluetooth Stack Works

The Pico W acts as a Bluetooth speaker. A phone or laptop (the **source**) pairs with it, streams music to it, and sends the song title. The Pico can also send play/pause and next/previous-track commands back to the source. All of this code is in `Shared/bt_speaker/bt_speaker.c`, with the audio decoding in `Shared/audio/audio.c`.

### Layers

Bluetooth is built in layers. Each layer uses the one below it:

```
 Profiles      A2DP (audio)                 AVRCP (remote control + song title)
                 |                            |
 Protocols     AVDTP                        AVCTP          SDP (service list)   GAP (name, pairing)
                 |                            |              |                    |
 Transport     L2CAP (splits one radio link into separate channels)              |
                 |                                                                |
 Host/radio    HCI (commands and events between BTstack and the radio chip) ------+
                 |
 Hardware      CYW43439 radio chip on the Pico W
```

- **BTstack** is the Bluetooth library adapted from pico-examples, [bluetooth/config/btstack_config_common.h](https://github.com/raspberrypi/pico-examples/blob/master/bluetooth/config/btstack_config_common.h) (logging, HCI buffer, and NVM link-key settings are taken from here) and from BTstack porting guide, ["Configuration in btstack_config.h](https://bluekitchen-gmbh.com/btstack/develop/#how_to/#sec:btstackConfigHowTo) (meaning of the MAX_NR_* static memory pool limits).
- The **CYW43439** chip handles the radio itself. BTstack talks to it over HCI.
- The project links `pico_cyw43_arch_poll`. In this mode BTstack never runs in the background: it only does work when the main loop calls `cyw43_arch_poll()`. All Bluetooth callbacks therefore run from the main loop, so shared state needs no locks.
- `Shared/config/btstack_config.h` sets BTstack's limits: buffer sizes, one A2DP connection, two AVRCP connections, and the unused features (RFCOMM, HFP, HID) set to zero.

### Acronyms

| Acronym | Stands for | What it does here |
|---|---|---|
| **A2DP** | Advanced Audio Distribution Profile | The Bluetooth profile for streaming stereo audio. The phone is the *source*; the Pico is the *sink*. |
| **AVRCP** | Audio/Video Remote Control Profile | Carries play/pause/skip commands and track information such as the song title. |
| **AVDTP** | Audio/Video Distribution Transport Protocol | Sets up the audio stream (the codec and its settings) and carries the audio packets for A2DP. |
| **AVCTP** | Audio/Video Control Transport Protocol | Carries AVRCP messages. |
| **SBC** | Subband Codec | The audio compression format that every A2DP device must support. The Pico decodes it back into PCM samples. |
| **PCM** | Pulse-Code Modulation | Plain, uncompressed audio samples (16-bit numbers). |
| **RTP** | Real-time Transport Protocol | The 12-byte header on each audio packet (sequence number, timestamp). `audio.c` skips it to reach the SBC data. |
| **SDP** | Service Discovery Protocol | Lets the phone ask the Pico which services it offers ("I am a speaker, and I support AVRCP"). |
| **L2CAP** | Logical Link Control and Adaptation Protocol | Splits one radio connection into separate channels, so audio, control and SDP don't interfere. |
| **HCI** | Host Controller Interface | The interface between BTstack (the *host*) and the radio chip (the *controller*). Events such as "pairing requested" arrive over HCI. |
| **GAP** | Generic Access Profile | Sets the device name, whether it can be found and connected to, and how pairing works. |
| **SSP** | Secure Simple Pairing | The modern pairing method. The Pico uses its "Just Works" mode, which needs no button press or PIN. |
| **PIN** | Personal Identification Number | The code used by older (legacy) pairing. The Pico always answers `0000`. |
| **BD_ADDR** | Bluetooth Device Address | A device's unique 48-bit hardware address, similar to a MAC address. Type `bd_addr_t` in BTstack. |
| **CID** | Connection Identifier | BTstack's number for one open connection. `avrcp_cid` is 0 when AVRCP is not connected. |
| **SEID** | Stream Endpoint Identifier | AVDTP's number for one audio endpoint. The Pico has only one. |
| **CoD** | Class of Device | A code that tells the phone what kind of device this is. `0x240414` means Audio/Video: Loudspeaker, so the phone shows a speaker icon. |
| **LM** | Link Manager | The part of the radio that manages the link. Used in `LM_LINK_POLICY_...` settings. |
| **I2S** | Inter-IC Sound | The serial bus that sends the decoded audio from the Pico to the MAX98357A amplifiers. |
| **CYW43** | Infineon (formerly Cypress) CYW43439 | The Wi-Fi and Bluetooth chip on the Pico W. It also controls the onboard LED. |

### What happens when a phone connects

1. **Startup.** `main()` calls `cyw43_arch_init()`, then `bluetooth_init()`. The Pico becomes visible as "Pico Speaker" followed by its address.
2. **Pairing.** The phone pairs. `hci_packet_handler` accepts automatically: "Just Works" for SSP, or PIN `0000` for legacy pairing.
3. **Discovery.** The phone reads the Pico's SDP records and sees an A2DP sink (speaker) and AVRCP support.
4. **Codec setup.** Over AVDTP, the phone picks SBC settings from the list in `sbc_capabilities`. Only 44.1 kHz is offered, so the I2S clock never has to change.
5. **Stream established.** The Pico saves the phone's address, sets `bt_connected` and turns on the onboard LED. It also starts a 2-second timer (`AVRCP_CONNECT_DELAY_MS`): if the phone hasn't opened AVRCP by then, the Pico opens it itself.
6. **AVRCP connected.** The Pico asks which notifications the phone supports, then signs up for "track changed" and "playback status changed".
7. **Music plays.** Each audio packet goes to `handle_media_packet()` in `audio.c`. It skips the RTP header, decodes the SBC frames to PCM and puts the samples in the ring buffer. The I2S output then sends them to the speakers.
8. **Song changes.** The phone sends "track changed". The Pico asks for the now-playing info, and the title goes to `set_song_title()` for the LCD.
9. **Disconnect.** Audio stops, the title is cleared, the LED turns off and the Pico waits for a new device.

### Important functions

**Public functions** (declared in `bt_speaker.h`, called from `Demo_Scripts.c`):

| Function | What it does |
|---|---|
| `bluetooth_init()` | Sets up every layer (L2CAP, SDP, A2DP, AVRCP), registers the event handlers, creates the SBC stream endpoint, publishes the SDP records, sets the name and CoD, makes the Pico discoverable and turns the radio on. Must be called after `cyw43_arch_init()`. |
| `bluetooth_toggle_play_pause()` | Sends pause if the source is playing, or play if it is paused. It flips `source_playing` right away; the source's next status notification corrects it if needed. |
| `bluetooth_next_track()` / `bluetooth_previous_track()` | Asks the source to skip forward or back. |

All three control functions do nothing if AVRCP is not connected.

**Event handlers** (inside `bt_speaker.c`; BTstack calls them when something happens):

| Handler | Reacts to |
|---|---|
| `hci_packet_handler` | The stack being ready (prints the Pico's address) and pairing requests (accepts them automatically). |
| `a2dp_sink_packet_handler` | The audio stream: codec chosen, stream connected, started, paused, released and disconnected. Starts and stops the audio output to match. |
| `avrcp_packet_handler` | AVRCP connecting and disconnecting. Stores `avrcp_cid` and asks the source which notifications it supports. |
| `avrcp_controller_packet_handler` | Information from the source: supported notifications, play/pause status changes, track changes and the song title. |
| `avrcp_target_packet_handler` | Nothing. BTstack requires a handler for the AVRCP target role, but the project doesn't use it. |
| `avrcp_connect_timeout` | The 2-second timer. Opens AVRCP from the Pico's side if the source didn't. |

**Audio functions** (in `audio.c`, called from the Bluetooth code):

| Function | What it does |
|---|---|
| `media_init()` | Creates the SBC decoder and empties the ring buffer when a stream starts. |
| `handle_media_packet()` | Receives each audio packet, skips the headers and decodes the SBC frames into the ring buffer. |
| `audio_stream_pause()` / `audio_stream_stop()` | Empty the ring buffer when the stream pauses; on stop, the decoder is also removed. |
