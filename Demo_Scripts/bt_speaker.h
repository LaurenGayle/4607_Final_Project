/*
 * Bluetooth: A2DP sink (receives audio) + AVRCP controller (reads song title).
 * Named bt_speaker.h because BTstack already has its own bluetooth.h.
 */
#ifndef DEMO_BT_SPEAKER_H
#define DEMO_BT_SPEAKER_H

/* Registers A2DP/AVRCP, makes the Pico discoverable and powers on Bluetooth.
 * Call after cyw43_arch_init(). */
void bluetooth_init(void);

#endif /* DEMO_BT_SPEAKER_H */
