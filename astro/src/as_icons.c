/* Astro icons: Mage Icons (Apache 2.0, https://mageicons.com) rendered from SVG.
 *
 * Each icon is parsed once (nanosvg), rasterised once per pixel size into a white alpha mask, and
 * cached as a texture. Drawing is a plain texture copy with a colour mod: the GXM-safe path.
 * Icons snap to whole pixels so they stay crisp. */
#include "astro/as_icons.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NANOSVG_IMPLEMENTATION
#include "nanosvg/nanosvg.h"
#define NANOSVGRAST_IMPLEMENTATION
#include "nanosvg/nanosvgrast.h"

#ifdef AS_PSP_SCALE
static float g_weight = 2.25f;  /* Mage's 1.5 stroke would be 0.75 px at the PSP's 12 px icons */
#else
static float g_weight = 1.5f;   /* Mage's native stroke, in 24-grid units */
#endif
void as_icon_weight(float units) { g_weight = AS_CLAMP(units, 0.75f, 3.f); }
float as_icon_stroke(float s) { return g_weight * s / 24.f; }

/* ---- parsed documents (one per file) ---- */
typedef struct Doc { uint32_t hash; NSVGimage *img; } Doc;
#define DOCS 96
static Doc g_docs[DOCS];

static uint32_t hash_str(const char *s) {
    uint32_t h = 2166136261u;
    while (*s) { h ^= (uint8_t)*s++; h *= 16777619u; }
    return h ? h : 1;
}

static NSVGimage *doc(const char *rel, uint32_t h) {
    for (int i = 0; i < DOCS; i++) {
        if (g_docs[i].hash == h) return g_docs[i].img;
        if (!g_docs[i].hash) {
            g_docs[i].hash = h;
            g_docs[i].img = nsvgParseFromFile(as_asset(rel), "px", 96.f);
            if (!g_docs[i].img) fprintf(stderr, "[astro] icon not found: %s\n", rel);
            return g_docs[i].img;
        }
    }
    return NULL;
}

/* ---- rasterised masks (one per file x size x weight) ---- */
/* ox, oy: offset of the ink centre from the box centre, so icons centre on what you see */
typedef struct Mask { uint32_t key; AsImage *img; uint32_t used; float ox, oy; } Mask;
#define MASKS 192
static Mask g_masks[MASKS];
static uint32_t g_tick;
static NSVGrasterizer *g_rast;

static Mask *mask(const char *rel, int px) {
    uint32_t h = hash_str(rel);
    uint32_t key = h ^ ((uint32_t)px * 2654435761u) ^ ((uint32_t)(g_weight * 100) << 20);
    g_tick++;
    int victim = 0;
    for (int i = 0; i < MASKS; i++) {
        if (g_masks[i].img && g_masks[i].key == key) { g_masks[i].used = g_tick; return &g_masks[i]; }
        if (!g_masks[i].img) { victim = i; break; }
        if (g_masks[i].used < g_masks[victim].used) victim = i;
    }
    NSVGimage *svg = doc(rel, h);
    if (!svg || px <= 0) return NULL;
    if (!g_rast) g_rast = nsvgCreateRasterizer();
    float scale = px / AS_MAX(svg->width, 1.f);
    /* apply the Astro stroke weight (icons are drawn on a 24 grid) */
    for (NSVGshape *sh = svg->shapes; sh; sh = sh->next)
        if (sh->stroke.type != NSVG_PAINT_NONE) sh->strokeWidth = g_weight * svg->width / 24.f;
    uint8_t *rgba = calloc((size_t)px * px, 4);
    nsvgRasterize(g_rast, svg, 0, 0, scale, rgba, px, px, px * 4);
    int x0 = px, y0 = px, x1 = -1, y1 = -1;
    for (int y = 0; y < px; y++)
        for (int x = 0; x < px; x++) {
            uint8_t *p = rgba + (y * px + x) * 4;
            p[0] = p[1] = p[2] = 255;   /* white mask, tinted at draw time */
            if (p[3] > 24) { x0 = AS_MIN(x0, x); y0 = AS_MIN(y0, y); x1 = AS_MAX(x1, x); y1 = AS_MAX(y1, y); }
        }
    AsImage *img = as_image_rgba(rgba, px, px);
    free(rgba);
    if (g_masks[victim].img) as_image_free(g_masks[victim].img);
    float ox = x1 >= 0 ? (x0 + x1 + 1) * 0.5f - px * 0.5f : 0, oy = y1 >= 0 ? (y0 + y1 + 1) * 0.5f - px * 0.5f : 0;
    g_masks[victim] = (Mask){ key, img, g_tick, ox, oy };
    return &g_masks[victim];
}

