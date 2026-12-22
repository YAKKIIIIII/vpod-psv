/* toast: Toasts that drop in from the top; tap to dismiss.
 * Needs: material. */
#include "as_ui_int.h"

static struct { char text[128]; AsToastKind kind; float t; } g_toast;
void as_toast_show(AsToastKind kind, const char *text) {
    snprintf(g_toast.text, sizeof(g_toast.text), "%s", text);
    g_toast.kind = kind;
    g_toast.t = 2.6f;
}
/* Toast (48): 16 · icon 24 · 8 · text · 24, dropping to 16 px below the top edge. */
void as_toast_draw(void) {
    const AsTheme *t = T;
    AsId id = as_id("fe.toast");
    g_toast.t -= as_dt();
    float show = as_spring(id, g_toast.t > 0 ? 1.f : 0.f, AS_SPRING_SOFT);
    if (show <= 0.01f || !g_toast.text[0]) return;
    AsIcon ic = g_toast.kind == AS_TOAST_SUCCESS ? as_icon_check : g_toast.kind == AS_TOAST_ERROR ? as_icon_warning : as_icon_info;
    AsColor icc = g_toast.kind == AS_TOAST_SUCCESS ? t->success : g_toast.kind == AS_TOAST_ERROR ? t->danger : t->accent_text;
    const float h = AS_U(6);
    float tw = ceilf(as_txt_w(AS_T_LABEL, g_toast.text));
    float w = as_ceil8(AS_U(2) + AS_GLYPH + AS_U(1) + tw + AS_U(3));
    AsRect r = as_rect(roundf(AS_SCREEN_W * 0.5f - w * 0.5f), px(-h + (h + AS_U(2)) * show), w, h);
    if (as_touch_item(ON(id, 0x7a), r, 0) == AS_G_TAP) g_toast.t = 0;   /* tap to dismiss */
    as_alpha_push(clamp01(show));
    as_elevation_f(r, h * .5f, 2.5f);
    as__raised(r, h * 0.5f, t->light ? t->surface1 : t->surface3, 0, false);
    ic(r.x + AS_U(2) + AS_GLYPH * 0.5f, as_cy(r), AS_GLYPH, icc);
    as_txt_mid(AS_T_LABEL, g_toast.text, as_rect(r.x + AS_U(2) + AS_GLYPH + AS_U(1), r.y, tw + 1, h), t->text, AS_AL_LEFT);
    as_alpha_pop();
}
