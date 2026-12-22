/* icon_button: Round icon buttons (40, 48 or 64), flat toolbar or accent.
 * Needs: material. */
#include "as_ui_int.h"

/* Icon buttons: 40, 48 or 64. Icon 20 / 24 / 28. */
static float icon_for(float d) { return d >= 64 ? 28.f : d >= 48 ? AS_GLYPH : 20.f; }

AsGesture as_icon_button(AsId id, float cx, float cy, float d, AsIcon icon, bool big, bool focused) {
    const AsTheme *t = T;
    cx = roundf(cx); cy = roundf(cy);
    AsGesture g = as_touch_item(id, as_rect(cx - d * .5f, cy - d * .5f, d, d), 0);
    float f = as_focus_anim(id, focused), ring = as__ring_anim(id, focused);
    float press = as__press_anim(id, focused);
    float s = 1.f + f * 0.06f - press * 0.05f;
    AsRect r = as_scale_c(as_rect(cx - d * .5f, cy - d * .5f, d, d), s);
    r = as_offset(r, 0, px(-2.f * f));
    float rad = r.w * 0.5f, isz = icon_for(d);
    if (big) {
        as_elevation_f(r, rad, 1.2f + f * 1.4f);
        as__raised(r, rad, t->accent, 0, false);
        icon(as_cx(r), as_cy(r), isz, t->on_accent);
    } else {
        /* toolbar buttons rest flat on the ground and rise into a keycap when focused or pressed */
        float k = AS_MAX(f, press);
        if (k > 0.01f) { as_alpha_push(clamp01(k)); as__raised(r, rad, t->surface2, k, true); as_alpha_pop(); }
        icon(as_cx(r), as_cy(r), isz, as_mix(t->text2, t->text, clamp01(k)));
    }
    as_focus_ring(r, rad, ring);
    return g;
}
