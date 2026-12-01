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
