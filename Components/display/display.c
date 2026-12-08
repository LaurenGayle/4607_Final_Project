/*
 * Display contents: decides what text goes on each LCD line.
 */
#include <stdio.h>
#include <string.h>
#include "pico/stdlib.h"
#include "config.h"
#include "app_state.h"
#include "lcd.h"
#include "display.h"

static bool volume_visible;
static absolute_time_t volume_hide_at;

void display_show_volume(void) {
    volume_visible = true;
    volume_hide_at = make_timeout_time_ms(VOLUME_SHOW_MS);
}

/* Fills out[17] with the 16-character window of the song title to show now */
static void title_window(char *out) {
    int len = (int)strlen(song_title);
    if (len <= 16) {
        snprintf(out, 17, "%s", song_title);
        return;
    }

    /* Long title: scroll it, pausing briefly at the start of each pass */
    const int gap = (int)strlen(SCROLL_GAP);
    const int cycle = len + gap;
    int step = (int)(absolute_time_diff_us(title_changed_at, get_absolute_time()) /
                     (SCROLL_STEP_MS * 1000));
    int pos = step % (cycle + SCROLL_HOLD);
    pos = pos < SCROLL_HOLD ? 0 : pos - SCROLL_HOLD;

    for (int i = 0; i < 16; i++) {
        int k = (pos + i) % cycle;
        out[i] = k < len ? song_title[k] : SCROLL_GAP[k - len];
    }
    out[16] = '\0';
}

void update_display(void) {
    char line[17];

    snprintf(line, sizeof line, "Mode %d", mode);
    lcd_print_line(0, line);

    if (volume_visible && time_reached(volume_hide_at)) {
        volume_visible = false;
    }

    if (volume_visible) {
        snprintf(line, sizeof line, "Volume: %d/%d", volume, VOLUME_MAX);
    } else if (bt_connected && song_title[0] == '\0' && wifi_ip != 0) {
        /* Connected but no song title: show the address of the web page instead */
        uint32_t ip = wifi_ip;
        snprintf(line, sizeof line, "%u.%u.%u.%u",
                 (unsigned)(ip & 0xFF), (unsigned)((ip >> 8) & 0xFF),
                 (unsigned)((ip >> 16) & 0xFF), (unsigned)((ip >> 24) & 0xFF));
    } else if (!bt_connected) {
        snprintf(line, sizeof line, "Waiting for BT");
    } else if (song_title[0] == '\0') {
        snprintf(line, sizeof line, "BT connected");
    } else {
        title_window(line);
    }
    lcd_print_line(1, line);
}
