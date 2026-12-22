/* material: The material every component is made of: the backdrop, raised and sunken surfaces,
 * the focus edge, and the shared focus / press animations.
 * Needs: nothing (every component needs this). */
#include "as_ui_int.h"

void as_backdrop(void) {
    const AsTheme *t = T;
    as_clear(t->bg_bottom);
    as_fill_v(as_screen(), 0, t->bg_top, t->bg_bottom);
    /* the lamp: a warm pool of light high above the centre of the screen */
    if (t->lamp.a) as_glow(AS_SCREEN_W * 0.5f, -80, 704, 416, t->lamp);
    /* ambient: the room takes on the colour of what you're looking at */
    AsColor a = as_ambient_now();
    if (a.a > 2) {
        float k = t->light ? 0.20f : t->mode == AS_MODE_OLED ? 0.12f : t->mode == AS_MODE_INK ? 0.20f : 0.30f;
        as_glow(AS_SCREEN_W * 0.32f, 40, 640, 384, as_alpha(a, k));
        as_glow(AS_SCREEN_W * 0.85f, AS_SCREEN_H + 40, 512, 304, as_alpha(a, k * 0.45f));
    }
}

/* The raised material: a 1 px rim of lamp light along the top edge and a body a touch brighter at
 * the top than the bottom. `base` is the body colour; lift brightens it toward surface3. */
void as__raised(AsRect r, float rad, AsColor base, float lift, bool shadow) {
    const AsTheme *t = T;
    if (shadow) as_elevation_f(r, rad, 1.f + lift * 1.6f);
    AsColor body = t->light ? base : as_mix(base, t->surface3, clamp01(lift) * 0.85f);
    AsColor top = t->light ? body : lit(body, 0.035f);
    AsColor bot = t->light ? shade(body, 0.015f) : shade(body, 0.06f);
    if (!t->light && t->rim.a) {
        as_fill(r, rad, as_over(as_alpha(t->rim, 1.f + lift * 0.8f), top));
        as_fill_v(as_rect(r.x, r.y + 1, r.w, r.h - 1), AS_MAX(rad - 0.5f, 0.f), top, bot);
    } else {
        as_fill_v(r, rad, top, bot);
    }
}

void as__sunken(AsRect r, float rad) {
    const AsTheme *t = T;
    /* lower lip catches the lamp; the top inner edge falls into shadow */
    as_fill(as_offset(r, 0, 1), rad, t->light ? as_hexa(0xFFFFFF, 0.9f) : as_alpha(t->rim, 1.2f));
    as_fill(r, rad, t->well);
    float sh = AS_MAX(AS_MIN(r.h, AS_U(1)), rad * 2);
    as_fill_v(as_rect(r.x, r.y, r.w, sh), rad, as_alpha(t->shadow, t->light ? 0.10f : 0.32f), as_alpha(t->shadow, 0));
}

void as_surface(AsRect r, float rad, AsSurfaceKind kind, float lift) {
    if (kind == AS_SUNKEN) as__sunken(r, rad);
    else if (kind == AS_FLAT) as_fill(r, rad, T->surface1);
    else as__raised(r, rad, T->surface1, lift, true);
}
void as_card(AsRect r) { as__raised(r, AS_R_LG, T->surface1, 0, true); }

/* A quiet 1 px edge on the shape itself, not a ring around it: the focused surface's lift and
 * brighter fill already set it apart, so this only crisps its outline. */
#define FOCUS_EDGE_ALPHA 0.28f
void as_focus_ring(AsRect r, float rad, float amount) {
    amount = clamp01(amount) * as_focus_visibility();   /* hides while touch is in use */
    if (amount <= 0.01f) return;
    as_stroke(r, rad, 1.f, as_alpha(T->focus, amount * FOCUS_EDGE_ALPHA));
}

/* Focus is a button-input state. A tap moves focus too (so the D-pad carries on from there), but
 * while touch is in use the focused look stays down: a tapped control shows its press, then goes
 * back to rest instead of staying lifted. The first D-pad press brings the lift and ring back. */
bool as__focus_shown(bool focused) { return focused && !as_touch_mode(); }
float as__lift_anim(AsId id, bool on) { return as_spring(ON(id, 0xF0C5), on ? 1.f : 0.f, AS_SPRING_SOFT); }
float as_focus_anim(AsId id, bool focused) { return as__lift_anim(id, as__focus_shown(focused)); }
float as__ring_anim(AsId id, bool focused) { return as_spring(ON(id, 0x1216), focused ? 1.f : 0.f, AS_SPRING_SNAP); }

/* Pressed: confirm held on the focused thing, or a finger down on it. 0..1, springs. */
float as__press_anim(AsId id, bool focused) {
    bool p = (focused && as_held(AS_CONFIRM) && !as_touch_mode()) || as_touch_pressed(id);
    return as_spring(ON(id, 0x9e55), p ? 1.f : 0.f, AS_SPRING_SNAP);
}

void as_divider(float x, float y, float w) { as_fill(as_rect(x, y, w, 1), 0, T->hairline); }
