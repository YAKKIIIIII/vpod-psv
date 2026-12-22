/* status: Battery and clock for the top bar.
 * Needs: material. */
#include "as_ui_int.h"

/* 24 x 12 battery (+ 2 px nub), 2 px outline, level inset 3 px. */
void as_battery(float x, float cy, int pct, bool charging) {
    const AsTheme *t = T;
    AsRect b = as_rect(roundf(x), roundf(cy) - 6, 24, 12);
    AsColor ink = t->text2;
    as_stroke(b, AS_R_XS, 2.f, ink);
    as_fill(as_rect(as_right(b) + 1, b.y + 4, 2, 4), 1, ink);
    if (pct >= 0) {
        AsColor lvl = charging ? t->success : pct <= 15 ? t->danger : ink;
        float w = roundf(18.f * AS_CLAMP(pct, 6, 100) / 100.f);
        as_fill(as_rect(b.x + 3, b.y + 3, w, 6), 2, lvl);
    }
}

void as_status(float right, float cy) {
    bool chg = false;
    int pct = as_battery_percent(&chg);
    char clock[16];
    int h, m;
    as_local_time(&h, &m);
    if (as_clock_24h()) snprintf(clock, sizeof(clock), "%02d:%02d", h, m);
    else snprintf(clock, sizeof(clock), "%d:%02d", h % 12 ? h % 12 : 12, m);
    float x = right - 27;   /* 24 battery + 3 px for the nub */
    as_battery(x, cy, pct, chg);
    x -= AS_U(1);
    const AsTypeSpec *s = as_type(AS_T_LABEL);
    as_text(clock, x, as_text_center_y(cy, s->px, s->weight), s->px, s->weight, T->text2, AS_AL_RIGHT);
}
