/* hints: The hint bar: glyph + label pairs, each one a touch target.
 * Needs: glyph. */
#include "as_ui_int.h"

/* Hint bar: glyph · 8 · label, hints 24 apart, a glyph pair 4 apart. Each hint is a touch
 * target the height of the bar; in a pair, each glyph is its own target (L | R). */
AsButton as_hints(AsRect r, const AsHint *h, int n) {
    const float d = AS_GLYPH;
    AsId base = as_id("fe.hints");
    AsButton tapped = AS_NO_BTN;
    float x = as_right(r), cy = roundf(as_cy(r));
    for (int i = n - 1; i >= 0; i--) {
        float right = x;
        float lw = ceilf(as_txt_w(AS_T_META, h[i].label));
        x -= lw;
        as_txt_mid(AS_T_META, h[i].label, as_rect(x, r.y, lw + 1, r.h), T->text2, AS_AL_LEFT);
        x -= AS_U(1);
        bool pair = h[i].b2 != AS_NO_BTN && h[i].b2 != 0;
        float split = x;
        if (pair) {
            float w2 = as_glyph_w(h[i].b2, d);
            as_glyph(h[i].b2, x - w2 * 0.5f, cy, d);
            x -= w2 + AS_HALF;
            split = x + AS_HALF * 0.5f;
        }
        float w1 = as_glyph_w(h[i].b, d);
        as_glyph(h[i].b, x - w1 * 0.5f, cy, d);
        x -= w1;
        /* touch: [glyph 1 | glyph 2 + label] or [glyph + label] */
        AsRect all = as_rect(x - AS_HALF, r.y, right - x + AS_U(1), r.h);
        if (pair) {
            AsRect a = as_rect(all.x, r.y, split - all.x, r.h), b = as_rect(split, r.y, as_right(all) - split, r.h);
            if (as_touch_item(as_idx(base, i * 2), a, 0) == AS_G_TAP) tapped = h[i].b;
            if (as_touch_item(as_idx(base, i * 2 + 1), b, 0) == AS_G_TAP) tapped = h[i].b2;
        } else if (as_touch_item(as_idx(base, i * 2), all, 0) == AS_G_TAP) tapped = h[i].b;
        x -= AS_U(3);
    }
    if (tapped != AS_NO_BTN) as_input_inject(tapped);
    return tapped;
}
