/* button: Buttons: primary, secondary, quiet and danger, with an optional glyph or icon.
 * Needs: glyph. */
#include "as_ui_int.h"

/* Button anatomy (48 high): 24 padding · [glyph 24 | icon 24] · 8 · label · 24 padding.
 * Small (40 high): 16 padding, glyph / icon 20. Width rounds up to the 8 px grid. */
static float btn_pad(const AsButtonSpec *b) { return b->small ? AS_U(2) : AS_U(3); }
static float btn_lead_sz(const AsButtonSpec *b) { return b->small ? 20.f : AS_GLYPH; }
static bool btn_glyph(const AsButtonSpec *b) { return b->glyph != AS_NO_BTN && b->glyph != 0; }

float as_button_w(const AsButtonSpec *b) {
    float lead = (b->icon || btn_glyph(b)) ? btn_lead_sz(b) + AS_U(1) : 0;
    return as_ceil8(as_txt_w(AS_T_LABEL, b->label) + lead + 2 * btn_pad(b));
}

AsGesture as_button(AsId id, AsRect r, const AsButtonSpec *b, bool focused) {
    const AsTheme *t = T;
    if (b->disabled) focused = false;
    AsGesture g = b->disabled ? AS_G_NONE : as_touch_item(id, r, 0);
    float f = as_focus_anim(id, focused), ring = as__ring_anim(id, focused);
    float press = b->disabled ? 0.f : as__press_anim(id, focused);
    float rad = r.h * 0.5f;
    AsRect body = as_offset(r, 0, px(-2.f * f + 2.f * press));
    if (b->disabled) as_alpha_push(0.4f);

    AsColor fg = t->text, glyph_bg = t->glyph_bg;
    bool mono = false;
    switch (b->kind) {
    case AS_BTN_PRIMARY:
        as_elevation_f(body, rad, 1.f + f * 1.4f - press);
        as__raised(body, rad, as_mix(t->accent, as_hex(0xFFFFFF), t->light ? 0 : f * 0.08f), 0, false);
        fg = t->on_accent; glyph_bg = as_alpha(t->on_accent, 0.16f); mono = true;
        break;
    case AS_BTN_DANGER:
        as_elevation_f(body, rad, 1.f + f * 1.4f - press);
        as__raised(body, rad, t->danger, 0, false);
        fg = t->on_danger; glyph_bg = as_alpha(t->on_danger, 0.16f); mono = true;
        break;
    case AS_BTN_SECONDARY:
        as__raised(body, rad, t->surface2, f - press * 0.5f, true);
        glyph_bg = t->light ? t->well : t->surface3;
        break;
    case AS_BTN_QUIET:
        if (f > 0.01f) {
            as_alpha_push(clamp01(f));
            as__raised(body, rad, t->surface2, f, true);
            as_alpha_pop();
        }
        fg = as_mix(t->text2, t->text, clamp01(f));
        glyph_bg = t->light ? t->well : t->surface3;
        break;
    }
    /* content group [lead · 8 · label], centred as one unit and snapped to a whole pixel */
    float lw = ceilf(as_txt_w(AS_T_LABEL, b->label));
    float ls = btn_lead_sz(b);
    float lead = (b->icon || btn_glyph(b)) ? ls + AS_U(1) : 0;
    float x = roundf(as_cx(body) - (lw + lead) * 0.5f), cy = as_cy(body);
    if (btn_glyph(b)) as__glyph_ex(b->glyph, x + ls * 0.5f, cy, ls, glyph_bg, fg, mono || b->kind != AS_BTN_PRIMARY);
    else if (b->icon) b->icon(x + ls * 0.5f, cy, ls, fg);
    as_txt_mid(AS_T_LABEL, b->label, as_rect(x + lead, body.y, lw + 1, body.h), fg, AS_AL_LEFT);

    as_focus_ring(body, rad, ring);
    if (b->disabled) as_alpha_pop();
    return g;
}
