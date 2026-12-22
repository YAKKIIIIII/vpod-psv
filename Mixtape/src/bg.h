/* Playing in the background without a plugin (Vita; no-ops elsewhere): bg.c. */
#pragma once
#include <stdbool.h>

void bg_init(void);
/* Every frame: what's happening (for standby), and the system's events (every 50 ms). */
void bg_poll(bool playing, bool input);
bool bg_foreground(void);     /* false while another app or LiveArea is in front */
bool bg_quit(void);           /* closed from LiveArea: exit now */
bool bg_take_resumed(void);   /* true once after coming back to the front (the display may be on again) */
void bg_acquire_port(void);   /* claim the background music port (once, before the first BGM output) */