/* Icons render at even pixel sizes and centre on their ink (not their 24-unit box, which Mage
 * pads unevenly on some glyphs, e.g. chevrons), then snap to whole pixels. */
void as_icon_svg(const char *rel, float cx, float cy, float s, AsColor c) {
    float ds = as_dev_scale(), lp = 1.f / ds;   /* rasterise and snap in device pixels */
    int px = 2 * (int)roundf(s * ds * 0.5f);
    Mask *m = mask(rel, px);
    if (!m || !m->img) return;
    float x = roundf(cx * ds - px * 0.5f - m->ox) * lp, y = roundf(cy * ds - px * 0.5f - m->oy) * lp;
    as_image_tint(m->img, as_rect(x, y, px * lp, px * lp), c);
}

void as_icons_free(void) {
    for (int i = 0; i < MASKS; i++) if (g_masks[i].img) as_image_free(g_masks[i].img);
    memset(g_masks, 0, sizeof(g_masks));
    for (int i = 0; i < DOCS; i++) if (g_docs[i].img) nsvgDelete(g_docs[i].img);
    memset(g_docs, 0, sizeof(g_docs));
    if (g_rast) { nsvgDeleteRasterizer(g_rast); g_rast = NULL; }
}

#define AS_MAGE(fn, path) void fn(float cx, float cy, float s, AsColor c) { as_icon_svg("assets/icons/" path ".svg", cx, cy, s, c); }

AS_MAGE(as_icon_play, "fill/play")
AS_MAGE(as_icon_pause, "fill/pause")
AS_MAGE(as_icon_prev, "fill/prev")
AS_MAGE(as_icon_next, "fill/next")
AS_MAGE(as_icon_shuffle, "astro/shuffle")   /* Astro-authored in Mage style: Mage has no shuffle */
AS_MAGE(as_icon_repeat, "stroke/repeat")
AS_MAGE(as_icon_volume, "stroke/volume")
AS_MAGE(as_icon_music, "stroke/music")
AS_MAGE(as_icon_film, "stroke/film")
AS_MAGE(as_icon_book, "stroke/book")
AS_MAGE(as_icon_image, "stroke/image")
AS_MAGE(as_icon_gamepad, "stroke/gamepad")
AS_MAGE(as_icon_queue, "stroke/queue")
AS_MAGE(as_icon_heart, "stroke/heart")
AS_MAGE(as_icon_heart_fill, "fill/heart")
AS_MAGE(as_icon_star, "stroke/star")
AS_MAGE(as_icon_star_fill, "fill/star")
AS_MAGE(as_icon_check, "stroke/check")
AS_MAGE(as_icon_close, "stroke/close")
AS_MAGE(as_icon_plus, "stroke/plus")
AS_MAGE(as_icon_info, "stroke/info")
AS_MAGE(as_icon_warning, "stroke/warning")
AS_MAGE(as_icon_clock, "stroke/clock")
AS_MAGE(as_icon_home, "stroke/home")
AS_MAGE(as_icon_grid, "stroke/grid")
AS_MAGE(as_icon_list, "stroke/list")
AS_MAGE(as_icon_search, "stroke/search")
AS_MAGE(as_icon_gear, "stroke/gear")
AS_MAGE(as_icon_folder, "stroke/folder")
AS_MAGE(as_icon_download, "stroke/download")
AS_MAGE(as_icon_trash, "stroke/trash")
AS_MAGE(as_icon_refresh, "stroke/refresh")
AS_MAGE(as_icon_more, "stroke/more")
AS_MAGE(as_icon_moon, "stroke/moon")
AS_MAGE(as_icon_sun, "stroke/sun")
AS_MAGE(as_icon_wifi, "stroke/wifi")
AS_MAGE(as_icon_user, "stroke/user")
AS_MAGE(as_icon_display, "stroke/display")
AS_MAGE(as_icon_chevron_right, "stroke/chevron-right")
AS_MAGE(as_icon_chevron_left, "stroke/chevron-left")
AS_MAGE(as_icon_chevron_down, "stroke/chevron-down")
AS_MAGE(as_icon_chevron_up, "stroke/chevron-up")
