/* empty: Empty state: icon well, heading, line and an action.
 * Needs: glyph. */
#include "as_ui_int.h"

/* Empty state: 96 well (40 icon) · 24 · heading 28 · 8 · line (24s) · 24 · action 24. */
AsGesture as_empty(AsRect r, AsIcon icon, const char *title, const char *line, AsButton glyph, const char *action) {
    const AsTheme *t = T;
    AsGesture g = AS_G_NONE;
    float cx = roundf(as_cx(r));
    const float well_d = AS_U(12);
    float mw = AS_MIN(r.w - 2 * AS_U(4), AS_U(48));
    float lh = line ? as_txt_wrap(AS_T_CALLOUT, line, 0, 0, mw, as_hexa(0, 0), AS_AL_CENTER, 3) : 0;
    float total = well_d + AS_U(3) + as_txt_h(AS_T_HEADING) + AS_U(1) + lh + (action ? AS_U(3) + AS_GLYPH : 0);
    float y = roundf(as_cy(r) - total * 0.5f);
    as__sunken(as_rect(cx - well_d * 0.5f, y, well_d, well_d), well_d * 0.5f);
    if (icon) icon(cx, y + well_d * 0.5f, AS_U(5), t->text2);
    y += well_d + AS_U(3);
    as_txt(AS_T_HEADING, title, cx, y, t->text, AS_AL_CENTER);
    y += as_txt_h(AS_T_HEADING) + AS_U(1);
    if (line) y += as_txt_wrap(AS_T_CALLOUT, line, cx - mw * 0.5f, y, mw, t->text2, AS_AL_CENTER, 3);
    if (action) {
        y += AS_U(3);
        float aw = ceilf(as_txt_w(AS_T_LABEL, action));
        float gw = glyph != AS_NO_BTN ? as_glyph_w(glyph, AS_GLYPH) + AS_U(1) : 0;
        float x = roundf(cx - (aw + gw) * 0.5f);
        if (glyph != AS_NO_BTN) as_glyph(glyph, x + AS_GLYPH * 0.5f, y + AS_GLYPH * 0.5f, AS_GLYPH);
        as_txt_mid(AS_T_LABEL, action, as_rect(x + gw, y, aw + 1, AS_GLYPH), t->text, AS_AL_LEFT);
        g = as_touch_item(as_id("fe.empty.action"), as_rect(x - AS_U(1), y, aw + gw + AS_U(2), AS_GLYPH), 0);
        if (g == AS_G_TAP && glyph != AS_NO_BTN) as_input_inject(glyph);
    }
    return g;
}
