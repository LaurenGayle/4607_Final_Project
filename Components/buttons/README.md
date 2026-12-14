# Buttons Component

## Description

The buttons component reads the three push buttons (Vol+, Vol-, Mode) and handles debouncing. The buttons are wired to GND and use the Pico's internal pull-ups, so a pressed button reads low.

A press only counts once the reading has stayed the same for `DEBOUNCE_US` (20 ms). The component can also tell short presses from long presses: holding a button for `LONG_PRESS_MS` (800 ms) reports a long press, which the main loop uses for play/pause, next track and previous track. Pin numbers and timings are in `config.h`.

## Important Functions

| Function | What it does |
|---|---|
| `button_init(b, pin)` | Sets up a `button_t` and configures the pin as an input with pull-up. |
| `button_was_pressed(b)` | Returns true once per press, on the debounced press. |
| `button_poll(b)` | Returns `BUTTON_SHORT` (reported on release), `BUTTON_LONG` (reported once, while still held) or `BUTTON_NONE`. A long press never also counts as a short one. |

Use either `button_was_pressed()` or `button_poll()` for a given button, not both.
