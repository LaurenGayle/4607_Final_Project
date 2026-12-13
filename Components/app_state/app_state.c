/*
 * State shared between components (buttons, Bluetooth, audio, display, web server).
 * See app_state.h for who runs where and the locking rules.
 */
#include <string.h>
#include "pico/critical_section.h"
#include "app_state.h"

volatile int  mode   = 1;
volatile int  volume = VOLUME_START;
volatile bool source_playing = true;
volatile bool bt_connected;
volatile uint32_t wifi_ip;   /* written by core 1 once, read by the display on core 0 */

volatile uint32_t pixel_canvas_version;

/* Everything below is only touched while holding `lock` */
static critical_section_t lock;
static int  mode_request;                     /* 0 = none, else 1..NUM_MODES */
static int  volume_request = -1;              /* -1 = none, else VOLUME_MIN..VOLUME_MAX */
static bool play_pause_request;               /* a toggle is waiting */
static char song_title[TITLE_MAX + 1];
static absolute_time_t title_changed_at;
static uint8_t pixel_canvas[LED_HEIGHT][LED_WIDTH][3];

/* Runs before main(), so the lock is ready before any interrupt or core can use it
 * and no project has to remember an init call. The SDK's own runtime setup
 * (including the spin locks) runs earlier, from __preinit_array. */
__attribute__((constructor))
static void app_state_init(void) {
    critical_section_init(&lock);
}

/* ---- Mode requests ---- */

void app_state_request_mode(int m) {
    if (m < 1 || m > NUM_MODES) return;
    critical_section_enter_blocking(&lock);
    mode_request = m;
    critical_section_exit(&lock);
}

int app_state_request_next_mode(void) {
    critical_section_enter_blocking(&lock);
    int base = mode_request ? mode_request : mode;
    int next = (base % NUM_MODES) + 1;                  /* 1 -> 2 -> 3 -> 1 */
    mode_request = next;
    critical_section_exit(&lock);
    return next;
}

int app_state_target_mode(void) {
    critical_section_enter_blocking(&lock);
    int m = mode_request ? mode_request : mode;
    critical_section_exit(&lock);
    return m;
}

int app_state_take_mode_request(void) {
    critical_section_enter_blocking(&lock);
    int m = mode_request;
    mode_request = 0;
    critical_section_exit(&lock);
    return m;
}

/* ---- Volume requests ---- */

static int clamp_volume(int v) {
    if (v < VOLUME_MIN) return VOLUME_MIN;
    if (v > VOLUME_MAX) return VOLUME_MAX;
    return v;
}

int app_state_request_volume(int v) {
    v = clamp_volume(v);
    critical_section_enter_blocking(&lock);
    volume_request = v;
    critical_section_exit(&lock);
    return v;
}

int app_state_request_volume_step(int delta) {
    critical_section_enter_blocking(&lock);
    int base = volume_request >= 0 ? volume_request : volume;
    int v = clamp_volume(base + delta);
    volume_request = v;
    critical_section_exit(&lock);
    return v;
}

int app_state_target_volume(void) {
    critical_section_enter_blocking(&lock);
    int v = volume_request >= 0 ? volume_request : volume;
    critical_section_exit(&lock);
    return v;
}

int app_state_take_volume_request(void) {
    critical_section_enter_blocking(&lock);
    int v = volume_request;
    volume_request = -1;
    critical_section_exit(&lock);
    return v;
}

/* ---- Play / pause requests ---- */

void app_state_request_play_pause(void) {
    critical_section_enter_blocking(&lock);
    play_pause_request = !play_pause_request;     /* a second toggle cancels the first */
    critical_section_exit(&lock);
}

bool app_state_target_playing(void) {
    critical_section_enter_blocking(&lock);
    bool playing = bt_connected && (source_playing != play_pause_request);
    critical_section_exit(&lock);
    return playing;
}

bool app_state_take_play_pause_request(void) {
    critical_section_enter_blocking(&lock);
    bool requested = play_pause_request;
    play_pause_request = false;
    critical_section_exit(&lock);
    return requested;
}

/* ---- Song title ---- */

void app_state_set_title(const char *ascii) {
    critical_section_enter_blocking(&lock);
    strncpy(song_title, ascii, TITLE_MAX);
    song_title[TITLE_MAX] = '\0';
    title_changed_at = get_absolute_time();
    critical_section_exit(&lock);
}

void app_state_get_title(char *out, absolute_time_t *changed_at) {
    critical_section_enter_blocking(&lock);
    memcpy(out, song_title, sizeof song_title);
    if (changed_at) *changed_at = title_changed_at;
    critical_section_exit(&lock);
}

/* ---- Pixel art canvas ---- */

uint32_t pixel_canvas_set(const pixel_update_t *updates, int count) {
    critical_section_enter_blocking(&lock);
    for (int i = 0; i < count; i++) {
        int idx = updates[i].index;
        if (idx >= LED_WIDTH * LED_HEIGHT) continue;
        uint8_t *px = pixel_canvas[idx / LED_WIDTH][idx % LED_WIDTH];
        px[0] = updates[i].r;
        px[1] = updates[i].g;
        px[2] = updates[i].b;
    }
    if (count > 0) pixel_canvas_version++;
    uint32_t version = pixel_canvas_version;
    critical_section_exit(&lock);
    return version;
}

uint32_t pixel_canvas_copy(uint8_t out[LED_HEIGHT][LED_WIDTH][3]) {
    critical_section_enter_blocking(&lock);
    memcpy(out, pixel_canvas, sizeof pixel_canvas);
    uint32_t version = pixel_canvas_version;
    critical_section_exit(&lock);
    return version;
}

/* Creeper face, an 8x8 sprite stretched to fill the matrix (2x on a 16x16).
 * Rows are listed top to bottom as you look at the matrix.
 *   'G' = light green, 'g' = dark green (skin texture), 'B' = black (eyes/mouth) */
static const char creeper_face[8][9] = {
    "GgGGgGGg",
    "gGGgGGgG",
    "GBBGgBBG",
    "gBBgGBBg",
    "GgGBBGgG",
    "gGBBBBGg",
    "GgBBBBgG",
    "gGBGgBGg",
};

void pixel_canvas_reset(void) {
    critical_section_enter_blocking(&lock);
    for (int row = 0; row < LED_HEIGHT; row++) {
        for (int col = 0; col < LED_WIDTH; col++) {
            uint8_t *px = pixel_canvas[row][col];
            switch (creeper_face[row * 8 / LED_HEIGHT][col * 8 / LED_WIDTH]) {
                case 'G': px[0] = 60; px[1] = 220; px[2] = 60; break;  /* light green */
                case 'g': px[0] = 0;  px[1] = 110; px[2] = 0;  break;  /* dark green  */
                default:  px[0] = 0;  px[1] = 0;   px[2] = 0;  break;  /* black       */
            }
        }
    }
    pixel_canvas_version++;
    critical_section_exit(&lock);
}
