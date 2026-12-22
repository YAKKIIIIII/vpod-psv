/* cover: Cover: art with title and meta; lifts when focused.
 * Needs: art. */
#include "as_ui_int.h"

/* Cover: art, 8 px, title (24 line), meta (20 line). Focus lifts 4 px and scales 6%. */
AsGesture as_cover(AsId id, AsRect r, float aspect, const AsArt *a, bool focused) {
    const AsTheme *t = T;
    AsGesture g = as_touch_item(id, r, 0);
    float f = as_focus_anim(id, focused), ring = as__ring_anim(id, focused);
    float press = as__press_anim(id, focused);
    if (aspect <= 0) aspect = 1;
    r.x = roundf(r.x); r.y = roundf(r.y);
    float ah = roundf(r.w / aspect);
    AsRect art = as_rect(r.x, r.y, r.w, ah);
    /* pressed: the sleeve sinks a little under the finger */
    AsRect shown = as_offset(as_scale_c(art, 1.f + 0.06f * f - 0.04f * press), 0, px(-AS_HALF * f));
    float rad = AS_R_MD * (1.f + 0.06f * f);
    AsRect drawn = as_art_rect(shown, a);   /* box art keeps its shape */
    as_elevation_f(drawn, rad, 0.6f + 2.2f * f);
    as_art(shown, rad, a);
    as_focus_ring(drawn, rad, ring);
    float cy = as_bottom(art) + AS_U(1) + px(AS_HALF * AS_MAX(f, 0.f));
    float k = clamp01(f);
    if (a->title) as_txt_fit(AS_T_LABEL, a->title, r.x, cy, r.w, as_mix(t->text2, t->text, k), AS_AL_LEFT);
    if (a->meta) as_txt_fit(AS_T_META, a->meta, r.x, cy + as_txt_h(AS_T_LABEL), r.w, t->text3, AS_AL_LEFT);
    return g;
}
