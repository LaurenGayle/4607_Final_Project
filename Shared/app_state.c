/*
 * State shared between components (buttons, Bluetooth, audio, display).
 */
#include "app_state.h"

int  mode   = 1;
int  volume = VOLUME_START;
bool source_playing = true;

bool bt_connected;
char song_title[TITLE_MAX + 1];
absolute_time_t title_changed_at;
