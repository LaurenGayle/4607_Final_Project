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
} button_t;

/* Configures the pin as an input with pull-up. */
void button_init(button_t *b, uint pin);

/* Returns true once per press (on the debounced press edge). */
bool button_was_pressed(button_t *b);

#endif /* DEMO_BUTTONS_H */
