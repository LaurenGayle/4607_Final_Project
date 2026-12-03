/*
 * Debounced push buttons (wired to GND, internal pull-ups).
 */
#ifndef DEMO_BUTTONS_H
#define DEMO_BUTTONS_H

#include <stdbool.h>
#include "pico/stdlib.h"

typedef struct {
    uint pin;
    bool last_raw;            /* last reading, pressed = true */
    bool stable;              /* debounced state */
    absolute_time_t changed;  /* when last_raw last changed */
    absolute_time_t pressed_at; /* when the debounced press started */
    bool long_sent;           /* long press already reported for this press */
} button_t;

typedef enum {
    BUTTON_NONE,
    BUTTON_SHORT,             /* released before LONG_PRESS_MS */
    BUTTON_LONG               /* held for LONG_PRESS_MS (reported once, while still held) */
} button_event_t;

/* Configures the pin as an input with pull-up. */
void button_init(button_t *b, uint pin);

/* Returns true once per press (on the debounced press edge). */
bool button_was_pressed(button_t *b);

/* Short / long press detection. A short press is reported on release, so a
 * long press never also counts as a short one. Use either this or
 * button_was_pressed() for a given button, not both. */
button_event_t button_poll(button_t *b);

#endif /* DEMO_BUTTONS_H */
