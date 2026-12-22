/* sheet: Scrim and sheets (bottom or centred).
 * Needs: material. */
#include "as_ui_int.h"

void as_scrim(float amount) {
    if (amount <= 0.001f) return;
    as_fill(as_screen(), 0, as_alpha(T->scrim, clamp01(amount)));
}

/* Sheets: radius 24, 32 px padding on every side. */
AsRect as_sheet(AsRect r, float open, bool centered) {
    float e = clamp01(open);
    AsRect s = centered ? as_offset(as_scale_c(r, 0.96f + 0.04f * e), 0, px((1 - e) * AS_U(2)))
                        : as_offset(r, 0, px((1 - e) * (r.h * 0.35f + AS_U(3))));
    as_elevation_f(s, AS_R_XL, 1.f + 2.f * e);
    as__raised(s, AS_R_XL, T->surface1, 0, false);
    if (e > 0.5f) as_touch_block(as_idx(as_id("fe.sheet"), (int)(r.x * 31 + r.y)), s);   /* nothing underneath reacts */
    return as_inset(s, AS_U(4));
}
