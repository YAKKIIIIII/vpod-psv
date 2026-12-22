/* list: Rows and grouped lists (settings-style cards) with chevron, toggle, check, value and
 * cycle accessories.
 * Needs: toggle. */
#include "as_ui_int.h"

/* Row anatomy: the card has 16 px padding. The focused row lifts as a keycap inset 4 px from the
 * row (so 48 tall in a 56 row); content sits 16 px from the card edge:
 *   16 · icon 24 · 16 · label ............ value · 16
 * so labels align at 56 px with an icon and 16 px without, and hairlines start where labels do. */
#define ROW_KEY_INSET AS_HALF
#define ROW_PAD AS_U(2)
#define ROW_ICON AS_GLYPH
static float row_h(const AsRowSpec *r) { return r->detail ? AS_H_ROW_DETAIL : AS_H_ROW; }
float as_group_h(const AsRowSpec *rows, int n) {
    float h = 0;
    for (int i = 0; i < n; i++) h += row_h(&rows[i]);
    return h + 2 * AS_HALF;
}

AsGesture as_row(AsId id, AsRect r, const AsRowSpec *row, bool focused) {
    const AsTheme *t = T;
    if (row->disabled) focused = false;
    AsGesture g = row->disabled ? AS_G_NONE : as_touch_item(id, r, 0);
    float f = as_focus_anim(id, focused), ring = as__ring_anim(id, focused);
    float press = row->disabled ? 0.f : as__press_anim(id, focused);
    float k = AS_MAX(f, press * 0.8f);   /* a pressed row shows its keycap, sitting down */
    AsRect hl = as_offset(as_inset(r, ROW_KEY_INSET), 0, px(-2.f * f + 1.f * press));
    if (k > 0.01f) {   /* the focused row lifts out of the card as its own keycap */
        as_alpha_push(clamp01(k * 1.5f));
        as__raised(hl, AS_R_MD, t->light ? t->surface1 : t->surface2, k, f > 0.5f);
        as_alpha_pop();
    }
    if (row->disabled) as_alpha_push(0.4f);
    AsRect c = as_inset_xy(as_rect(r.x, hl.y, r.w, hl.h), ROW_PAD, 0);
    float cy = roundf(as_cy(c));
    AsColor lc = row->danger ? t->danger : row->selected ? t->accent_text : t->text;
    if (row->icon) {
        float iw = row->icon_w > 0 ? row->icon_w : ROW_ICON;
        AsRect ic = as_cut_left(&c, iw);
        row->icon(as_cx(ic), cy, iw, row->danger ? t->danger : row->selected ? t->accent_text : as_mix(t->text2, t->text, clamp01(f)));
        as_cut_left(&c, AS_U(2));
    }
    /* accessory (right edge, 16 px gap before it) */
    switch (row->acc) {
    case AS_ACC_CHEVRON: {
        AsRect a = as_cut_right(&c, ROW_ICON);
        as_icon_chevron_right(as_cx(a), cy, 20, t->text3);
        as_cut_right(&c, AS_U(2));
        break;
    }
    case AS_ACC_ICON: {
        AsRect a = as_cut_right(&c, ROW_ICON);
        if (row->acc_icon) row->acc_icon(as_cx(a), cy, 20, t->accent_text);
        as_cut_right(&c, AS_U(2));
        break;
    }
    case AS_ACC_TOGGLE:
        as__toggle_draw(ON(id, 0x76), as_right(c), cy, row->on);   /* the row owns the tap */
        as_cut_right(&c, AS_TOGGLE_W + AS_U(2));
        break;
    case AS_ACC_CHECK: {
        AsRect a = as_cut_right(&c, ROW_ICON);
        float k = as_spring(ON(id, 0xC4), row->on ? 1.f : 0.f, AS_SPRING_SNAP);
        if (k > 0.01f) as_icon_check(as_cx(a), cy, 20, as_alpha(t->accent_text, k));
        as_cut_right(&c, AS_U(2));
        break;
    }
    case AS_ACC_VALUE:
    case AS_ACC_CYCLE: {
        if (!row->value) break;
        float vw = ceilf(as_txt_w(AS_T_BODY, row->value));
        AsColor vc = as_mix(t->text2, t->text, clamp01(f));
        if (row->acc == AS_ACC_CYCLE) {
            /* ‹ value ›: 16 px chevrons in 24 px boxes, 4 px from the value */
            float k = clamp01(f);
            AsColor ac = as_alpha(t->text3, 0.35f + 0.65f * k);
            AsRect ra = as_cut_right(&c, ROW_ICON);
            as_icon_chevron_right(as_cx(ra), cy, 16, ac);
            as_cut_right(&c, AS_HALF);
            AsRect va = as_cut_right(&c, vw);
            as_txt_mid(AS_T_BODY, row->value, va, vc, AS_AL_LEFT);
            as_cut_right(&c, AS_HALF);
            AsRect la = as_cut_right(&c, ROW_ICON);
            as_icon_chevron_left(as_cx(la), cy, 16, ac);
        } else {
            AsRect va = as_cut_right(&c, AS_MIN(vw, c.w * 0.55f));
            as_txt_mid(AS_T_BODY, row->value, va, vc, AS_AL_RIGHT);
        }
        as_cut_right(&c, AS_U(2));
        break;
    }
    default: break;
    }
    /* label (+ detail): 24 + 20 line boxes, centred as a pair */
    const AsTypeSpec *lt = as_type(AS_T_LABEL);
    if (row->detail) {
        float y = cy - (as_txt_h(AS_T_LABEL) + as_txt_h(AS_T_META)) * 0.5f;
        as_txt_fit(AS_T_LABEL, row->label, c.x, y, c.w, lc, AS_AL_LEFT);
        as_txt_fit(AS_T_META, row->detail, c.x, y + as_txt_h(AS_T_LABEL), c.w, t->text2, AS_AL_LEFT);
    } else {
        float lw = as_text_fit(row->label, c.x, as_text_center_y(cy, lt->px, lt->weight), c.w - AS_U(2), lt->px, lt->weight, lc, AS_AL_LEFT);
        /* selected: 8 px accent dot, 8 px after the label */
        if (row->selected && row->acc != AS_ACC_CHECK) as_circle(roundf(c.x + lw) + AS_U(1) + AS_HALF, cy, AS_HALF, t->accent);
    }
    if (row->disabled) as_alpha_pop();
    as_focus_ring(hl, AS_R_MD, ring);
    return g;
}

