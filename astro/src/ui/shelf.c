/* shelf: Horizontal shelf / carousel with touch scrolling and momentum.
 * Needs: material. */
#include "as_ui_int.h"

AsHit as_shelf(AsId id, AsRect r, AsList *l, float item_w, float gap, bool focused, AsShelfItemFn draw, void *user) {
    AsHit hit = { -1, AS_G_NONE };
    if (l->count <= 0) return hit;
    float step = item_w + gap;
    float visible = (r.w + gap) / step;
    /* touch: drag anywhere across the shelf (screen edge to edge) to scroll; fling to coast */
    l->scroll = as_touch_scroll(ON(id, 0x7c), as_rect(0, r.y, AS_SCREEN_W, r.h), true, &l->scroll_target, step,
                                AS_MAX(0.f, l->count - visible));
    /* carousels: the index rides along with a touch scroll, mapped across the scroll range, so
     * page dots and anything keyed to the index (ambient colour) follow the finger. The mapped
     * item is always on screen. */
    float max = AS_MAX(0.f, l->count - visible);
    if (l->touch_selects && max > 0 && as_touch_scrolling(ON(id, 0x7c)))
        l->index = AS_CLAMP((int)roundf(AS_CLAMP(l->scroll, 0.f, max) / max * (l->count - 1)), 0, l->count - 1);
    /* clip horizontally to the screen so items slide in from the bleed, but leave room above
     * and below for lift, shadow and the focus edge */
    as_clip_push(as_rect(0, r.y - AS_U(3), AS_SCREEN_W, r.h + AS_U(7)));
    int first = AS_MAX(0, (int)floorf(l->scroll) - 1);
    int last = AS_MIN(l->count - 1, (int)ceilf(l->scroll + visible) + 1);
    for (int pass = 0; pass < 2; pass++)
        for (int i = first; i <= last; i++) {
            bool f = focused && i == l->index;
            if ((pass == 1) != f) continue;   /* focused item last, on top */
            AsGesture g = draw(i, as_rect(roundf(r.x + (i - l->scroll) * step), r.y, item_w, r.h), f, user);
            if (g) { hit.index = i; hit.gesture = g; }
        }
    as_clip_pop();
    return hit;
}
