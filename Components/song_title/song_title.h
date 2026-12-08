/*
 * Song title (from AVRCP metadata), converted to LCD-safe ASCII.
 * The title itself lives in app_state (song_title).
 */
#ifndef DEMO_SONG_TITLE_H
#define DEMO_SONG_TITLE_H

#include <stdint.h>

/* Stores a UTF-8 title as ASCII: curly quotes -> straight, other non-ASCII -> '?' */
void set_song_title(const uint8_t *utf8, int len);

/* Clears the title (e.g. on disconnect). */
void clear_song_title(void);

#endif /* DEMO_SONG_TITLE_H */
