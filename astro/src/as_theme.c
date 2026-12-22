#include "astro/as_theme.h"
#include <math.h>

/* Colours come from the palette (src/as_palette.c, themes/astro.md); this file only combines them.
 * Check contrast with `astro_theme check` after changing a palette. */

static const char *MODE_NAMES[AS_MODE_COUNT] = { "Dusk", "Daylight", "Ink", "OLED" };

static AsPalette g_pal;
static bool g_pal_set;
static AsTheme g_t;
static AsAccent g_accent;

static const AsPalette *pal(void) { return g_pal_set ? &g_pal : as_palette_default(); }

/* Builds the live theme from the palette. Only colour comes from the palette; how colours are
 * combined (washes, which accent shade a mode uses) is Astro's and stays fixed. */
void as_theme_set(AsMode mode, AsAccent accent) {
    const AsPalette *p = pal();
    mode = AS_CLAMP(mode, 0, AS_MODE_COUNT - 1);
    accent = AS_CLAMP(accent, 0, p->accents - 1);
    const AsModeColors *m = &p->mode[mode];
    AsTheme t = {
        .mode = mode, .light = mode == AS_MODE_DAYLIGHT,
        .bg_top = m->bg_top, .bg_bottom = m->bg_bottom,
        .surface1 = m->surface1, .surface2 = m->surface2, .surface3 = m->surface3, .well = m->well,
        .rim = m->rim, .hairline = m->hairline,
        .text = m->text, .text2 = m->text2, .text3 = m->text3, .focus = m->focus,
        .success = m->success, .warning = m->warning, .danger = m->danger, .on_danger = m->on_danger,
        .shadow = m->shadow, .scrim = m->scrim, .glyph_bg = m->glyph_bg, .glyph_fg = m->glyph_fg,
        .lamp = m->lamp,
    };
    const AsAccentColors *a = &p->accent[accent];
    t.accent = t.light ? a->light : a->dark;
    t.on_accent = t.light ? a->on_light : a->on_dark;
    t.accent_text = t.accent;
    t.accent_wash = as_alpha(t.accent, t.light ? 0.12f : 0.16f);
    g_t = t;
    g_accent = accent;
}

const AsTheme *as_theme(void) { return &g_t; }
AsMode as_theme_mode(void) { return g_t.mode; }
AsAccent as_theme_accent(void) { return g_accent; }
const char *as_mode_name(AsMode m) { return m < AS_MODE_COUNT ? MODE_NAMES[m] : "?"; }
const char *as_accent_name(AsAccent a) { return a >= 0 && a < pal()->accents ? pal()->accent[a].name : "?"; }
int as_accent_count(void) { return pal()->accents; }

const AsPalette *as_palette(void) { return pal(); }
void as_palette_use(const AsPalette *p) {
    if (p) { g_pal = *p; g_pal_set = true; } else g_pal_set = false;
    as_theme_set(g_t.mode, g_accent);
}

/* ------------------------------------------------------------------ ambient */
static AsColor g_amb_target;
void as_ambient(AsColor c) { g_amb_target = c; }
AsColor as_ambient_now(void) {
    static const char *key = "fe.ambient";
    AsColor tgt = g_amb_target;
    static AsColor last;
    if (tgt.a == 0) { tgt = last; tgt.a = 0; }   /* fade out in the last hue, not via black */
    else last = tgt;
    return as_spring_color(as_id(key), tgt, AS_SPRING_DRIFT);
}

/* ------------------------------------------------------------------ type */
static const AsTypeSpec TYPES[AS_T_COUNT] = {
    [AS_T_DISPLAY] = { 40, AS_W_SEMIBOLD, 48 },
    [AS_T_TITLE]   = { 28, AS_W_SEMIBOLD, 36 },
    [AS_T_HEADING] = { 20, AS_W_SEMIBOLD, 28 },
    [AS_T_LABEL]   = { 18, AS_W_SEMIBOLD, 24 },
    [AS_T_BODY]    = { 18, AS_W_MEDIUM,   24 },
    [AS_T_CALLOUT] = { 18, AS_W_MEDIUM,   24 },   /* was 16: stays above Meta */
    [AS_T_META]    = { 17, AS_W_MEDIUM,   24 },   /* was 14/20: read at arm's length on hardware */
    [AS_T_TINY]    = { 14, AS_W_BOLD,     20 },   /* was 12/16 */
};
const AsTypeSpec *as_type(AsType t) { return &TYPES[AS_CLAMP(t, 0, AS_T_COUNT - 1)]; }

