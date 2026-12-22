/* toggle: On / off switch.
 * Needs: material. */
#include "as_ui_int.h"

/* 56 x 32 track, 24 knob, 4 px inset. */
void as__toggle_draw(AsId id, float x, float cy, bool on) {
    const AsTheme *t = T;
    AsRect tr = as_rect(roundf(x) - AS_TOGGLE_W, roundf(cy) - 16, AS_TOGGLE_W, 32);
    float k = as_spring(ON(id, 0x7066), on ? 1.f : 0.f, AS_SPRING_SNAP);
    as__sunken(tr, 16);
    if (k > 0.01f) {
        as_fill(tr, 16, as_alpha(t->accent, k));
        as_fill_v(as_rect(tr.x, tr.y, tr.w, AS_U(1)), 16, as_alpha(t->shadow, 0.18f * k), as_alpha(t->shadow, 0));
    }
    const float kd = AS_U(3);
    AsRect knob = as_rect(px(tr.x + AS_HALF + (tr.w - 2 * AS_HALF - kd) * k), tr.y + AS_HALF, kd, kd);
    AsColor kc = t->light ? as_hex(0xFFFFFF) : as_mix(t->text2, t->on_accent, k);
    as_shadow(as_offset(knob, 0, 2), kd * .5f, 3, -1, as_alpha(t->shadow, t->light ? 0.25f : 0.5f));
    as_fill_v(knob, kd * .5f, lit(kc, t->light ? 0 : 0.06f), shade(kc, 0.05f));
}

AsGesture as_toggle(AsId id, float x, float cy, bool on) {
    AsGesture g = as_touch_item(id, as_rect(roundf(x) - AS_TOGGLE_W, roundf(cy) - 16, AS_TOGGLE_W, 32), 0);
    as__toggle_draw(id, x, cy, on);
    return g;
}
