/* segmented: Segmented control: a sunken well with a sliding keycap.
 * Needs: material. */
#include "as_ui_int.h"

/* Sunken well; the selected segment is a raised keycap inset 4 px inside it. */
int as_segmented(AsId id, AsRect r, const char *const *labels, int n, int sel, bool focused) {
    const AsTheme *t = T;
    if (n <= 0) return -1;
    int tapped = -1;
    float ring = as__ring_anim(id, focused);
    float rad = r.h * 0.5f;
    as__sunken(r, rad);
    AsRect in = as_inset(r, AS_HALF);
    float seg_w = in.w / n;
    float pos = as_spring(ON(id, 0x5e9), (float)sel, AS_SPRING_GLIDE);
    AsRect key = as_rect(px(in.x + seg_w * pos), in.y, roundf(seg_w), in.h);
    as__raised(key, in.h * 0.5f, t->surface2, as__focus_shown(focused) ? 0.6f : 0.2f, true);
    for (int i = 0; i < n; i++) {
        float near = 1.f - AS_CLAMP(fabsf(pos - i), 0.f, 1.f);
        AsColor c = as_mix(t->text2, t->text, near);
        AsRect sr = as_rect(roundf(in.x + seg_w * i), in.y, roundf(seg_w), in.h);
        as_txt_mid(AS_T_LABEL, labels[i], sr, c, AS_AL_CENTER);
        if (as_touch_item(as_idx(id, 100 + i), as_rect(sr.x, r.y, sr.w, r.h), 0) == AS_G_TAP) tapped = i;
    }
    as_focus_ring(r, rad, ring);
    return tapped;
}
