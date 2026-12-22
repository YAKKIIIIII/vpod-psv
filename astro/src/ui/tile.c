/* tile: Tile: a raised card washed with its content colour, emblem and caption.
 * Needs: art. */
#include "as_ui_int.h"

/* Tile: 24 px padding; emblem centred in the space above the 24 + 20 caption. */
AsGesture as_tile(AsId id, AsRect r, const AsArt *a, const char *count, bool focused) {
    const AsTheme *t = T;
    AsGesture g = as_touch_item(id, r, 0);
    float f = as_focus_anim(id, focused), ring = as__ring_anim(id, focused);
    float press = as__press_anim(id, focused);
    r.x = roundf(r.x); r.y = roundf(r.y);
    AsRect body = as_offset(as_scale_c(r, 1.f + 0.05f * f - 0.03f * press), 0, px(-AS_HALF * f));
    float rad = AS_R_LG;
    AsColor tint = as_art_color(a);
    as__raised(body, rad, t->surface1, f * 0.6f, true);
    /* the content colour pools in the tile like light through a coloured shade */
    float wash = (t->light ? 0.16f : 0.26f) + 0.16f * clamp01(f);
    as_fill_4(body, rad, as_alpha(tint, wash), as_alpha(tint, wash * 0.55f), as_alpha(tint, wash * 0.25f), as_alpha(tint, 0));
    AsRect in = as_inset(body, AS_U(3));
    AsRect foot = as_cut_bottom(&in, as_txt_h(AS_T_LABEL) + (count ? as_txt_h(AS_T_META) : 0));
    AsColor em = t->light ? as_mix(tint, as_hex(0x000000), 0.25f) : as_mix(tint, as_hex(0xFFFFFF), 0.55f);
    if (a->image) {
        int iw, ih;
        as_image_size(a->image, &iw, &ih);
        float s = AS_MIN(in.w / iw, in.h / ih);
        as_image_tint(a->image, as_center(in, roundf(iw * s), roundf(ih * s)), t->text);
    } else if (a->mark) {
        a->mark(as_cx(in), as_cy(in), AS_U(7), em);   /* 56 px emblem */
    }
    as_txt_fit(AS_T_LABEL, a->title, foot.x, foot.y, foot.w, t->text, AS_AL_LEFT);
    if (count) as_txt_fit(AS_T_META, count, foot.x, foot.y + as_txt_h(AS_T_LABEL), foot.w, t->text2, AS_AL_LEFT);
    as_focus_ring(body, rad * (1.f + 0.05f * f), ring);
    return g;
}