/* Offset from the top of a style's line box to the top of the font's own line box. */
static float box_off(const AsTypeSpec *p) { return roundf((p->lh - as_line_h(p->px, p->weight)) * 0.5f); }

float as_txt(AsType t, const char *s, float x, float y, AsColor c, AsAlign al) {
    const AsTypeSpec *p = as_type(t);
    return as_text(s, x, y + box_off(p), p->px, p->weight, c, al);
}
float as_txt_fit(AsType t, const char *s, float x, float y, float max_w, AsColor c, AsAlign al) {
    const AsTypeSpec *p = as_type(t);
    return as_text_fit(s, x, y + box_off(p), max_w, p->px, p->weight, c, al);
}
float as_txt_mid(AsType t, const char *s, AsRect r, AsColor c, AsAlign al) {
    const AsTypeSpec *p = as_type(t);
    float y = as_text_center_y(as_cy(r), p->px, p->weight);
    float x = al == AS_AL_CENTER ? as_cx(r) : al == AS_AL_RIGHT ? as_right(r) : r.x;
    return as_text_fit(s, x, y, r.w, p->px, p->weight, c, al);
}
float as_txt_w(AsType t, const char *s) { const AsTypeSpec *p = as_type(t); return as_text_w(s, p->px, p->weight); }
float as_txt_h(AsType t) { return (float)as_type(t)->lh; }
float as_txt_wrap(AsType t, const char *s, float x, float y, float max_w, AsColor c, AsAlign al, int max_lines) {
    const AsTypeSpec *p = as_type(t);
    float fl = as_line_h(p->px, p->weight);
    /* leading = lh / font height, so each wrapped line advances exactly one line box */
    return roundf(as_text_wrap(s, x, y + box_off(p), max_w, p->px, p->weight, c, p->lh / fl, al, max_lines));
}

/* ------------------------------------------------------------------ frame */
AsRect as_frame_top(void) { return as_rect(AS_MARGIN, 16, AS_SCREEN_W - 2 * AS_MARGIN, AS_H_TABS); }
AsRect as_frame_body(void) { return as_rect(AS_MARGIN, 88, AS_SCREEN_W - 2 * AS_MARGIN, 400); }
AsRect as_frame_hints(void) { return as_rect(AS_MARGIN, 496, AS_SCREEN_W - 2 * AS_MARGIN, AS_H_HINTS); }
float as_ceil8(float v) { return ceilf(v / 8.f) * 8.f; }

/* ------------------------------------------------------------------ elevation */
void as_elevation_f(AsRect r, float radius, float e) {
    if (e <= 0.01f) return;
    e = AS_MIN(e, 3.f);
    const AsTheme *t = as_theme();
    float k = t->light ? 0.42f : 1.f;
#ifndef AS_PSP_SCALE
    /* contact shadow: tight, right under the edge (the PSP skips it: at half resolution it is a
     * pixel or two, and each shadow is a few hundred vertices the CPU has to convert) */
    as_shadow(as_offset(r, 0, 1 + e * 0.5f), radius, 2 + e, -1, as_alpha(t->shadow, AS_MIN(e, 1.f) * 0.30f * k));
#endif
    /* key shadow: the lamp is above, so it falls downward and spreads with height */
    float off = 2 + e * 4.f, blur = 6 + e * 8.f;
    as_shadow(as_offset(as_inset_xy(r, 2 + e, 0), 0, off), radius, blur, -2, as_alpha(t->shadow, (0.22f + e * 0.07f) * k));
}
void as_elevation(AsRect r, float radius, AsElev e) { as_elevation_f(r, radius, (float)e); }
