#include "astro/as_core.h"
#include "astro/as_theme.h"
#include <math.h>
#include <string.h>

/* ------------------------------------------------------------------ colour */
AsColor as_alpha(AsColor c, float a) { c.a = (uint8_t)AS_CLAMP(c.a * a + 0.5f, 0.f, 255.f); return c; }

AsColor as_mix(AsColor a, AsColor b, float t) {
    t = AS_CLAMP(t, 0.f, 1.f);
    AsColor c = { (uint8_t)(a.r + (b.r - a.r) * t + .5f), (uint8_t)(a.g + (b.g - a.g) * t + .5f),
                  (uint8_t)(a.b + (b.b - a.b) * t + .5f), (uint8_t)(a.a + (b.a - a.a) * t + .5f) };
    return c;
}

AsColor as_over(AsColor top, AsColor under) {
    float t = top.a / 255.f;
    AsColor o = as_mix(under, top, t);
    o.a = 255;
    return o;
}

static float lin(uint8_t v) { float c = v / 255.f; return c <= 0.03928f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f); }
float as_luma(AsColor c) { return 0.2126f * lin(c.r) + 0.7152f * lin(c.g) + 0.0722f * lin(c.b); }
float as_contrast(AsColor a, AsColor b) {
    float la = as_luma(a), lb = as_luma(b);
    return (AS_MAX(la, lb) + 0.05f) / (AS_MIN(la, lb) + 0.05f);
}

/* ------------------------------------------------------------------ rects */
AsRect as_screen(void) { return as_rect(0, 0, AS_SCREEN_W, AS_SCREEN_H); }
AsRect as_screen_safe(void) { return as_inset(as_screen(), AS_MARGIN); }

AsRect as_cut_top(AsRect *r, float h) {
    h = AS_MIN(h, r->h);
    AsRect o = { r->x, r->y, r->w, h };
    r->y += h; r->h -= h;
    return o;
}
AsRect as_cut_bottom(AsRect *r, float h) {
    h = AS_MIN(h, r->h);
    r->h -= h;
    return as_rect(r->x, r->y + r->h, r->w, h);
}
AsRect as_cut_left(AsRect *r, float w) {
    w = AS_MIN(w, r->w);
    AsRect o = { r->x, r->y, w, r->h };
    r->x += w; r->w -= w;
    return o;
}
AsRect as_cut_right(AsRect *r, float w) {
    w = AS_MIN(w, r->w);
    r->w -= w;
    return as_rect(r->x + r->w, r->y, w, r->h);
}
AsRect as_inset(AsRect r, float d) { return as_inset_xy(r, d, d); }
AsRect as_inset_xy(AsRect r, float dx, float dy) {
    return as_rect(r.x + dx, r.y + dy, AS_MAX(0.f, r.w - 2 * dx), AS_MAX(0.f, r.h - 2 * dy));
}
AsRect as_offset(AsRect r, float dx, float dy) { return as_rect(r.x + dx, r.y + dy, r.w, r.h); }
AsRect as_grow(AsRect r, float d) { return as_rect(r.x - d, r.y - d, r.w + 2 * d, r.h + 2 * d); }
AsRect as_scale_c(AsRect r, float s) {
    float w = r.w * s, h = r.h * s;
    return as_rect(r.x + (r.w - w) * 0.5f, r.y + (r.h - h) * 0.5f, w, h);
}
AsRect as_center(AsRect o, float w, float h) { return as_rect(o.x + (o.w - w) * 0.5f, o.y + (o.h - h) * 0.5f, w, h); }
AsRect as_hcell(AsRect r, int n, int i, float gap) {
    float w = (r.w - gap * (n - 1)) / n;
    return as_rect(r.x + i * (w + gap), r.y, w, r.h);
}
AsRect as_vcell(AsRect r, int n, int i, float gap) {
    float h = (r.h - gap * (n - 1)) / n;
    return as_rect(r.x, r.y + i * (h + gap), r.w, h);
}
bool as_contains(AsRect r, float x, float y) { return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h; }

/* ------------------------------------------------------------------ ids */
AsId as_id(const char *s) {
    uint32_t h = 2166136261u;
    while (s && *s) { h ^= (uint8_t)*s++; h *= 16777619u; }
    return h ? h : 1;
}
AsId as_idx(AsId p, int i) {
    uint32_t h = p ^ (0x9E3779B9u + (uint32_t)i * 0x85EBCA6Bu);
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12;
    return h ? h : 1;
}

/* ------------------------------------------------------------------ motion */
const AsSpringCfg AS_SPRING_SNAP  = { 900.f, 60.f };
const AsSpringCfg AS_SPRING_SOFT  = { 420.f, 30.f };
const AsSpringCfg AS_SPRING_GLIDE = { 170.f, 26.f };
const AsSpringCfg AS_SPRING_DRIFT = { 22.f, 9.4f };

