#include <stdio.h>

#include "buttons.h"
#include "config.h"
#include "pico/stdlib.h"

typedef struct {
    const char *name;
    uint pin;
    button_t button;
    bool stable_state;
    uint32_t press_count;
    uint32_t release_count;
} tested_button_t;

int main(void) {
    stdio_init_all();

    tested_button_t buttons[] = {
        {"Vol+", BTN_VOL_UP_PIN, {0}, false, 0, 0},
        {"Mode", BTN_MODE_PIN, {0}, false, 0, 0},
        {"Vol-", BTN_VOL_DOWN_PIN, {0}, false, 0, 0},
    };
    const size_t button_count = sizeof buttons / sizeof buttons[0];

    for (size_t i = 0; i < button_count; i++) {
        button_init(&buttons[i].button, buttons[i].pin);
    }

    sleep_ms(1500);
    printf("\nButton debounce test ready\n");
    printf("Press and release each external button; connect buttons between GP pin and GND.\n");
    printf("Using %u ms debounce interval. Events below are debounced state changes.\n",
           (unsigned)(DEBOUNCE_US / 1000));

    uint32_t start_ms = to_ms_since_boot(get_absolute_time());
    while (true) {
        for (size_t i = 0; i < button_count; i++) {
            button_t *button = &buttons[i].button;
            button_was_pressed(button);

            if (button->stable == buttons[i].stable_state) continue;

            buttons[i].stable_state = button->stable;
            uint32_t elapsed_ms = to_ms_since_boot(get_absolute_time()) - start_ms;
            if (button->stable) {
                buttons[i].press_count++;
                printf("[%lu ms] %s GP%u: PRESS (count %lu)\n",
                       (unsigned long)elapsed_ms, buttons[i].name, buttons[i].pin,
                       (unsigned long)buttons[i].press_count);
            } else {
                buttons[i].release_count++;
                printf("[%lu ms] %s GP%u: RELEASE (count %lu)\n",
                       (unsigned long)elapsed_ms, buttons[i].name, buttons[i].pin,
                       (unsigned long)buttons[i].release_count);
            }
        }

        sleep_ms(1);
    }
}
