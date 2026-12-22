/* transport: Media transport: shuffle, previous, play / pause, next, repeat.
 * Needs: icon_button. */
#include "as_ui_int.h"

/* shuffle 40 · prev 48 · play 64 · next 48 · repeat 40, centres 96 apart. */
int as_transport(AsId id, AsRect r, const AsTransport *tp) {
    int tapped = -1;
    const AsTheme *t = T;
    float cx = roundf(as_cx(r)), cy = roundf(as_cy(r));
    const float big = AS_U(8), mid = AS_U(6), small = AS_U(5);
    float xs[5] = { cx - AS_U(24), cx - AS_U(12), cx, cx + AS_U(12), cx + AS_U(24) };
    AsIcon icons[5] = { as_icon_shuffle, as_icon_prev, tp->playing ? as_icon_pause : as_icon_play, as_icon_next, as_icon_repeat };
    float ds[5] = { small, mid, big, mid, small };
    for (int i = 0; i < 5; i++)
        if (as_icon_button(as_idx(id, i), xs[i], cy, ds[i], icons[i], i == 2, tp->focus == i) == AS_G_TAP) tapped = i;
    /* shuffle / repeat "on": a 4 px accent dot 8 px under the button; the icon stays legible */
    float dy = cy + small * 0.5f + AS_U(1);
    if (tp->shuffle) as_circle(xs[0], dy, 2, t->accent);
    if (tp->repeat) as_circle(xs[4], dy, 2, t->accent);
    return tapped;
}