typedef struct Spring { AsId id; float x, v; uint32_t touched; } Spring;
#define SPRINGS 1024            /* power of two */
static Spring g_sp[SPRINGS];
static uint32_t g_frame = 1;
static float g_dt = 1.f / 60.f, g_time;
static bool g_motion = true;
static int g_moving, g_moved;   /* springs not at rest this frame / last frame */
static AsId g_moving_id, g_moved_id;   /* one of them, for logs */

void as_motion_begin_frame(float dt) {
    g_moved = g_moving; g_moved_id = g_moving_id;
    g_moving = 0; g_moving_id = 0;
    g_dt = AS_CLAMP(dt, 0.f, 0.1f);
    g_time += g_dt;
    g_frame++;
}
float as_dt(void) { return g_dt; }
float as_time(void) { return g_time; }
void as_motion_enable(bool on) { g_motion = on; }
bool as_motion_enabled(void) { return g_motion; }
bool as_motion_active(void) { return g_moved > 0; }
AsId as_motion_culprit(void) { return g_moved_id; }

static Spring *slot(AsId id, bool *fresh) {
    uint32_t i = id & (SPRINGS - 1);
    Spring *stale = NULL;
    for (int n = 0; n < 16; n++, i = (i + 1) & (SPRINGS - 1)) {
        Spring *s = &g_sp[i];
        if (s->id == id) { *fresh = false; return s; }
        if (!s->id) { *fresh = true; s->id = id; return s; }
        if (!stale && g_frame - s->touched > 60) stale = s;
    }
    /* Probe window full: recycle a stale entry, or the home slot as a last resort. */
    if (!stale) stale = &g_sp[id & (SPRINGS - 1)];
    stale->id = id;
    *fresh = true;
    return stale;
}

static float step(Spring *s, float target, AsSpringCfg c) {
    s->touched = g_frame;
    if (!g_motion) { s->x = target; s->v = 0; return target; }
    float t = g_dt;
    while (t > 0) {   /* fixed substeps keep stiff springs stable at low frame rates */
        float h = AS_MIN(t, 1.f / 240.f);
        float a = -c.stiffness * (s->x - target) - c.damping * s->v;
        s->v += a * h;
        s->x += s->v * h;
        t -= h;
    }
    /* at rest within a tolerance that scales with the value: a spring on a 110 px position can
     * otherwise creep forever, its steps below float precision (and as_motion_active stays on) */
    float tol = AS_MAX(1.f, fabsf(target));
    if (fabsf(s->x - target) < 0.0005f * tol && fabsf(s->v) < 0.005f * tol) { s->x = target; s->v = 0; }
    /* "moving" (as_motion_active) means visibly: a spring that follows a creeping target, like a
     * progress bar during playback (0.4 % a second, lagging 2 px), would otherwise keep an idle
     * app at full frame rate for the whole song */
    else if (fabsf(s->x - target) > 0.01f * tol || fabsf(s->v) > 0.02f * tol) { g_moving++; g_moving_id = s->id; }
    return s->x;
}

float as_spring_from(AsId id, float from, float target, AsSpringCfg c) {
    bool fresh;
    Spring *s = slot(id, &fresh);
    if (fresh) { s->x = from; s->v = 0; }
    return step(s, target, c);
}
float as_spring(AsId id, float target, AsSpringCfg c) { return as_spring_from(id, target, target, c); }
void as_spring_kick(AsId id, float value, float velocity) {
    bool fresh;
    Spring *s = slot(id, &fresh);
    s->x = value; s->v = g_motion ? velocity : 0; s->touched = g_frame;
}
void as_spring_set(AsId id, float value) {
    bool fresh;
    Spring *s = slot(id, &fresh);
    s->x = value; s->v = 0; s->touched = g_frame;
}

AsColor as_spring_color(AsId id, AsColor t, AsSpringCfg c) {
    AsColor o;
    o.r = (uint8_t)AS_CLAMP(as_spring(as_idx(id, 1), t.r, c) + .5f, 0.f, 255.f);
    o.g = (uint8_t)AS_CLAMP(as_spring(as_idx(id, 2), t.g, c) + .5f, 0.f, 255.f);
    o.b = (uint8_t)AS_CLAMP(as_spring(as_idx(id, 3), t.b, c) + .5f, 0.f, 255.f);
    o.a = (uint8_t)AS_CLAMP(as_spring(as_idx(id, 4), t.a, c) + .5f, 0.f, 255.f);
    return o;
}

float as_lerp(float a, float b, float t) { return a + (b - a) * t; }
float as_ease_out(float t) { t = AS_CLAMP(t, 0.f, 1.f); float u = 1 - t; return 1 - u * u * u; }
float as_ease_in_out(float t) { t = AS_CLAMP(t, 0.f, 1.f); return t < .5f ? 4 * t * t * t : 1 - powf(-2 * t + 2, 3) / 2; }