float as_group(AsId id, float x, float y, float w, const AsRowSpec *rows, int n, int focused, AsHit *hit) {
    if (hit) { hit->index = -1; hit->gesture = AS_G_NONE; }
    x = roundf(x); y = roundf(y);
    float h = as_group_h(rows, n);
    as_card(as_rect(x, y, w, h));
    float yy = y + AS_HALF;
    int lit = as_touch_mode() ? -1 : focused;   /* touch: no lifted row, so every hairline shows */
    for (int i = 0; i < n; i++) {   /* hairlines first so the focused keycap covers its neighbours' */
        float rh = row_h(&rows[i]);
        if (i > 0 && i != lit && i - 1 != lit) {
            float ix = rows[i].icon ? ROW_PAD + ROW_ICON + AS_U(2) : ROW_PAD;
            as_divider(x + ix, yy, w - ix - ROW_PAD);
        }
        yy += rh;
    }
    yy = y + AS_HALF;
    float fy = 0;
    for (int i = 0; i < n; i++) {
        float rh = row_h(&rows[i]);
        if (i == focused) fy = yy;
        else {
            AsGesture g = as_row(as_idx(id, i), as_rect(x, yy, w, rh), &rows[i], false);
            if (g && hit) { hit->index = i; hit->gesture = g; }
        }
        yy += rh;
    }
    if (focused >= 0 && focused < n) {
        AsGesture g = as_row(as_idx(id, focused), as_rect(x, fy, w, row_h(&rows[focused])), &rows[focused], true);
        if (g && hit) { hit->index = focused; hit->gesture = g; }
    }
    return h;
}
