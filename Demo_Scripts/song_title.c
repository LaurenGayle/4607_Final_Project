/*
 * Song title (from AVRCP metadata), converted to LCD-safe ASCII.
 */
#include <stdio.h>
#include "pico/stdlib.h"
#include "config.h"
#include "app_state.h"
#include "song_title.h"

/*
 * Titles arrive as UTF-8. The LCD only has ASCII, so curly quotes are
 * replaced with straight ones and any other non-ASCII character with '?'.
 */
void set_song_title(const uint8_t *utf8, int len) {
    int n = 0;
    for (int i = 0; i < len && n < TITLE_MAX; i++) {
        uint8_t c = utf8[i];
        if (c >= 0x20 && c < 0x7F) {
            song_title[n++] = (char)c;
        } else if (c == 0xE2 && i + 2 < len && utf8[i + 1] == 0x80 &&
                   utf8[i + 2] >= 0x98 && utf8[i + 2] <= 0x9D) {
            song_title[n++] = utf8[i + 2] <= 0x9B ? '\'' : '"';   /* ' ' or " " */
            i += 2;
        } else if (c >= 0xC0) {
            song_title[n++] = '?';      /* start of another multi-byte character */
        }
        /* 0x80-0xBF (continuation bytes) and control characters are skipped */
    }
    song_title[n] = '\0';
    title_changed_at = get_absolute_time();
    printf("[AVRCP] Now playing: %s\n", song_title);
}

void clear_song_title(void) {
    song_title[0] = '\0';
    title_changed_at = get_absolute_time();
}
