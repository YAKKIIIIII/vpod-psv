/* tabs: Top tabs with L / R shoulder glyphs.
 * Needs: glyph. */
#include "as_ui_int.h"

/* Tabs (48 high): [L] · 16 · label · 32 · label · 16 · [R], all on the bar's centre line (the
 * status clock shares it). The selected tab carries a 24 x 4 accent pill 8 px above the bar's
 * bottom edge. */
int as_tabs(AsId id, AsRect r, const char *const *labels, int n, int sel) {
    const AsTheme *t = T;
    const float gd = AS_GLYPH, gap = AS_U(4);
    float cy = roundf(as_cy(r));
    float gw = as_glyph_w(AS_L, gd);
    int tapped = -1;
    as_glyph(AS_L, r.x + gw * 0.5f, cy, gd);
    if (as_touch_item(ON(id, 0x4c), as_rect(r.x, r.y, gw, r.h), 0) == AS_G_TAP) as_input_inject(AS_L);
    float x = r.x + gw + AS_U(2);
    float sel_x = x, sel_w = 0;
    for (int i = 0; i < n; i++) {
        float w = ceilf(as_txt_w(AS_T_HEADING, labels[i]));
        float k = as_spring(as_idx(id, i), i == sel ? 1.f : 0.f, AS_SPRING_SNAP);
        as_txt_mid(AS_T_HEADING, labels[i], as_rect(x, r.y, w + 1, r.h), as_mix(t->text3, t->text, k), AS_AL_LEFT);
        if (i == sel) { sel_x = x; sel_w = w; }
        /* each label's target spans half the gap on either side */
        if (as_touch_item(as_idx(id, 200 + i), as_rect(x - gap * 0.5f, r.y, w + gap, r.h), 0) == AS_G_TAP) tapped = i;
        x += w + gap;
    }
    float rx = x - gap + AS_U(2);
    as_glyph(AS_R, rx + gw * 0.5f, cy, gd);
    if (as_touch_item(ON(id, 0x52), as_rect(rx, r.y, gw, r.h), 0) == AS_G_TAP) as_input_inject(AS_R);
    float mx = as_spring(ON(id, 0x3a), sel_x + sel_w * 0.5f, AS_SPRING_GLIDE);
    float mw = AS_U(3);
    as_fill(as_rect(px(mx - mw * 0.5f), as_bottom(r) - AS_U(1), mw, AS_HALF), 2, t->accent);
    return tapped;
}
