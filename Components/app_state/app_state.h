/*
 * State shared between components (buttons, Bluetooth, audio, display, web server).
 * Defined in app_state.c.
 *
 * Who runs where (pico_cyw43_arch_lwip_threadsafe_background):
 *   main loop     core 0, thread context
 *   BTstack, lwIP core 0, low-priority IRQ that can interrupt the main loop at any point
 *   core 1        Wi-Fi bring-up today; may take over the visuals later
 *
 * Rules:
 *   - Single-word values (bool, int, uint32_t) are read and written atomically on the
 *     Cortex-M33, so they only need `volatile` (always re-read, never cached in a register).
 *   - Anything bigger (the song title and its 64-bit timestamp, the pixel canvas) or any
 *     read-modify-write shared between contexts is only touched through the functions
 *     below, which hold one lock (a critical_section_t: interrupts off on this core plus
 *     a spin lock against the other core). Every hold is a short copy, a few microseconds.
 */
#ifndef DEMO_APP_STATE_H
#define DEMO_APP_STATE_H

#include <stdbool.h>
#include <stdint.h>
#include "pico/stdlib.h"
#include "config.h"

/* ---- Single-word state ---- */

/* 1..NUM_MODES. Written ONLY by the main loop, when it applies a mode request
 * (app_state_take_mode_request). Everyone else asks with app_state_request_*. */
extern volatile int  mode;
extern volatile int  volume;            /* VOLUME_MIN..VOLUME_MAX, written by the main loop */
extern volatile bool source_playing;    /* true if the source is playing, false if paused */
extern volatile bool bt_connected;      /* A2DP connection to a phone/laptop */
extern volatile uint32_t wifi_ip;       /* Pico's IPv4 address (lwIP byte order), 0 until Wi-Fi is up */

/* ---- Mode requests (safe from any context) ----
 * The Mode button and the web server don't change `mode` themselves: they post a
 * request and the main loop applies it, so `mode` has exactly one writer. Requests
 * are not queued: a newer one replaces an older one that hasn't been applied yet. */

/* Asks for mode m (1..NUM_MODES). The main loop redraws it even if it is already showing. */
void app_state_request_mode(int m);

/* Asks for the mode after the current one (or after the one already requested).
 * Returns that mode. */
int app_state_request_next_mode(void);

/* The mode the matrix is showing or is about to show (a pending request wins).
 * For status replies, so they don't lag one main-loop pass behind. */
int app_state_target_mode(void);

/* Main loop only: returns the requested mode and clears the request, or 0 if none. */
int app_state_take_mode_request(void);

/* ---- Volume requests (safe from any context) ----
 * Same idea as the mode: the buttons and the web page ask, the main loop applies
 * the request, so `volume` has exactly one writer. A newer request replaces an
 * older one that hasn't been applied yet. */

/* Asks for volume v (clamped to VOLUME_MIN..VOLUME_MAX). Returns the clamped value. */
int app_state_request_volume(int v);

/* Asks for the volume delta steps away from the current one (or from the one
 * already requested), clamped. Returns the resulting volume. */
int app_state_request_volume_step(int delta);

/* The volume in effect or about to be (a pending request wins). For status replies. */
int app_state_target_volume(void);

/* Main loop only: returns the requested volume and clears the request, or -1 if none. */
int app_state_take_volume_request(void);

/* ---- Play / pause requests (safe from any context) ----
 * The BTstack call needs the async-context lock, which the main loop takes,
 * so requests are applied there. Two requests before the main loop gets to
 * them cancel out, like pressing play/pause twice. */

void app_state_request_play_pause(void);

/* Whether the source is (or is about to be) playing, counting a pending toggle.
 * For status replies; false while no device is connected. */
bool app_state_target_playing(void);

/* Main loop only: true (once) if a play/pause toggle was requested. */
bool app_state_take_play_pause_request(void);

/* ---- Song title (LCD-safe ASCII, empty if unknown) ---- */

/* Stores a new title (copied, truncated to TITLE_MAX) and records when it changed. */
void app_state_set_title(const char *ascii);

/* Copies the title into out[TITLE_MAX + 1] and, if changed_at isn't NULL, when it last changed. */
void app_state_get_title(char *out, absolute_time_t *changed_at);

/* ---- Pixel art canvas (mode 1) ----
 * The web page paints it, the LED matrix draws it.
 * canvas[row][col] = {r, g, b}; row 0 = TOP of the matrix, col 0 = left. */

typedef struct {
    uint8_t index;          /* row * LED_WIDTH + col */
    uint8_t r, g, b;
} pixel_update_t;

/* Goes up by one every time the canvas changes, so web pages can tell when
 * someone else has drawn and fetch the new picture. Read-only outside app_state.c. */
extern volatile uint32_t pixel_canvas_version;

/* Applies count updates as one change (nobody sees half of them).
 * Indexes must be < LED_WIDTH * LED_HEIGHT. Returns the new version. */
uint32_t pixel_canvas_set(const pixel_update_t *updates, int count);

/* Copies the whole canvas into out. Returns the version that was copied. */
uint32_t pixel_canvas_copy(uint8_t out[LED_HEIGHT][LED_WIDTH][3]);

/* Puts the default picture (a creeper face) back on the canvas. */
void pixel_canvas_reset(void);

#endif /* DEMO_APP_STATE_H */
