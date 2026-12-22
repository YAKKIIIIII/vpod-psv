/* scrollbar: Thin scroll position indicator.
 * Needs: material. */
#include "as_ui_int.h"

void as_scrollbar(AsRect r, float pos, float visible, float total) {
    if (total <= visible || total <= 0) return;
    const AsTheme *t = T;
    float w = AS_HALF, x = as_right(r) - w;
    float h = roundf(AS_MAX(AS_U(3), r.h * visible / total));
    float y = roundf(r.y + (r.h - h) * clamp01(pos / (total - visible)));
    as_fill(as_rect(x, r.y, w, r.h), w * .5f, as_alpha(t->text3, 0.12f));
    as_fill(as_rect(x, y, w, h), w * .5f, as_alpha(t->text3, 0.6f));
}
