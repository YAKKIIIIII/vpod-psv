/* mini_player: Mini player bar: art, title, play / pause, progress line.
 * Needs: art. */
#include "as_ui_int.h"

/* Mini player (64): 8 · art 48 · 16 · title / artist · play 48 · 8. */
AsGesture as_mini_player(AsId id, AsRect r, const AsArt *art, bool playing, float progress, bool focused) {
    return as_mini_player_glyph(id, r, art, playing, progress, focused, AS_NO_BTN, AS_NO_BTN);
}

AsGesture as_mini_player_glyph(AsId id, AsRect r, const AsArt *art, bool playing, float progress, bool focused,
                               AsButton glyph, AsButton glyph2) {
    const AsTheme *t = T;
    AsGesture g = as_touch_item(id, r, 0);
    float f = as_focus_anim(id, focused), ring = as__ring_anim(id, focused);
    float press = as__press_anim(id, focused);
    AsRect body = as_offset(r, 0, px(-2 * f + 2 * press));
    float rad = AS_R_LG;
    as__raised(body, rad, t->surface2, f, true);
    AsRect c = as_inset(body, AS_U(1));
    AsRect ar = as_cut_left(&c, c.h);
    as_art(ar, AS_R_SM, art);
    as_cut_left(&c, AS_U(2));
    AsRect pb = as_cut_right(&c, c.h);
    (playing ? as_icon_pause : as_icon_play)(as_cx(pb), as_cy(pb), AS_GLYPH, t->text);
    if (glyph != AS_NO_BTN) {   /* the button that opens the full player, where there's no touch */
        float gw = as_glyph_w(glyph, AS_GLYPH), gw2 = glyph2 != AS_NO_BTN ? as_glyph_w(glyph2, AS_GLYPH) : 0;
        float gap = glyph2 != AS_NO_BTN ? AS_HALF : 0;   /* a pair (L R) reads as one chord */
        AsRect gr = as_cut_right(&c, gw + gap + gw2);
        as_cut_right(&c, AS_U(1));
        as_glyph(glyph, gr.x + gw * 0.5f, as_cy(gr), AS_GLYPH);
        if (glyph2 != AS_NO_BTN) as_glyph(glyph2, as_right(gr) - gw2 * 0.5f, as_cy(gr), AS_GLYPH);
    }
    float y = roundf(as_cy(c) - (as_txt_h(AS_T_LABEL) + as_txt_h(AS_T_META)) * 0.5f);
    as_txt_fit(AS_T_LABEL, art->title, c.x, y, c.w - AS_U(1), t->text, AS_AL_LEFT);
    if (art->meta) as_txt_fit(AS_T_META, art->meta, c.x, y + as_txt_h(AS_T_LABEL), c.w - AS_U(1), t->text2, AS_AL_LEFT);
    /* progress: a 2 px line riding 4 px above the bottom edge, inset by the radius */
    AsRect pr = as_rect(body.x + rad, as_bottom(body) - AS_HALF - 2, body.w - rad * 2, 2);
    as_fill(pr, 1, as_alpha(t->text3, 0.25f));
    as_fill(as_rect(pr.x, pr.y, roundf(pr.w * clamp01(progress)), 2), 1, t->accent);
    as_focus_ring(body, rad, ring);
    return g;
}
