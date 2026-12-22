/* slider: Slider: drag or jump to the finger, D-pad steps.
 * Needs: material. */
#include "as_ui_int.h"

/* 8 px track; knob 16, growing to 24 when focused. */
float as_slider(AsId id, AsRect r, float v, bool focused) {
    const AsTheme *t = T;
    v = clamp01(v);
    const float th = AS_U(1);
    float cy = roundf(as_cy(r));
    AsRect tr = as_rect(r.x, cy - th * 0.5f, r.w, th);
    /* touch: the whole slider (at least 48 tall) is the target; jump to the finger, then follow it */
    as_touch_item(id, as_rect(r.x - AS_U(1), r.y, r.w + AS_U(2), r.h), AS_TOUCH_DRAG);
    float fx;
    bool dragging = as_touch_drag(id, &fx, NULL);
    if (dragging) {
        v = clamp01((fx - tr.x) / AS_MAX(tr.w, 1.f));
        as_spring_set(ON(id, 0x51), v);
    }
    float f = as__lift_anim(id, as__focus_shown(focused) || dragging), ring = as__ring_anim(id, focused);
    as__sunken(tr, th * 0.5f);
    float vv = as_spring(ON(id, 0x51), v, AS_SPRING_SNAP);
    float kx = roundf(tr.x + tr.w * vv);
    as_fill(as_rect(tr.x, tr.y, AS_MAX(th, kx - tr.x), th), th * 0.5f, t->accent);
    float kd = 2 * roundf((AS_U(2) + AS_U(1) * AS_CLAMP(f, 0.f, 1.2f)) * 0.5f);
    AsRect knob = as_rect(kx - kd * 0.5f, cy - kd * 0.5f, kd, kd);
    as_shadow(as_offset(knob, 0, 2), kd * .5f, 4, -1, as_alpha(t->shadow, t->light ? 0.25f : 0.5f));
    AsColor kc = t->light ? as_hex(0xFFFFFF) : t->text;
    as_fill_v(knob, kd * .5f, kc, shade(kc, 0.06f));
    as_focus_ring(knob, kd * 0.5f, ring);
    return v;
}
