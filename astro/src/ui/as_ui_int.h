/* as_ui_int.h - shared by Astro's component files; not part of the public API.
 *
 * Each file in src/ui/ is one component (see components.json for what each one needs). They
 * all draw with the same material, defined in material.c and declared here, so a copied
 * component looks and moves exactly like the rest of Astro. */
#pragma once
#include "astro/as_ui.h"
#include "astro/as_app.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define T (as_theme())
#define ON(id, k) as_idx((id), (k))

/* Lifts and presses: whole pixels, so a resting or settled control always sits on the grid. */
static inline float px(float v) { return roundf(v); }
static inline float clamp01(float v) { return AS_CLAMP(v, 0.f, 1.f); }
static inline AsColor lit(AsColor c, float k) { return as_mix(c, as_hex(0xFFFFFF), k); }
static inline AsColor shade(AsColor c, float k) { return as_mix(c, as_hex(0x000000), k); }

/* material.c */
void  as__raised(AsRect r, float rad, AsColor base, float lift, bool shadow);
void  as__sunken(AsRect r, float rad);
bool  as__focus_shown(bool focused);           /* focused, and not hidden by touch mode */
float as__lift_anim(AsId id, bool on);         /* the focus lift, 0..1 */
float as__ring_anim(AsId id, bool focused);    /* the focus edge, 0..1 */
float as__press_anim(AsId id, bool focused);   /* confirm held or finger down, 0..1 */

/* glyph.c */
void as__glyph_ex(AsButton b, float cx, float cy, float d, AsColor bg, AsColor fg, bool mono);

/* toggle.c */
void as__toggle_draw(AsId id, float x, float cy, bool on);
