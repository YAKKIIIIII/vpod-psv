/* text: Section headers and rich text (**bold** runs).
 * Needs: material. */
#include "as_ui_int.h"

void as_section(AsRect r, const char *title, const char *trailing) {
    float tw = trailing ? as_txt_w(AS_T_META, trailing) + AS_U(2) : 0;
    as_txt_mid(AS_T_HEADING, title, as_rect(r.x, r.y, r.w - tw, r.h), T->text, AS_AL_LEFT);
    if (trailing) as_txt_mid(AS_T_META, trailing, r, T->text3, AS_AL_RIGHT);
}

float as_rich(AsType ty, const char *s, float x, float y, float max_w, AsColor normal, AsColor strong) {
    const AsTypeSpec *p = as_type(ty);
    float lh = (float)p->lh, space = as_text_w(" ", p->px, p->weight);
    float off = roundf((lh - as_line_h(p->px, p->weight)) * 0.5f);
    float cx = x, cy = y;
    bool bold = false;
    char word[128];
    while (*s) {
        while (*s == ' ') s++;
        int n = 0;
        bool wbold = bold;
        while (*s && *s != ' ' && n < 127) {
            if (s[0] == '*' && s[1] == '*') { bold = !bold; s += 2; if (!n) wbold = bold; continue; }
            word[n++] = *s++;
        }
        word[n] = 0;
        if (!n) continue;
        AsWeight w = wbold ? AS_W_BOLD : p->weight;
        float ww = as_text_w(word, p->px, w);
        if (cx > x && cx + ww > x + max_w) { cx = x; cy += lh; }
        as_text(word, cx, cy + off, p->px, w, wbold ? strong : normal, AS_AL_LEFT);
        cx += ww + space;
    }
    return cy + lh - y;
}
