/* as_app.h - the shell: window, renderer, input polling, frame pacing. Optional: apps with their
 * own platform layer can call as_gfx_init / as_input_update / as_motion_begin_frame directly.
 *
 *     int main(int argc, char **argv) {
 *         AsAppConfig cfg = { .title = "Tunes", .mode = AS_MODE_DUSK, .accent = AS_ACCENT_IRIS };
 *         if (!as_app_init(&cfg)) return 1;
 *         while (as_frame_begin()) {
 *             as_backdrop();
 *             ...your screen...
 *             as_frame_end();
 *         }
 *         as_app_shutdown();
 *     }
 *
 * Desktop keys: arrows = D-pad, X = ✕, Z = ○, A = □, S = △, Q / W = L / R, Enter = Start,
 * Backspace = Select, mouse = front touch, right mouse = rear touch. */
#pragma once
#include "as_theme.h"
#include "as_input.h"

typedef struct AsAppConfig {
    const char *title;
    const char *asset_root;   /* where assets/fonts lives; default "app0:" on Vita, "." desktop */
    AsMode mode;
    AsAccent accent;
    const char *theme;        /* optional palette markdown, relative to asset_root (e.g.
                               * "assets/theme.md"); NULL = Astro's default. On desktop the
                               * ASTRO_THEME environment variable overrides it. */
    int window_scale;         /* desktop only; 0 = 1 */
} AsAppConfig;

bool as_app_init(const AsAppConfig *cfg);
void as_app_shutdown(void);
bool as_frame_begin(void);    /* false when the app should quit */
void as_frame_end(void);
/* Frame pacing, for apps that idle: show each frame for `vblanks` refreshes (1 = 60 fps, 2 = 30,
 * 6 = 10). as_frame_end waits the extra refreshes; input is read once per frame, so a slow pace
 * is for screens nobody is touching. Default 1. */
void as_frame_pace(int vblanks);
/* Seconds since the last button, stick or touch (0 while one is held). */
float as_input_idle(void);

/* System info, platform independent. */
int  as_battery_percent(bool *charging);  /* -1 when unknown */
void as_local_time(int *hour, int *minute);
bool as_clock_24h(void);
void as_set_clock_24h(int on);   /* app setting: 1 = 24-hour, 0 = 12-hour, -1 = follow the system */
uint64_t as_ticks_us(void);
