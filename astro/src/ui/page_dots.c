/* page_dots: Page dots for carousels; each dot is tappable.
 * Needs: material. */
#include "as_ui_int.h"

/* 8 px dots, 8 apart; the current one stretches to 24. */
int as_page_dots(float cx, float cy, int n, int cur) {
    const AsTheme *t = T;
    int tapped = -1;
    const float d = AS_U(1), gap = AS_U(1), wide = AS_U(3);
    float total = (n - 1) * (d + gap) + wide;
    float x = roundf(cx - total * 0.5f);
    cy = roundf(cy);
    for (int i = 0; i < n; i++) {
        float k = as_spring(as_idx(as_id("fe.dots"), i), i == cur ? 1.f : 0.f, AS_SPRING_GLIDE);
        float w = d + (wide - d) * k;
        as_fill(as_rect(x, cy - d * 0.5f, w, d), d * 0.5f, as_mix(as_alpha(t->text3, 0.55f), t->text, k));
        /* each dot's target covers its share of the row (grown to 48 high by the hit test) */
        if (as_touch_item(as_idx(as_id("fe.dots.hit"), i), as_rect(x - gap * 0.5f, cy - AS_U(2), w + gap, AS_U(4)), 0) == AS_G_TAP) tapped = i;
        x += w + gap;
    }
    return tapped;
}
