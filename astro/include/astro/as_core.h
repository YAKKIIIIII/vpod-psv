/* as_core.h - Astro core: colour, rectangles, rect-cut layout and motion.
 *
 * Astro is immediate mode. Every frame you describe the screen; Astro keeps only the small amount
 * of state that animation needs (springs keyed by an id you pass in). Nothing here touches SDL. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#define AS_SCREEN_W 960
#define AS_SCREEN_H 544
/* PSP: the 480 x 272 panel draws this 960 x 544 layout at half size (as_gfx). ASTRO_PSP_PREVIEW
 * does the same on desktop, to review the PSP look without hardware. */
#if defined(__psp__) || defined(ASTRO_PSP_PREVIEW)
#define AS_PSP_SCALE 1
#endif

#define AS_MIN(a, b) ((a) < (b) ? (a) : (b))
#define AS_MAX(a, b) ((a) > (b) ? (a) : (b))
#define AS_CLAMP(v, lo, hi) ((v) < (lo) ? (lo) : (v) > (hi) ? (hi) : (v))
#define AS_LEN(a) (sizeof(a) / sizeof((a)[0]))

/* ------------------------------------------------------------------ colour */
typedef struct AsColor { uint8_t r, g, b, a; } AsColor;

static inline AsColor as_hex(uint32_t rgb) { AsColor c = { (uint8_t)(rgb >> 16), (uint8_t)(rgb >> 8), (uint8_t)rgb, 255 }; return c; }
static inline AsColor as_hexa(uint32_t rgb, float a) { AsColor c = as_hex(rgb); c.a = (uint8_t)(AS_CLAMP(a, 0.f, 1.f) * 255.f + .5f); return c; }
AsColor as_alpha(AsColor c, float a);            /* multiplies alpha */
AsColor as_mix(AsColor a, AsColor b, float t);   /* linear blend, alpha included */
AsColor as_over(AsColor top, AsColor under);     /* composite top over an opaque colour */
float   as_luma(AsColor c);                      /* relative luminance 0..1 (WCAG) */
float   as_contrast(AsColor a, AsColor b);       /* WCAG contrast ratio, 1..21 */

/* ------------------------------------------------------------------ rects + layout
 * Layout is rect-cutting: start from a region and cut pieces off its edges. It composes without
 * a layout engine and reads top to bottom like the screen:
 *
 *     AsRect area = as_screen_safe();
 *     AsRect top  = as_cut_top(&area, 56);       // header bar
 *     AsRect foot = as_cut_bottom(&area, 40);    // hint bar
 *     AsRect side = as_cut_left(&area, 300);     // list; area is now the detail pane
 */
typedef struct AsRect { float x, y, w, h; } AsRect;

static inline AsRect as_rect(float x, float y, float w, float h) { AsRect r = { x, y, w, h }; return r; }
AsRect as_screen(void);                          /* 0,0,960,544 */
AsRect as_screen_safe(void);                     /* screen inset by the page margin */
AsRect as_cut_top(AsRect *r, float h);
AsRect as_cut_bottom(AsRect *r, float h);
AsRect as_cut_left(AsRect *r, float w);
AsRect as_cut_right(AsRect *r, float w);
AsRect as_inset(AsRect r, float d);
AsRect as_inset_xy(AsRect r, float dx, float dy);
AsRect as_offset(AsRect r, float dx, float dy);
AsRect as_grow(AsRect r, float d);               /* negative inset */
AsRect as_scale_c(AsRect r, float s);            /* scale about the centre */
AsRect as_center(AsRect outer, float w, float h);
/* i-th of n equal cells across / down r with `gap` between them. */
AsRect as_hcell(AsRect r, int n, int i, float gap);
AsRect as_vcell(AsRect r, int n, int i, float gap);
static inline float as_cx(AsRect r) { return r.x + r.w * 0.5f; }
static inline float as_cy(AsRect r) { return r.y + r.h * 0.5f; }
static inline float as_right(AsRect r) { return r.x + r.w; }
static inline float as_bottom(AsRect r) { return r.y + r.h; }
bool as_contains(AsRect r, float x, float y);

/* ------------------------------------------------------------------ ids
 * Animated components need a stable id. Hash a string, or mix an index into a parent id. */
typedef uint32_t AsId;
AsId as_id(const char *s);
AsId as_idx(AsId parent, int index);

/* ------------------------------------------------------------------ motion
 * Springs are critically or slightly under-damped and frame-rate independent, so every
 * animation can be interrupted mid-flight and settles the same at 30 or 60 fps.
 * as_spring() keeps its state in a small table keyed by id; entries that are not touched for a
 * second are recycled, so you never allocate or free animation state yourself. */
typedef struct AsSpringCfg { float stiffness, damping; } AsSpringCfg;
extern const AsSpringCfg AS_SPRING_SNAP;    /* focus edge, toggles: fast, no overshoot */
extern const AsSpringCfg AS_SPRING_SOFT;    /* lifts and tiles: one small, soft overshoot */
extern const AsSpringCfg AS_SPRING_GLIDE;   /* scrolling, sheets, page changes: smooth */
extern const AsSpringCfg AS_SPRING_DRIFT;   /* ambient colour, backdrops: slow */

void  as_motion_begin_frame(float dt);      /* called by as_frame_begin() */
float as_dt(void);
float as_time(void);                        /* seconds since start */
void  as_motion_enable(bool on);            /* off = every spring jumps to its target */
bool  as_motion_enabled(void);
/* True while any spring moved last frame (an animation, a scroll settling): apps that slow down
 * when nothing changes (as_frame_pace) keep full speed while this holds. */
bool  as_motion_active(void);
AsId  as_motion_culprit(void);   /* the id of one spring that moved last frame (0: none), for logs */
float as_spring(AsId id, float target, AsSpringCfg cfg);
/* Like as_spring, but the first time an id is seen it starts at `from`. */
float as_spring_from(AsId id, float from, float target, AsSpringCfg cfg);
void  as_spring_set(AsId id, float value);  /* jump without animating */
void  as_spring_kick(AsId id, float value, float velocity);   /* jump, keeping a velocity (fling) */
AsColor as_spring_color(AsId id, AsColor target, AsSpringCfg cfg);

float as_lerp(float a, float b, float t);
float as_ease_out(float t);                 /* exponential-feel cubic ease-out */
float as_ease_in_out(float t);
