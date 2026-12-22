/* art: Cover art, with a generated placeholder (monogram + emblem) when there is no image.
 * Needs: material. */
#include "as_ui_int.h"

static const uint32_t PLACEHOLDER[] = {   /* deep, dusty tones: never neon, never pastel */
    0x5D3B78, 0x2F6B70, 0x30518A, 0x546D3B, 0x8C4D3D, 0x8B3F63, 0x8D6B2F, 0x46526D, 0x6B4A8F, 0x3D6E5A,
};

AsColor as_art_color(const AsArt *a) {
    if (a->image) { AsColor c = as_image_color(a->image); if (c.a) return c; }
    if (a->quiet) return as_hexa(0x000000, 0);   /* still loading: no colour to lend */
    if (a->tint.a) return a->tint;
    return as_hex(PLACEHOLDER[as_id(a->title ? a->title : "") % AS_LEN(PLACEHOLDER)]);
}

static void monogram(const char *title, char *out) {
    int n = 0;
    bool start = true;
    for (const char *p = title; *p && n < 2; p++) {
        if (*p == ' ' || *p == '-' || *p == ':') { start = true; continue; }
        if (start && ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9'))) {
            out[n++] = (*p >= 'a' && *p <= 'z') ? (char)(*p - 32) : *p;
        }
        start = false;
    }
    out[n] = 0;
}

/* Placeholder art: padding and emblem size step with the art's size on the 8 px grid
 * (padding 8 / 16 / 24 / 32, emblem 16 / 24 / 32). */
/* Images keep their shape: one that doesn't match r is fitted inside it, centred across and
 * resting on the bottom edge (box art stands on the shelf). Never stretched. */
AsRect as_art_rect(AsRect r, const AsArt *a) {
    if (!a->image) return r;
    int iw, ih;
    as_image_size(a->image, &iw, &ih);
    if (iw <= 0 || ih <= 0) return r;
    float ia = (float)iw / ih, ra = r.w / AS_MAX(r.h, 1.f);
    if (fabsf(ia / ra - 1.f) < 0.02f) return r;
    if (ia < ra) { float w = roundf(r.h * ia); return as_rect(roundf(r.x + (r.w - w) * 0.5f), r.y, w, r.h); }
    float h = roundf(r.w / ia);
    return as_rect(r.x, as_bottom(r) - h, r.w, h);
}

/* Progress line: a 4 px track inset 8 px from the art's foot, on a soft shade so it reads over any
 * image; the played part in the accent. */
static void progress_line(AsRect r, float p) {
    AsRect tr = as_rect(r.x + AS_U(1), as_bottom(r) - AS_U(1) - AS_HALF, r.w - AS_U(2), AS_HALF);
    as_fill(as_grow(tr, 2), AS_HALF, as_hexa(0x000000, 0.35f));
    as_fill(tr, 2, as_hexa(0xFFFFFF, 0.35f));
    as_fill(as_rect(tr.x, tr.y, roundf(AS_MAX(tr.h, tr.w * AS_MIN(p, 1.f))), tr.h), 2, T->accent);
}

static void art_body(AsRect r, float rad, const AsArt *a);

void as_art(AsRect r, float rad, const AsArt *a) {
    art_body(r, rad, a);
    if (a->progress > 0) progress_line(as_art_rect(r, a), a->progress);
}

static void placeholder(AsRect r, float rad, const AsArt *a);

static void art_body(AsRect r, float rad, const AsArt *a) {
    if (a->image) {
        float k = AS_CLAMP(a->fade_in, 0.f, 1.f);
        if (k > 0) placeholder(r, rad, a);
        as_image(a->image, as_art_rect(r, a), 1.f - k);
        return;
    }
    placeholder(r, rad, a);
}

static void placeholder(AsRect r, float rad, const AsArt *a) {
    if (a->quiet) {
        as_fill(r, rad, T->surface2);
        float em = r.w < 128 ? AS_U(2) : r.w < 224 ? AS_U(3) : AS_U(4);
        if (a->mark) a->mark(roundf(as_cx(r)), roundf(as_cy(r)), em, T->text3);
        return;
    }
    AsColor base = as_art_color(a);
    AsColor tl = as_mix(base, as_hex(0xFFFFFF), 0.16f), br = as_mix(base, as_hex(0x000000), 0.32f);
    /* lit from the top-left, where the lamp catches the sleeve */
    as_fill_4(r, rad, as_mix(tl, as_hex(0xFFFFFF), 0.06f), as_mix(tl, br, 0.4f), as_mix(tl, br, 0.62f), br);
    float pad = AS_CLAMP(roundf(r.w / 10.f / AS_GRID) * AS_GRID, AS_U(1), AS_U(4));
    float em = r.w < 128 ? AS_U(2) : r.w < 224 ? AS_U(3) : AS_U(4);
    char mono[4];
    monogram(a->title ? a->title : "", mono);
    AsColor ink = as_mix(base, as_hex(0xFFFFFF), 0.86f);
    if (*mono) {
        int tpx = 2 * (int)roundf(AS_CLAMP(r.h * 0.40f, 14.f, 72.f) * 0.5f);
        /* baseline sits `pad` above the bottom edge */
        float y = roundf(as_bottom(r) - pad - as_ascent(tpx, AS_W_SEMIBOLD));
        as_text(mono, roundf(r.x + pad - tpx * 0.04f), y, tpx, AS_W_SEMIBOLD, ink, AS_AL_LEFT);
    }
    if (a->mark) a->mark(as_right(r) - pad - em * 0.5f, r.y + pad + em * 0.5f, em, as_alpha(ink, 0.75f));
}
