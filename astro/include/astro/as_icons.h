/* as_icons.h - Astro's icons: Mage Icons (Apache 2.0, https://mageicons.com), shipped as SVG in
 * assets/icons/ and rendered with nanosvg. Stroke icons for interface, filled ("bulk") icons only
 * where "on" must read at a glance (heart, star) and for transport glyphs (play, pause, prev,
 * next). Each icon fits an s x s box centred on (cx, cy) and snaps to whole pixels.
 *
 * Need another Mage icon? Add it to tools/sync_mage_icons.sh, re-run it, then either call
 * as_icon_svg("assets/icons/stroke/<name>.svg", ...) or add an AS_MAGE line in src/as_icons.c. */
#pragma once
#include "as_gfx.h"

typedef void (*AsIcon)(float cx, float cy, float s, AsColor c);

/* media */
void as_icon_play(float cx, float cy, float s, AsColor c);       /* filled */
void as_icon_pause(float cx, float cy, float s, AsColor c);      /* filled */
void as_icon_prev(float cx, float cy, float s, AsColor c);
void as_icon_next(float cx, float cy, float s, AsColor c);
void as_icon_shuffle(float cx, float cy, float s, AsColor c);
void as_icon_repeat(float cx, float cy, float s, AsColor c);
void as_icon_volume(float cx, float cy, float s, AsColor c);
void as_icon_music(float cx, float cy, float s, AsColor c);
void as_icon_film(float cx, float cy, float s, AsColor c);
void as_icon_book(float cx, float cy, float s, AsColor c);
void as_icon_image(float cx, float cy, float s, AsColor c);
void as_icon_gamepad(float cx, float cy, float s, AsColor c);
void as_icon_queue(float cx, float cy, float s, AsColor c);
/* state */
void as_icon_heart(float cx, float cy, float s, AsColor c);
void as_icon_heart_fill(float cx, float cy, float s, AsColor c);
void as_icon_star(float cx, float cy, float s, AsColor c);
void as_icon_star_fill(float cx, float cy, float s, AsColor c);
void as_icon_check(float cx, float cy, float s, AsColor c);
void as_icon_close(float cx, float cy, float s, AsColor c);
void as_icon_plus(float cx, float cy, float s, AsColor c);
void as_icon_info(float cx, float cy, float s, AsColor c);
void as_icon_warning(float cx, float cy, float s, AsColor c);
void as_icon_clock(float cx, float cy, float s, AsColor c);
/* navigation + system */
void as_icon_home(float cx, float cy, float s, AsColor c);
void as_icon_grid(float cx, float cy, float s, AsColor c);
void as_icon_list(float cx, float cy, float s, AsColor c);
void as_icon_search(float cx, float cy, float s, AsColor c);
void as_icon_gear(float cx, float cy, float s, AsColor c);
void as_icon_folder(float cx, float cy, float s, AsColor c);
void as_icon_download(float cx, float cy, float s, AsColor c);
void as_icon_trash(float cx, float cy, float s, AsColor c);
void as_icon_refresh(float cx, float cy, float s, AsColor c);
void as_icon_more(float cx, float cy, float s, AsColor c);
void as_icon_moon(float cx, float cy, float s, AsColor c);
void as_icon_sun(float cx, float cy, float s, AsColor c);
void as_icon_wifi(float cx, float cy, float s, AsColor c);
void as_icon_user(float cx, float cy, float s, AsColor c);
void as_icon_display(float cx, float cy, float s, AsColor c);
void as_icon_chevron_right(float cx, float cy, float s, AsColor c);
void as_icon_chevron_left(float cx, float cy, float s, AsColor c);
void as_icon_chevron_down(float cx, float cy, float s, AsColor c);
void as_icon_chevron_up(float cx, float cy, float s, AsColor c);

/* Any SVG under the asset root, drawn as a tinted mask (rasterised once per size, then cached). */
void  as_icon_svg(const char *rel_path, float cx, float cy, float s, AsColor c);
/* Stroke weight in 24-grid units for all stroke icons. Default 1.5 (Mage's native weight). */
void  as_icon_weight(float units);
float as_icon_stroke(float s);   /* stroke width in pixels at icon size s */
void  as_icons_free(void);       /* drop cached icon textures (as_app_shutdown calls this) */
