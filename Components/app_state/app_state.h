/*
 * State shared between components (buttons, Bluetooth, audio, display).
 * Defined in app_state.c.
 */
#ifndef DEMO_APP_STATE_H
#define DEMO_APP_STATE_H

#include <stdbool.h>
#include "pico/stdlib.h"
#include "config.h"


// TODO: move these to a struct and pass a pointer to it around, instead of globals
extern int  mode;                       /* 1..NUM_MODES */
extern int  volume;                     /* VOLUME_MIN..VOLUME_MAX */
extern bool source_playing;             /* true if the source is playing, false if paused */
extern bool bt_connected;               /* A2DP connection to a phone/laptop */
extern char song_title[TITLE_MAX + 1];  /* LCD-safe ASCII, empty if unknown */
extern absolute_time_t title_changed_at;
extern volatile uint32_t wifi_ip;      /* Pico's IPv4 address (lwIP byte order), 0 until Wi-Fi is up */

#endif /* DEMO_APP_STATE_H */
