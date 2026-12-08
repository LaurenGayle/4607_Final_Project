/*
 * Display contents: decides what text goes on each LCD line.
 *   line 1: "Mode N"
 *   line 2: song title (scrolls if longer than 16 characters), or
 *           "Volume: N/10" for a few seconds after Vol+ / Vol- is pressed, or
 *           the Pico's IP address when BT is connected but there is no song title
 *           (once Wi-Fi is up; "Waiting for BT" until a phone connects)
 */
#ifndef DEMO_DISPLAY_H
#define DEMO_DISPLAY_H

/* Shows the volume on line 2 for VOLUME_SHOW_MS. */
void display_show_volume(void);

/* Recomputes both lines and sends any changes to the LCD. */
void update_display(void);

#endif /* DEMO_DISPLAY_H */
