/* chip: Filter chips.
 * Needs: material. */
#include "as_ui_int.h"

/* Chip (40 high): 16 · [8 dot · 8] · label · 16. Room for the dot is always reserved, so a
 * chip never changes width when it becomes selected. */
float as_chip_w(const char *label) { return as_ceil8(as_txt_w(AS_T_LABEL, label) + AS_U(2) * 2 + AS_U(2)); }

AsGesture as_chip(AsId id, AsRect r, const char *label, bool selected, bool focused) {
    const AsTheme *t = T;
    AsGesture g = as_touch_item(id, r, 0);
    float f = as_focus_anim(id, focused), ring = as__ring_anim(id, focused);
    float press = as__press_anim(id, focused);
    float rad = r.h * 0.5f;
    AsRect body = as_offset(r, 0, px(-2.f * f + 2.f * press));
    float sk = as_spring(ON(id, 0x5e1), selected ? 1.f : 0.f, AS_SPRING_SNAP);
    as__raised(body, rad, t->surface1, f, f > 0.05f);
    if (sk > 0.01f) as_fill(body, rad, as_alpha(t->accent_wash, sk));
    float lw = ceilf(as_txt_w(AS_T_LABEL, label));
    const float dot = AS_U(1);
    /* the group [dot · 8 · label] slides from "label centred" to "dot + label centred" */
    float shift = (dot + AS_U(1)) * 0.5f * sk;
    float lx = roundf(as_cx(body) - lw * 0.5f + shift);
    if (sk > 0.01f) as_circle(lx - AS_U(1) - dot * 0.5f, roundf(as_cy(body)), dot * 0.5f * sk, t->accent);
    AsColor c = as_mix(as_mix(t->text2, t->text, clamp01(f)), t->accent_text, sk);
    as_txt_mid(AS_T_LABEL, label, as_rect(lx, body.y, lw + 1, body.h), c, AS_AL_LEFT);
    as_focus_ring(body, rad, ring);
    return g;
}
