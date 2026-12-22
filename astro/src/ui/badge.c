/* badge: Small count / label badges.
 * Needs: material. */
#include "as_ui_int.h"

/* 24 high, 8 padding, at least square. */
void as_badge(float x, float cy, const char *text, bool accent, AsAlign al) {
    const AsTheme *t = T;
    float h = AS_H_BADGE, w = AS_MAX(h, as_ceil8(as_txt_w(AS_T_TINY, text) + AS_U(2)));
    x = roundf(x);
    if (al == AS_AL_CENTER) x -= w * 0.5f; else if (al == AS_AL_RIGHT) x -= w;
    AsRect r = as_rect(x, roundf(cy) - h * 0.5f, w, h);
    as_fill(r, h * 0.5f, accent ? t->accent : (t->light ? t->well : t->surface3));
    as_txt_mid(AS_T_TINY, text, r, accent ? t->on_accent : t->text, AS_AL_CENTER);
}
