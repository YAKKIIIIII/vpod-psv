/* dialog: Confirm dialog; destructive dialogs default to Cancel.
 * Needs: sheet, button. */
#include "as_ui_int.h"

/* Dialog (512 wide): [48 warning disc · 16] title 36 · 8 · body (24 lines) · 32 · buttons 48. */
int as_dialog(AsId id, const AsDialog *d, float open) {
    const AsTheme *t = T;
    if (open <= 0.001f) return -1;
    int result = -1;
    as_scrim(open);
    /* the scrim swallows touches meant for the screen beneath; tapping it cancels */
    if (as_touch_block(ON(id, 0x5c), as_screen()) == AS_G_TAP && open > 0.9f) result = 0;
    as_alpha_push(open);
    const float w = AS_U(64), pad = AS_U(4), disc = AS_U(6);
    float bw = w - 2 * pad;
    float body_h = d->body ? as_txt_wrap(AS_T_CALLOUT, d->body, 0, 0, bw, as_hexa(0, 0), AS_AL_LEFT, 0) : 0;
    float icon_h = d->destructive ? disc + AS_U(2) : 0;
    float h = 2 * pad + icon_h + as_txt_h(AS_T_TITLE) + AS_U(1) + body_h + AS_U(4) + AS_H_BUTTON;
    AsRect box = as_center(as_screen(), w, as_ceil8(h));
    box.x = roundf(box.x); box.y = roundf(box.y);
    AsRect c = as_sheet(box, open, true);
    float y = c.y;
    if (d->destructive) {
        as_circle(c.x + disc * 0.5f, y + disc * 0.5f, disc * 0.5f, as_alpha(t->danger, 0.16f));
        as_icon_warning(c.x + disc * 0.5f, y + disc * 0.5f, AS_GLYPH, t->danger);
        y += icon_h;
    }
    as_txt_fit(AS_T_TITLE, d->title, c.x, y, c.w, t->text, AS_AL_LEFT);
    y += as_txt_h(AS_T_TITLE) + AS_U(1);
    if (d->body) as_txt_wrap(AS_T_CALLOUT, d->body, c.x, y, c.w, t->text2, AS_AL_LEFT, 0);
    AsRect row = as_rect(c.x, as_bottom(c) - AS_H_BUTTON, c.w, AS_H_BUTTON);
    AsButtonSpec ok = { d->confirm, NULL, AS_CONFIRM, d->destructive ? AS_BTN_DANGER : AS_BTN_PRIMARY, false, false };
    AsButtonSpec no = { d->cancel, NULL, AS_NO_BTN, AS_BTN_SECONDARY, false, false };
    AsRect okr = as_cut_right(&row, as_button_w(&ok));
    as_cut_right(&row, AS_U(2));
    AsRect nor = as_cut_right(&row, as_button_w(&no));
    if (as_button(as_idx(id, 0), nor, &no, d->focus == 0) == AS_G_TAP) result = 0;
    if (as_button(as_idx(id, 1), okr, &ok, d->focus == 1) == AS_G_TAP) result = 1;
    as_alpha_pop();
    return result;
}
