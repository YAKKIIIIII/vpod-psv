/* glyph: PlayStation button glyphs: face buttons, D-pad, shoulders, Start / Select.
 * Needs: material. */
#include "as_ui_int.h"

static const uint32_t FACE_COLORS[] = { [AS_CROSS] = 0x9DB8FF, [AS_CIRCLE] = 0xFF9E9E, [AS_SQUARE] = 0xF2AAE6, [AS_TRIANGLE] = 0x72DBB8 };

static const char *shoulder_label(AsButton b) {
    switch (b) {
    case AS_L: return "L"; case AS_R: return "R"; case AS_L2: return "L2"; case AS_R2: return "R2";
    case AS_START: return "START"; case AS_SELECT: return "SELECT"; case AS_L3: return "L3"; case AS_R3: return "R3";
    default: return "?";
    }
}
static int shoulder_px(AsButton b, float d) { return 2 * (int)roundf(d * (strlen(shoulder_label(b)) > 2 ? 0.21f : 0.25f)); }

/* Face and D-pad glyphs are discs of d; shoulder glyphs are d + 8 wide (wider for START / SELECT,
 * rounded up to the grid). */
float as_glyph_w(AsButton b, float d) {
    b = as_resolve(b);
    if (b <= AS_TRIANGLE) return d;
    return AS_MAX(d + AS_U(1), as_ceil8(as_text_w(shoulder_label(b), shoulder_px(b, d), AS_W_BOLD) + AS_U(2)));
}

void as__glyph_ex(AsButton b, float cx, float cy, float d, AsColor bg, AsColor fg, bool mono) {
    b = as_resolve(b);
    float r = d * 0.5f;
    if (b >= AS_CROSS && b <= AS_TRIANGLE) {
        as_circle(cx, cy, r, bg);
        AsColor c = mono ? fg : as_hex(FACE_COLORS[b]);
        float k = roundf(r * 0.40f), w = AS_MAX(2.f, roundf(d * 0.09f));
        if (b == AS_CROSS) {
            as_line(cx - k, cy - k, cx + k, cy + k, w, c);
            as_line(cx - k, cy + k, cx + k, cy - k, w, c);
            as_circle(cx - k, cy - k, w * .5f, c); as_circle(cx + k, cy + k, w * .5f, c);
            as_circle(cx - k, cy + k, w * .5f, c); as_circle(cx + k, cy - k, w * .5f, c);
        } else if (b == AS_CIRCLE) {
            as_ring(cx, cy, k + w * 0.5f, w, c);
        } else if (b == AS_SQUARE) {
            float q = k;
            as_stroke(as_rect(cx - q, cy - q, q * 2, q * 2), 1.f, w, c);
        } else {
            /* equilateral triangle centred on its centroid, not its box */
            float h = k * 2.f, half = h / 1.732f, y0 = cy - h * 2.f / 3.f + 0.5f, y1 = cy + h / 3.f + 0.5f;
            float p[6] = { cx, y0, cx + half, y1, cx - half, y1 };
            as_polyline(p, 3, w, c, true);
        }
        return;
    }
    if (b <= AS_RIGHT) {
        as_circle(cx, cy, r, bg);
        AsIcon ic = b == AS_UP ? as_icon_chevron_up : b == AS_DOWN ? as_icon_chevron_down : b == AS_LEFT ? as_icon_chevron_left : as_icon_chevron_right;
        ic(cx, cy, d * 2.f / 3.f, fg);   /* 16 px in a 24 px disc */
        return;
    }
    float w = as_glyph_w(b, d);
    int tpx = shoulder_px(b, d);
    as_fill(as_rect(cx - w * 0.5f, cy - r, w, d), AS_R_SM, bg);
    as_text(shoulder_label(b), cx, as_text_center_y(cy, tpx, AS_W_BOLD), tpx, AS_W_BOLD, fg, AS_AL_CENTER);
}

void as_glyph(AsButton b, float cx, float cy, float d) { as__glyph_ex(b, cx, cy, d, T->glyph_bg, T->glyph_fg, false); }
