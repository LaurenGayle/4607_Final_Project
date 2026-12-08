/*
 * Debounced push buttons (wired to GND, internal pull-ups).
 */
#include "pico/stdlib.h"
#include "config.h"
#include "buttons.h"

void button_init(button_t *b, uint pin) {
    b->pin = pin;
    b->last_raw = false;
    b->stable = false;
    b->changed = get_absolute_time();
    b->pressed_at = b->changed;
    b->long_sent = false;
    gpio_init(pin);
    gpio_set_dir(pin, GPIO_IN);
    gpio_pull_up(pin);        /* button pulls the pin to GND when pressed */
}

bool button_was_pressed(button_t *b) {
    bool raw = !gpio_get(b->pin);   /* active low */
    absolute_time_t now = get_absolute_time();

    if (raw != b->last_raw) {
        b->last_raw = raw;
        b->changed = now;
    }

    if (raw != b->stable && absolute_time_diff_us(b->changed, now) > DEBOUNCE_US) {
        b->stable = raw;
        return raw;                 /* true only on press, not release */
    }
    return false;
}

button_event_t button_poll(button_t *b) {
    absolute_time_t now = get_absolute_time();
    bool was_down = b->stable;
    bool pressed = button_was_pressed(b);   /* updates b->stable */

    if (pressed) {                          /* press edge: start timing */
        b->pressed_at = now;
        b->long_sent = false;
        return BUTTON_NONE;
    }
    if (b->stable) {                        /* still held */
        if (!b->long_sent &&
            absolute_time_diff_us(b->pressed_at, now) >= (int64_t)LONG_PRESS_MS * 1000) {
            b->long_sent = true;
            return BUTTON_LONG;
        }
        return BUTTON_NONE;
    }
    if (was_down) {                         /* release edge */
        return b->long_sent ? BUTTON_NONE : BUTTON_SHORT;
    }
    return BUTTON_NONE;
}
