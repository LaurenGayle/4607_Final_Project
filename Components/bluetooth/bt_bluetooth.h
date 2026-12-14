/*
 * Bluetooth: A2DP sink (receives audio) + AVRCP controller (reads song title).
 * Named bt_bluetooth.h because BTstack already has its own bluetooth.h.
 */
#ifndef DEMO_BT_BLUETOOTH_H
#define DEMO_BT_BLUETOOTH_H

/* Registers A2DP/AVRCP, makes the Pico discoverable and powers on Bluetooth.
 * Call after cyw43_arch_init(). */
void bluetooth_init(void);

/* Asks the connected phone / laptop to pause if it is playing, or to play if
 * it is paused (AVRCP). Does nothing if no AVRCP connection is open. */
void bluetooth_toggle_play_pause(void);

/* Asks the source to skip to the next / previous track (AVRCP).
 * Does nothing if no AVRCP connection is open. */
void bluetooth_next_track(void);
void bluetooth_previous_track(void);

#endif /* DEMO_BT_BLUETOOTH_H */
