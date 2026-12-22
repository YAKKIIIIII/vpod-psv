/* as_gfx.h on SDL2 (desktop, the Vita's GXM renderer) and on the PSP's GE (as_gfx_gu.c).
 *
 * Antialiasing without shaders: every filled shape gets a 1 px feather ring whose outer vertices
 * are transparent, so edges blend instead of stair-stepping. Shapes are batched into one
 * geometry call until a texture, clip change or frame end forces a flush.
 *
 * PSP (AS_PSP_SCALE): rounded fills, strokes, shadows and glows are drawn from a mask atlas baked
 * at start-up (corner coverage for every radius up to 24 px, shadow and glow falloffs), 9-sliced:
 * a rounded rect is 9 quads instead of dozens of feathered triangles. Plain geometry samples a
 * white texel of the same atlas, so everything batches into one textured draw. The desktop PSP
 * preview draws it the same way through SDL (textured geometry doesn't draw on the Vita's GXM,
 * which is why the Vita keeps the triangle path). */
#include "astro/as_gfx.h"
#include <SDL.h>
#include <SDL_ttf.h>
#ifdef __psp__
#define AS_GFX_GU 1   /* draw through the GE directly (as_gfx_gu.c), not SDL's renderer */
#include "as_gfx_gu.h"
#endif
#ifdef AS_PSP_SCALE
#define AS_MASKS 1    /* shapes from the baked mask atlas */
#endif
#include <math.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

/* stb is compiled static so its symbols never clash with an app that ships its own copy */
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#include "stb_image.h"
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
static void (*g_log_fn)(const char *line);
void as_set_log(void (*fn)(const char *line)) { g_log_fn = fn; }
static void as_logf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void as_logf(const char *fmt, ...) {
    char line[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    if (g_log_fn) g_log_fn(line); else fprintf(stderr, "%s\n", line);
}
#define LOG(...) as_logf("[astro] " __VA_ARGS__)

static SDL_Renderer *R;
static char g_root[256];

/* Device scale. Astro lays out in Vita coordinates (960 x 544) on every target; the PSP's
 * 480 x 272 panel draws them at half size. DS = device pixels per layout pixel, LP = one device
 * pixel in layout units. Feathers, snapping and stroke widths work in device pixels, so edges
 * stay crisp; text and icons rasterise at their own device sizes (see dev_font_px). */
#ifdef AS_PSP_SCALE
#define DS 0.5f
#else
#define DS 1.0f
#endif
#define LP (1.0f / DS)
float as_dev_scale(void) { return DS; }
int as_dev_px(float v) { return (int)lroundf(v * DS); }

#ifdef AS_GFX_GU
typedef GuTex Tex;
#else
typedef SDL_Texture Tex;
#endif
struct AsImage { Tex *tex; int w, h; AsColor avg; };

/* The mask atlas (AS_MASKS): 8-bit coverage, drawn as white x alpha, tinted per vertex. */
#define ATLAS_W 512
#define ATLAS_H 256
#define WHITE_U 2.f   /* a solid texel block at (0, 0): plain geometry samples it */
#define WHITE_V 2.f
static Tex *g_atlas;

/* ------------------------------------------------------------------ global alpha */
static float g_alpha_stack[16] = { 1.f };
static int g_alpha_n = 1;
static float galpha(void) { return g_alpha_stack[g_alpha_n - 1]; }
void as_alpha_push(float a) { if (g_alpha_n < 16) { g_alpha_stack[g_alpha_n] = galpha() * AS_CLAMP(a, 0.f, 1.f); g_alpha_n++; } }
void as_alpha_pop(void) { if (g_alpha_n > 1) g_alpha_n--; }

/* ------------------------------------------------------------------ batch */
#define MAX_V 16384
#define MAX_I 49152
#ifdef AS_GFX_GU
typedef GuVert Vert;
typedef uint16_t Index;   /* MAX_V fits */
#else
typedef SDL_Vertex Vert;
typedef int Index;
#endif
static Vert V[MAX_V];
static Index I[MAX_I];
static int nv, ni;

static AsGfxStats g_stats, g_stats_last;
static void flush(void) {
    if (ni) {
#ifdef AS_GFX_GU
        asgu_draw(g_atlas, V, nv, I, ni);
#else
        SDL_RenderGeometry(R, g_atlas, V, nv, I, ni);   /* g_atlas is NULL without masks */
#endif
        g_stats.geometry_calls++;
        g_stats.indices += ni;
    }
    nv = ni = 0;
}
const AsGfxStats *as_gfx_stats(void) { return &g_stats_last; }
static void reserve(int v, int i) { if (nv + v > MAX_V || ni + i > MAX_I) flush(); }

/* A vertex at layout (x, y); (u, v) is an atlas texel (only read when there is an atlas). */
static inline int vtx_uv(float x, float y, AsColor c, float u, float v) {
    Vert *p = &V[nv];
    float a = c.a * galpha();
#ifdef AS_GFX_GU
    p->x = x * DS; p->y = y * DS; p->z = 0.f;
    p->u = u; p->v = v;
    p->color = (uint32_t)(uint8_t)(a + 0.5f) << 24 | (uint32_t)c.b << 16 | (uint32_t)c.g << 8 | c.r;
#else
    p->position.x = x * DS; p->position.y = y * DS;
    p->color.r = c.r; p->color.g = c.g; p->color.b = c.b; p->color.a = (uint8_t)(a + 0.5f);
    p->tex_coord.x = g_atlas ? u / ATLAS_W : 0;
    p->tex_coord.y = g_atlas ? v / ATLAS_H : 0;
#endif
    return nv++;
}
static inline int vtx(float x, float y, AsColor c) { return vtx_uv(x, y, c, WHITE_U, WHITE_V); }
static inline void tri(int a, int b, int c) { I[ni++] = a; I[ni++] = b; I[ni++] = c; }

/* ------------------------------------------------------------------ rounded outlines */
typedef struct Paint { AsColor tl, tr, bl, br; AsRect box; } Paint;

static AsColor paint_at(const Paint *p, float x, float y) {
    if (p->tl.r == p->br.r && p->tl.g == p->br.g && p->tl.b == p->br.b && p->tl.a == p->br.a &&
        p->tr.a == p->tl.a && p->bl.a == p->tl.a && p->tr.r == p->tl.r && p->bl.r == p->tl.r)
        return p->tl;
    float u = p->box.w > 0 ? AS_CLAMP((x - p->box.x) / p->box.w, 0.f, 1.f) : 0;
    float v = p->box.h > 0 ? AS_CLAMP((y - p->box.y) / p->box.h, 0.f, 1.f) : 0;
    return as_mix(as_mix(p->tl, p->tr, u), as_mix(p->bl, p->br, u), v);
}

#ifdef AS_PSP_SCALE
/* PSP: corners are a few device pixels across and SDL converts every vertex on the CPU, so
 * arcs get about a third fewer segments (no visible facets at these sizes). */
static int segs_for(float r) { return AS_CLAMP((int)(r * DS * 0.35f) + 1, 1, 10); }
#else
static int segs_for(float r) { return AS_CLAMP((int)(r * DS * 0.55f) + 2, 2, 16); }
#endif

/* Outline of r inset by d (negative = grown) with corner radius max(rad - d, 0).
 * Always 4 * (seg + 1) points so rings at different insets can be stitched together. */
static int outline(AsRect r, float rad, float d, int seg, float *px, float *py) {
    float x = r.x + d, y = r.y + d, w = r.w - 2 * d, h = r.h - 2 * d;
    if (w < 0) { x += w * 0.5f; w = 0; }
    if (h < 0) { y += h * 0.5f; h = 0; }
    float rr = AS_CLAMP(rad - d, 0.f, AS_MIN(w, h) * 0.5f);
    const float cx[4] = { x + rr, x + w - rr, x + w - rr, x + rr };
    const float cy[4] = { y + rr, y + rr, y + h - rr, y + h - rr };
    int n = 0;
    for (int c = 0; c < 4; c++) {
        float a0 = (float)M_PI * (1.0f + 0.5f * c);
        for (int i = 0; i <= seg; i++) {
            float a = a0 + (float)M_PI * 0.5f * i / seg;
            px[n] = cx[c] + cosf(a) * rr;
            py[n] = cy[c] + sinf(a) * rr;
            n++;
        }
    }
    return n;
}

/* Emits concentric rings from outer to inner (ins[] ascending) with per-ring alpha, optionally
 * filling the innermost ring with a fan. This one routine draws fills, strokes and shadows. */
/* Shapes snap to whole pixels: with edges on pixel boundaries the 1 px feather resolves to a crisp
 * edge instead of smearing across two pixels. Tiny shapes (icon dots, joins) keep sub-pixel
 * placement because snapping would visibly change their size. */
static bool g_snap = true;
static AsRect snap(AsRect r) {
    if (!g_snap || r.w < 4 * LP || r.h < 4 * LP) return r;
    float x0 = roundf(r.x * DS) * LP, y0 = roundf(r.y * DS) * LP, x1 = roundf((r.x + r.w) * DS) * LP, y1 = roundf((r.y + r.h) * DS) * LP;
    return as_rect(x0, y0, x1 - x0, y1 - y0);
}

static void rings(AsRect r, float rad, const float *ins, const float *alpha, int n, bool fill, const Paint *p) {
    if (r.w <= 0 || r.h <= 0) return;
    r = snap(r);
    rad = AS_MIN(rad, AS_MIN(r.w, r.h) * 0.5f);
    float grow = ins[0] < 0 ? -ins[0] : 0;
    int seg = segs_for(rad + grow);
    int pts = 4 * (seg + 1);
    reserve(pts * n + 1, pts * 6 * n + pts * 3);
    float px[4 * 17], py[4 * 17];
    int base[8];
    for (int k = 0; k < n; k++) {
        outline(r, rad, ins[k], seg, px, py);
        base[k] = nv;
        for (int i = 0; i < pts; i++) vtx(px[i], py[i], as_alpha(paint_at(p, px[i], py[i]), alpha[k]));
    }
    for (int k = 0; k + 1 < n; k++)
        for (int i = 0; i < pts; i++) {
            int j = (i + 1) % pts;
            tri(base[k] + i, base[k + 1] + i, base[k + 1] + j);
            tri(base[k] + i, base[k + 1] + j, base[k] + j);
        }
    if (fill) {
        float cx = r.x + r.w * 0.5f, cy = r.y + r.h * 0.5f;
        int c = vtx(cx, cy, as_alpha(paint_at(p, cx, cy), alpha[n - 1]));
        int b = base[n - 1];
        for (int i = 0; i < pts; i++) tri(c, b + i, b + (i + 1) % pts);
    }
}

static Paint solid(AsColor c, AsRect r) { Paint p = { c, c, c, c, r }; return p; }

/* ------------------------------------------------------------------ masks (AS_MASKS)
 * Atlas layout (texels):
 *   (0, 0)    4 x 4 solid block (plain geometry)
 *   y 8       fill corners for radius r = 1..24: (r + 1)-square cells, the arc centred on the
 *             cell's (r, r); the extra row and column hold the shape's continuation (inside),
 *             so 1:1 sampling with filtering never picks up a neighbour
 *   y 40, 72  the same for rings 1 and 2 px wide (outer radius r)
 *   (0, 104)  shadow corner, 33 x 33: a smooth falloff over 32 texels; column / row 32 is the
 *             straight-edge profile, sampled stretched along the sides
 *   (64, 104) glow, 64 x 64: Astro's radial falloff */
#define MASK_R 24
#define FILL_Y 8
#define RING1_Y 40
#define RING2_Y 72
#define SHADOW_X 0
#define SHADOW_Y 104
#define SHADOW_S 32
#define GLOW_X 64
#define GLOW_Y 104
#define GLOW_S 64
#ifdef AS_MASKS
static int g_cell_x[MASK_R + 1];

/* Coverage of a corner cell at texel (x, y): kind 0 fill, 1 / 2 ring of that width. */
static float corner_cov(int kind, int r, int x, int y) {
    int in = 0;
    for (int sy = 0; sy < 4; sy++)
        for (int sx = 0; sx < 4; sx++) {
            float px = x + (sx + .5f) / 4, py = y + (sy + .5f) / 4;
            bool hit;
            if (px >= r && py >= r) hit = kind == 0;                 /* the shape's interior */
            else if (px >= r) hit = kind == 0 || py < kind;          /* along the top edge */
            else if (py >= r) hit = kind == 0 || px < kind;          /* along the left edge */
            else {
                float d = sqrtf((r - px) * (r - px) + (r - py) * (r - py));
                hit = d <= r && (kind == 0 || d >= r - kind);
            }
            in += hit;
        }
    return in / 16.f;
}

static float smooth01(float t) { t = AS_CLAMP(t, 0.f, 1.f); return t * t * (3.f - 2.f * t); }

static bool atlas_build(void) {
    uint8_t *a = calloc(ATLAS_W, ATLAS_H);
    if (!a) return false;
    for (int y = 0; y < 4; y++) memset(a + y * ATLAS_W, 255, 4);
    int x = 8;
    for (int r = 1; r <= MASK_R; r++) {
        g_cell_x[r] = x;
        static const int ys[3] = { FILL_Y, RING1_Y, RING2_Y };
        for (int k = 0; k < 3; k++)
            for (int cy = 0; cy <= r; cy++)
                for (int cx = 0; cx <= r; cx++)
                    a[(ys[k] + cy) * ATLAS_W + x + cx] = (uint8_t)lroundf(corner_cov(k, r, cx, cy) * 255.f);
        x += r + 2;
    }
    /* shadow: Astro's falloff is roughly a smoothstep across the blur, so the corner fades with the
     * distance from the cell's inner corner (32, 32), and the sides with the distance from the edge */
    for (int cy = 0; cy <= SHADOW_S; cy++)
        for (int cx = 0; cx <= SHADOW_S; cx++) {
            float px = cx + .5f, py = cy + .5f, d;
            if (cx >= SHADOW_S && cy >= SHADOW_S) d = 0;
            else if (cx >= SHADOW_S) d = SHADOW_S - py;
            else if (cy >= SHADOW_S) d = SHADOW_S - px;
            else d = sqrtf((SHADOW_S - px) * (SHADOW_S - px) + (SHADOW_S - py) * (SHADOW_S - py));
            a[(SHADOW_Y + cy) * ATLAS_W + SHADOW_X + cx] = (uint8_t)lroundf(smooth01((SHADOW_S - d) / SHADOW_S) * 255.f);
        }
    /* glow: the same rings as the geometry version (alpha 1 at the centre, .8 at 30%, .38 at 62%,
     * 0 at the edge), as a smooth radial ramp */
    for (int cy = 0; cy < GLOW_S; cy++)
        for (int cx = 0; cx < GLOW_S; cx++) {
            float dx = (cx + .5f) / (GLOW_S * .5f) - 1.f, dy = (cy + .5f) / (GLOW_S * .5f) - 1.f;
            float d = sqrtf(dx * dx + dy * dy), v;
            if (d >= 1.f) v = 0;
            else if (d >= .62f) v = .38f * (1.f - d) / .38f;
            else if (d >= .3f) v = .38f + (.8f - .38f) * (.62f - d) / .32f;
            else v = .8f + .2f * (.3f - d) / .3f;
            a[(GLOW_Y + cy) * ATLAS_W + GLOW_X + cx] = (uint8_t)lroundf(v * 255.f);
        }
#ifdef AS_GFX_GU
    g_atlas = asgu_tex_alpha(a, ATLAS_W, ATLAS_H, ATLAS_W, true);
#else
    uint8_t *rgba = malloc((size_t)ATLAS_W * ATLAS_H * 4);
    if (rgba) {
        for (int i = 0; i < ATLAS_W * ATLAS_H; i++) { rgba[i * 4] = rgba[i * 4 + 1] = rgba[i * 4 + 2] = 255; rgba[i * 4 + 3] = a[i]; }
        g_atlas = SDL_CreateTexture(R, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, ATLAS_W, ATLAS_H);
        if (g_atlas) {
            SDL_UpdateTexture(g_atlas, NULL, rgba, ATLAS_W * 4);
            SDL_SetTextureBlendMode(g_atlas, SDL_BLENDMODE_BLEND);
            SDL_SetTextureScaleMode(g_atlas, SDL_ScaleModeLinear);
        }
        free(rgba);
    }
#endif
    free(a);
    return g_atlas != NULL;
}

/* One quad between device-pixel corners, sampling atlas texels (u0, v0)-(u1, v1), coloured by
 * the paint at each corner. */
static void mquad(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, const Paint *p, float al) {
    if (x1 <= x0 || y1 <= y0) return;
    float lx0 = x0 * LP, ly0 = y0 * LP, lx1 = x1 * LP, ly1 = y1 * LP;
    int a = vtx_uv(lx0, ly0, as_alpha(paint_at(p, lx0, ly0), al), u0, v0);
    int b = vtx_uv(lx1, ly0, as_alpha(paint_at(p, lx1, ly0), al), u1, v0);
    int c = vtx_uv(lx0, ly1, as_alpha(paint_at(p, lx0, ly1), al), u0, v1);
    int d = vtx_uv(lx1, ly1, as_alpha(paint_at(p, lx1, ly1), al), u1, v1);
    tri(a, b, d); tri(a, d, c);
}
static void mquad_solid(float x0, float y0, float x1, float y1, const Paint *p, float al) {
    mquad(x0, y0, x1, y1, WHITE_U, WHITE_V, WHITE_U, WHITE_V, p, al);
}
/* The four corners of a box from an r x r cell at (cx, cy), mirrored into place. */
static void mcorners(float x0, float y0, float x1, float y1, float r, float cx, float cy, const Paint *p) {
    mquad(x0, y0, x0 + r, y0 + r, cx, cy, cx + r, cy + r, p, 1);
    mquad(x1 - r, y0, x1, y0 + r, cx + r, cy, cx, cy + r, p, 1);
    mquad(x0, y1 - r, x0 + r, y1, cx, cy + r, cx + r, cy, p, 1);
    mquad(x1 - r, y1 - r, x1, y1, cx + r, cy + r, cx, cy, p, 1);
}

/* The box in device pixels, snapped; false when it's too small for masks (tiny shapes keep
 * their sub-pixel geometry, as in rings()). */
static bool mbox(AsRect r, float *x0, float *y0, float *x1, float *y1) {
    if (!g_atlas || r.w * DS < 4 || r.h * DS < 4) return false;
    *x0 = roundf(r.x * DS); *y0 = roundf(r.y * DS);
    *x1 = roundf((r.x + r.w) * DS); *y1 = roundf((r.y + r.h) * DS);
    return *x1 - *x0 >= 2 && *y1 - *y0 >= 2;
}

static bool mask_fill(AsRect r, float rad, const Paint *p) {
    float x0, y0, x1, y1;
    if (!mbox(r, &x0, &y0, &x1, &y1)) return false;
    int rr = (int)lroundf(AS_MIN(rad * DS, AS_MIN(x1 - x0, y1 - y0) * 0.5f));
    if (rr > MASK_R) return false;
    reserve(9 * 4, 9 * 6);
    if (rr <= 0) { mquad_solid(x0, y0, x1, y1, p, 1); return true; }
    mcorners(x0, y0, x1, y1, (float)rr, (float)g_cell_x[rr], FILL_Y, p);
    mquad_solid(x0 + rr, y0, x1 - rr, y0 + rr, p, 1);       /* top band */
    mquad_solid(x0, y0 + rr, x1, y1 - rr, p, 1);            /* middle */
    mquad_solid(x0 + rr, y1 - rr, x1 - rr, y1, p, 1);       /* bottom band */
    return true;
}

static bool mask_stroke(AsRect r, float rad, int sw, const Paint *p) {
    float x0, y0, x1, y1;
    if ((sw != 1 && sw != 2) || !mbox(r, &x0, &y0, &x1, &y1)) return false;
    int rr = (int)lroundf(AS_MIN(rad * DS, AS_MIN(x1 - x0, y1 - y0) * 0.5f));
    if (rr > MASK_R) return false;
    if (rr > 0 && rr < sw) rr = sw;
    reserve(8 * 4, 8 * 6);
    if (rr > 0) mcorners(x0, y0, x1, y1, (float)rr, (float)g_cell_x[rr], sw == 1 ? RING1_Y : RING2_Y, p);
    mquad_solid(x0 + rr, y0, x1 - rr, y0 + sw, p, 1);                  /* top */
    mquad_solid(x0 + rr, y1 - sw, x1 - rr, y1, p, 1);                  /* bottom */
    mquad_solid(x0, y0 + AS_MAX(rr, sw), x0 + sw, y1 - AS_MAX(rr, sw), p, 1);   /* left */
    mquad_solid(x1 - sw, y0 + AS_MAX(rr, sw), x1, y1 - AS_MAX(rr, sw), p, 1);   /* right */
    return true;
}

/* A soft shadow: the box grown by blur, the falloff spanning 1.5 x blur inward (as the ring
 * version does), corners from the shadow cell, sides from its edge profile. */
static bool mask_shadow(AsRect r, float blur, AsColor c) {
    if (!g_atlas) return false;
    AsRect o = as_grow(r, blur);
    float x0 = o.x * DS, y0 = o.y * DS, x1 = (o.x + o.w) * DS, y1 = (o.y + o.h) * DS;
    float cs = AS_MIN(blur * 1.5f * DS, AS_MIN(x1 - x0, y1 - y0) * 0.5f);
    if (cs < 1.f) return false;
    Paint p = solid(c, o);
    const float sx = SHADOW_X, sy = SHADOW_Y, S = SHADOW_S, e = SHADOW_S + .5f;
    reserve(9 * 4, 9 * 6);
    mquad(x0, y0, x0 + cs, y0 + cs, sx, sy, sx + S, sy + S, &p, 1);
    mquad(x1 - cs, y0, x1, y0 + cs, sx + S, sy, sx, sy + S, &p, 1);
    mquad(x0, y1 - cs, x0 + cs, y1, sx, sy + S, sx + S, sy, &p, 1);
    mquad(x1 - cs, y1 - cs, x1, y1, sx + S, sy + S, sx, sy, &p, 1);
    mquad(x0 + cs, y0, x1 - cs, y0 + cs, sx + e, sy, sx + e, sy + S, &p, 1);        /* top */
    mquad(x0 + cs, y1 - cs, x1 - cs, y1, sx + e, sy + S, sx + e, sy, &p, 1);        /* bottom */
    mquad(x0, y0 + cs, x0 + cs, y1 - cs, sx, sy + e, sx + S, sy + e, &p, 1);        /* left */
    mquad(x1 - cs, y0 + cs, x1, y1 - cs, sx + S, sy + e, sx, sy + e, &p, 1);        /* right */
    mquad_solid(x0 + cs, y0 + cs, x1 - cs, y1 - cs, &p, 1);
    return true;
}
#else
static bool mask_fill(AsRect r, float rad, const Paint *p) { (void)r; (void)rad; (void)p; return false; }
static bool mask_stroke(AsRect r, float rad, int sw, const Paint *p) { (void)r; (void)rad; (void)sw; (void)p; return false; }
static bool mask_shadow(AsRect r, float blur, AsColor c) { (void)r; (void)blur; (void)c; return false; }
#endif

/* ------------------------------------------------------------------ shapes */
void as_fill_4(AsRect r, float rad, AsColor tl, AsColor tr, AsColor bl, AsColor br) {
    if (r.w <= 0 || r.h <= 0) return;
    Paint p = { tl, tr, bl, br, r };
    if (mask_fill(r, rad, &p)) return;
    if (r.w < 2 * LP || r.h < 2 * LP) {   /* too small to feather */
        static const float i0[] = { 0 }, a0[] = { 1 };
        rings(r, rad, i0, a0, 1, true, &p);
        return;
    }
    const float ins[] = { -0.5f * LP, 0.5f * LP }, al[] = { 0.f, 1.f };
    rings(r, rad, ins, al, 2, true, &p);
}
void as_fill(AsRect r, float rad, AsColor c) { as_fill_4(r, rad, c, c, c, c); }
void as_fill_v(AsRect r, float rad, AsColor top, AsColor bot) { as_fill_4(r, rad, top, top, bot, bot); }

void as_stroke(AsRect r, float rad, float w, AsColor c) {
    if (w <= 0) return;
    if (w * DS >= 0.5f) w = AS_MAX(roundf(w * DS), 1.f) * LP;   /* whole device pixels */
    Paint p = solid(c, r);
    if (w >= LP && mask_stroke(r, rad, (int)lroundf(w * DS), &p)) return;
    if (w < LP) {
        float ins[] = { -0.5f * LP, w * 0.5f, w + 0.5f * LP }, al[] = { 0.f, w * DS, 0.f };
        rings(r, rad, ins, al, 3, false, &p);
        return;
    }
    float ins[] = { -0.5f * LP, 0.5f * LP, w - 0.5f * LP, w + 0.5f * LP }, al[] = { 0.f, 1.f, 1.f, 0.f };
    rings(r, rad, ins, al, 4, false, &p);
}

void as_shadow(AsRect r, float rad, float blur, float spread, AsColor c) {
    if (c.a == 0) return;
    r = as_grow(r, spread);
    rad += spread;
    blur = AS_MAX(blur, LP);
    if (mask_shadow(r, blur, c)) return;   /* (the corner shape follows the blur, not rad) */
    float inner = AS_MIN(blur * 0.5f, AS_MIN(r.w, r.h) * 0.5f - 0.5f * LP);
    Paint p = solid(c, r);
    g_snap = false;
#ifdef AS_PSP_SCALE
    /* PSP: two steps instead of three; at half resolution the falloff spans only a few pixels */
    float ins[] = { -blur, -blur * 0.3f, inner };
    float al[] = { 0.f, 0.45f, 1.f };
    rings(r, rad + blur * 0.3f, ins, al, 3, true, &p);
#else
    /* Three-step falloff approximates a gaussian well enough at these sizes. */
    float ins[] = { -blur, -blur * 0.45f, inner * 0.2f, inner };
    float al[] = { 0.f, 0.32f, 0.78f, 1.f };
    rings(r, rad + blur * 0.3f, ins, al, 4, true, &p);
#endif
    g_snap = true;
}

void as_glow(float cx, float cy, float rx, float ry, AsColor c) {
    if (c.a == 0 || rx <= 0 || ry <= 0) return;
#ifdef AS_MASKS
    if (g_atlas) {   /* one quad over the baked radial falloff */
        Paint p = solid(c, as_rect(cx - rx, cy - ry, 2 * rx, 2 * ry));
        reserve(4, 6);
        mquad((cx - rx) * DS, (cy - ry) * DS, (cx + rx) * DS, (cy + ry) * DS, GLOW_X, GLOW_Y, GLOW_X + GLOW_S, GLOW_Y + GLOW_S, &p, 1);
        return;
    }
#endif
#ifdef AS_PSP_SCALE
    const int seg = 28;   /* soft and large: fewer sides don't show, and every vertex costs CPU */
#else
    const int seg = 48;
#endif
    reserve(seg * 3 + 1, seg * 3 + seg * 12);
    static const float k[] = { 1.f, 0.62f, 0.3f };
    static const float al[] = { 0.f, 0.38f, 0.8f };
    int base[3];
    for (int ring = 0; ring < 3; ring++) {
        base[ring] = nv;
        for (int i = 0; i < seg; i++) {
            float a = (float)M_PI * 2 * i / seg;
            vtx(cx + cosf(a) * rx * k[ring], cy + sinf(a) * ry * k[ring], as_alpha(c, al[ring]));
        }
    }
    for (int ring = 0; ring < 2; ring++)
        for (int i = 0; i < seg; i++) {
            int j = (i + 1) % seg;
            tri(base[ring] + i, base[ring + 1] + i, base[ring + 1] + j);
            tri(base[ring] + i, base[ring + 1] + j, base[ring] + j);
        }
    int ctr = vtx(cx, cy, c);
    for (int i = 0; i < seg; i++) tri(ctr, base[2] + i, base[2] + (i + 1) % seg);
}

void as_circle(float cx, float cy, float r, AsColor c) { as_fill(as_rect(cx - r, cy - r, 2 * r, 2 * r), r, c); }
void as_ring(float cx, float cy, float r, float w, AsColor c) { as_stroke(as_rect(cx - r, cy - r, 2 * r, 2 * r), r, w, c); }

void as_arc(float cx, float cy, float r, float w, float t0, float t1, AsColor c) {
    if (t1 < t0) { float t = t0; t0 = t1; t1 = t; }
    int seg = AS_CLAMP((int)((t1 - t0) * r * DS * 0.9f) + 2, 2, 96);
    reserve((seg + 1) * 4, seg * 18);
    float h = 0.5f * LP, rad[4] = { r + w * .5f + h, r + w * .5f - h, r - w * .5f + h, r - w * .5f - h };
    float al[4] = { 0, 1, 1, 0 };
    int base[4];
    for (int k = 0; k < 4; k++) {
        base[k] = nv;
        for (int i = 0; i <= seg; i++) {
            float a = (float)(2 * M_PI) * (t0 + (t1 - t0) * i / seg) - (float)M_PI * 0.5f;
            vtx(cx + cosf(a) * rad[k], cy + sinf(a) * rad[k], as_alpha(c, al[k]));
        }
    }
    for (int k = 0; k < 3; k++)
        for (int i = 0; i < seg; i++) {
            tri(base[k] + i, base[k + 1] + i, base[k + 1] + i + 1);
            tri(base[k] + i, base[k + 1] + i + 1, base[k] + i + 1);
        }
    for (int e = 0; e < 2; e++) {   /* round caps */
        float a = (float)(2 * M_PI) * (e ? t1 : t0) - (float)M_PI * 0.5f;
        as_circle(cx + cosf(a) * r, cy + sinf(a) * r, w * 0.5f, c);
    }
}

void as_line(float x0, float y0, float x1, float y1, float w, AsColor c) {
    float dx = x1 - x0, dy = y1 - y0, l = sqrtf(dx * dx + dy * dy);
    if (l < 0.001f) return;
    float nx = -dy / l, ny = dx / l;
    reserve(8, 18);
    float off[4], al[4] = { 0, 1, 1, 0 };
    float hw = AS_MAX(w * 0.5f, 0.5f * LP), a = AS_MIN(w * DS, 1.f), f = 0.5f * LP;
    off[0] = -hw - f; off[1] = -hw + f; off[2] = hw - f; off[3] = hw + f;
    if (hw < LP) { off[1] = off[2] = 0; }
    int b0 = nv;
    for (int k = 0; k < 4; k++) vtx(x0 + nx * off[k], y0 + ny * off[k], as_alpha(c, al[k] * a));
    int b1 = nv;
    for (int k = 0; k < 4; k++) vtx(x1 + nx * off[k], y1 + ny * off[k], as_alpha(c, al[k] * a));
    for (int k = 0; k < 3; k++) { tri(b0 + k, b1 + k, b1 + k + 1); tri(b0 + k, b1 + k + 1, b0 + k + 1); }
}

void as_tri(float x0, float y0, float x1, float y1, float x2, float y2, AsColor c) {
    reserve(3, 3);
    tri(vtx(x0, y0, c), vtx(x1, y1, c), vtx(x2, y2, c));
}

void as_polyline(const float *xy, int n, float w, AsColor c, bool closed) {
    if (n < 2) return;
    int segs = closed ? n : n - 1;
    for (int i = 0; i < segs; i++) {
        int j = (i + 1) % n;
        as_line(xy[i * 2], xy[i * 2 + 1], xy[j * 2], xy[j * 2 + 1], w, c);
    }
    for (int i = 0; i < n; i++) as_circle(xy[i * 2], xy[i * 2 + 1], w * 0.5f, c);   /* round joins */
}

void as_clear(AsColor c) {
    flush();
#ifdef AS_GFX_GU
    asgu_clear(0xFF000000u | (uint32_t)c.b << 16 | (uint32_t)c.g << 8 | c.r);
#else
    SDL_SetRenderDrawColor(R, c.r, c.g, c.b, 255);
    SDL_RenderClear(R);
#endif
}

/* ------------------------------------------------------------------ text */
#define MAX_PX 72
static TTF_Font *g_font[AS_W_COUNT][MAX_PX + 1];
static char g_font_path[AS_W_COUNT][320];
static float g_cap[AS_W_COUNT][MAX_PX + 1];

typedef struct TextEntry { uint32_t hash; Tex *tex; int w, h, tw, th; uint32_t used; } TextEntry;
#ifdef __psp__
/* PSP textures round up to powers of two; text is 8-bit there (a quarter of RGBA), so this many
 * lines take about 2 MB at most */
#define TEXT_CACHE 256
#else
#define TEXT_CACHE 512
#endif
static TextEntry g_text[TEXT_CACHE];
static uint32_t g_frame;

/* Freeing textures. On the Vita, SDL_DestroyTexture waits for the GPU to finish everything it
 * was given (sceGxmFinish) before freeing, so freeing one texture per new line of text or cover
 * while scrolling stalls the CPU on the GPU several times a frame. Dead textures wait here and
 * go together: the first free waits once, the rest find the GPU idle. */
#ifdef AS_GFX_GU
/* (the GE backend defers frees itself, to the frame after the GE is done with them) */
static void dead_flush(void) {}
static void tex_release(Tex *t) { asgu_tex_free(t); }
static uint32_t g_dead_since;
static int g_dead_n;
#else
#define DEAD_MAX 64
static SDL_Texture *g_dead[DEAD_MAX];
static int g_dead_n;
static uint32_t g_dead_since;
static void dead_flush(void) {
    for (int i = 0; i < g_dead_n; i++) SDL_DestroyTexture(g_dead[i]);
    g_dead_n = 0;
}
static void tex_release(SDL_Texture *t) {
    if (!t) return;
    if (g_dead_n == DEAD_MAX) dead_flush();
    if (!g_dead_n) g_dead_since = g_frame;
    g_dead[g_dead_n++] = t;
}
#endif

static uint32_t hash_str(const char *s, uint32_t seed) {
    uint32_t h = 2166136261u ^ seed;
    while (*s) { h ^= (uint8_t)*s++; h *= 16777619u; }
    return h;
}

/* Type doesn't halve on the PSP: its pixels are 1.7x bigger than the Vita's, and small text needs
 * pixels to form letters. Each Astro style maps to its PSP size (design/psp). */
static int dev_font_px(int px) {
#ifdef AS_PSP_SCALE
    switch (px) {
    case 40: return 22;   /* Display */
    case 28: return 16;   /* Title */
    case 20: return 14;   /* Heading */
    case 18: return 12;   /* Label, Body, Callout */
    case 17: return 11;   /* Meta: the floor */
    case 14: return 10;   /* Tiny */
    default: return AS_MAX(8, (int)lroundf(px * 0.6f));
    }
#else
    return px;
#endif
}

/* Each weight's font file is read into memory once and every size opens from that copy: a font
 * opened from a path keeps the file open and FreeType reads glyphs from it while drawing, which
 * on the PSP means Memory Stick reads in the middle of a frame (queued behind any other I/O). */
static void *g_font_data[AS_W_COUNT];
static size_t g_font_len[AS_W_COUNT];

/* A whole file into SDL_malloc'd memory (free with SDL_free), read in 1 MB blocks. SDL_LoadFile
 * goes through a buffered stdio stream, which newlib on the Vita refills 1 KB at a time: an 8 MB
 * font took 3.3 s that way. Unbuffered, each fread is one large read of the card. */
static void *load_file_chunked(const char *path, size_t *len, size_t chunk);
static void *load_file(const char *path, size_t *len) { return load_file_chunked(path, len, (size_t)1 << 20); }
static void *load_file_chunked(const char *path, size_t *len, size_t chunk) {
    *len = 0;
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    setvbuf(f, NULL, _IONBF, 0);
    long size = fseek(f, 0, SEEK_END) == 0 ? ftell(f) : -1;
    if (size <= 0 || fseek(f, 0, SEEK_SET) != 0) { fclose(f); return NULL; }
    uint8_t *data = SDL_malloc((size_t)size);
    size_t got = 0;
    while (data && got < (size_t)size) {
        size_t n = fread(data + got, 1, AS_MIN((size_t)size - got, chunk), f);
        if (!n) break;
        got += n;
    }
    fclose(f);
    if (!data || got != (size_t)size) { SDL_free(data); return NULL; }
    *len = got;
    return data;
}

static TTF_Font *font(int px, AsWeight w) {
    px = AS_CLAMP(dev_font_px(px), 6, MAX_PX);
    if (!g_font[w][px]) {
        if (!g_font_data[w]) g_font_data[w] = load_file(g_font_path[w], &g_font_len[w]);
        if (g_font_data[w]) g_font[w][px] = TTF_OpenFontRW(SDL_RWFromConstMem(g_font_data[w], (int)g_font_len[w]), 1, px);
        else g_font[w][px] = TTF_OpenFont(g_font_path[w], px);
        if (!g_font[w][px]) { LOG("font %s: %s", g_font_path[w], TTF_GetError()); return NULL; }
        TTF_SetFontHinting(g_font[w][px], TTF_HINTING_NORMAL);
        int minx, maxx, miny, maxy, adv;
        g_cap[w][px] = TTF_GlyphMetrics(g_font[w][px], 'H', &minx, &maxx, &miny, &maxy, &adv) == 0 ? (float)maxy : px * 0.7f;
    }
    return g_font[w][px];
}

/* ---- fallback face. Figtree is Latin only. Characters it lacks (Chinese, Japanese, Korean,
 * Cyrillic, Greek, Vietnamese ...) come from Noto Sans CJK when the app ships it
 * (astro_add_cjk_fonts in CMake): Regular for 400-500, Bold for 600-800. A weight loads the first
 * time a string needs it, so an app whose text is all Latin pays nothing.
 * Each weight is one face, read into memory once and resized per call (TTF_SetFontSize): the
 * files are 8 MB of CFF outlines, and FreeType parsing one from the card in small reads took
 * seconds on the Vita, once per text size when every size had its own face.
 * Reading a file still takes ~0.6 s on the Vita (Mixtape froze 1.4 s on its first Chinese names,
 * reading both), and reading them at launch held up the app's own start by as much (EmuStation
 * restarts after every game). So the first string that needs a weight starts a thread that reads
 * it (then the other weight); until it's in, strings that need it aren't drawn or cached, and
 * show a moment later, measured again. An app whose text is all Latin never reads them. */
/* measurement caches (as_text_w, as_text_fit); emptied when a face changes */
#define WIDTH_CACHE 4096
#define FIT_CACHE 2048
static struct { uint32_t h, h2; int w; } g_width[WIDTH_CACHE];
static struct { uint32_t h, h2; int best; } g_fit[FIT_CACHE];

static TTF_Font *g_fb[2];
static int g_fb_px[2];
static void *g_fb_data[2];
static char g_fb_path[2][320];
static bool g_fb_missing[2];
static size_t g_fb_len[2];
static uint32_t g_fb_read_ms[2];
static SDL_atomic_t g_fb_ready[2];   /* 1 once the preload thread is done with that file */
static SDL_Thread *g_fb_thread;
static uint32_t g_fb_asked;   /* when a string first needed the fallback */
static bool g_fb_waiting;     /* a string just asked for a weight that's still loading */
static int g_fb_first;        /* the weight the thread reads first */

static int fb_preload(void *arg) {
    (void)arg;
    SDL_SetThreadPriority(SDL_THREAD_PRIORITY_LOW);
    for (int i = 0; i < 2; i++) {
        int b = i ? !g_fb_first : g_fb_first;
        uint32_t t0 = SDL_GetTicks();
        /* small reads: the app's own reads (covers, its library) wait behind each one */
        g_fb_data[b] = load_file_chunked(g_fb_path[b], &g_fb_len[b], 128 * 1024);
        g_fb_read_ms[b] = SDL_GetTicks() - t0;
        SDL_AtomicSet(&g_fb_ready[b], 1);
    }
    return 0;
}

static TTF_Font *fb_font(int px, AsWeight w) {
    int b = w >= AS_W_SEMIBOLD;
    if (g_fb_missing[b]) b = 0;
    if (g_fb_missing[b]) return NULL;
    px = AS_CLAMP(dev_font_px(px), 6, MAX_PX);
    if (!g_fb[b]) {
        uint32_t t0 = SDL_GetTicks();
        if (!g_fb_thread) {
            g_fb_asked = t0;
            g_fb_first = b;
            g_fb_thread = SDL_CreateThread(fb_preload, "astro_fonts", NULL);
            if (!g_fb_thread) fb_preload(NULL);   /* no thread: read it here, as before */
        }
        if (!SDL_AtomicGet(&g_fb_ready[b])) { g_fb_waiting = true; return NULL; }
        size_t len = g_fb_len[b];
        uint32_t t1 = SDL_GetTicks();
        if (g_fb_data[b]) g_fb[b] = TTF_OpenFontRW(SDL_RWFromConstMem(g_fb_data[b], (int)len), 1, px);
        if (!g_fb[b]) {
            LOG("fallback font %s: %s", g_fb_path[b], TTF_GetError());
            SDL_free(g_fb_data[b]);
            g_fb_data[b] = NULL;
            g_fb_missing[b] = true;
            return b ? fb_font(px, AS_W_REGULAR) : NULL;
        }
        TTF_SetFontHinting(g_fb[b], TTF_HINTING_NORMAL);
        g_fb_px[b] = px;
        /* strings measured while it loaded were measured without it */
        memset(g_width, 0, sizeof g_width);
        memset(g_fit, 0, sizeof g_fit);
        LOG("fallback font %s: %u KB read in %u ms in the background, in use %u ms after first needed, opened in %u ms",
            g_fb_path[b], (unsigned)(len >> 10), (unsigned)g_fb_read_ms[b], (unsigned)(t1 - g_fb_asked),
            (unsigned)(SDL_GetTicks() - t1));
    } else if (g_fb_px[b] != px) {
        TTF_SetFontSize(g_fb[b], px);
        g_fb_px[b] = px;
    }
    return g_fb[b];
}

static uint32_t utf8_next(const char **pp) {
    const uint8_t *p = (const uint8_t *)*pp;
    uint32_t c = *p++;
    int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    if (more) c &= 0x3F >> more;
    while (more-- && (*p & 0xC0) == 0x80) c = c << 6 | (*p++ & 0x3F);
    *pp = (const char *)p;
    return c;
}

/* A string as runs of one face each: Figtree where it has the glyph, else the fallback. */
typedef struct { int start, len; TTF_Font *f; } Run;
#define MAX_RUNS 48

static int text_runs(const char *s, int px, AsWeight w, TTF_Font *prim, Run *r) {
    const char *q = s;
    while (*q && (uint8_t)*q < 0x80) q++;
    if (!*q) { r[0] = (Run){ 0, (int)(q - s), prim }; return 1; }   /* ASCII: Figtree has it all */
    TTF_Font *fb = NULL;
    bool fb_tried = false;
    int n = 0;
    for (const char *p = s; *p;) {
        const char *st = p;
        uint32_t cp = utf8_next(&p);
        TTF_Font *f = prim;
        if (cp >= 0x80 && !TTF_GlyphIsProvided32(prim, cp)) {
            if (!fb_tried) { fb = fb_font(px, w); fb_tried = true; }
            if (fb && TTF_GlyphIsProvided32(fb, cp)) f = fb;
        }
        if (n && (r[n - 1].f == f || n == MAX_RUNS)) r[n - 1].len += (int)(p - st);
        else r[n++] = (Run){ (int)(st - s), (int)(p - st), f };
    }
    return n;
}

static void run_str(char *buf, size_t cap, const char *s, const Run *r) {
    snprintf(buf, cap, "%.*s", r->len, s + r->start);
}

static int text_size(TTF_Font *prim, const char *s, int px, AsWeight w) {
    Run r[MAX_RUNS];
    int n = text_runs(s, px, w, prim, r), total = 0, tw;
    if (n == 1 && r[0].f == prim) { TTF_SizeUTF8(prim, s, &total, NULL); return total; }
    char buf[1024];
    for (int i = 0; i < n; i++) {
        run_str(buf, sizeof buf, s, &r[i]);
        if (TTF_SizeUTF8(r[i].f, buf, &tw, NULL) == 0) total += tw;
    }
    return total;
}

/* White text with coverage in alpha (ARGB8888), as TTF_RenderUTF8_Blended gives. Runs in other
 * faces sit on Figtree's baseline, inside Figtree's line box. */
static SDL_Surface *text_render(TTF_Font *prim, const char *s, int px, AsWeight w) {
    SDL_Color white = { 255, 255, 255, 255 };
    Run r[MAX_RUNS];
    int n = text_runs(s, px, w, prim, r);
    if (n == 1 && r[0].f == prim) return TTF_RenderUTF8_Blended(prim, s, white);
    SDL_Surface *part[MAX_RUNS];
    int xs[MAX_RUNS], x = 0, W = 0, asc = TTF_FontAscent(prim), H = TTF_FontHeight(prim);
    char buf[1024];
    for (int i = 0; i < n; i++) {
        run_str(buf, sizeof buf, s, &r[i]);
        int adv = 0;
        TTF_SizeUTF8(r[i].f, buf, &adv, NULL);
        part[i] = TTF_RenderUTF8_Blended(r[i].f, buf, white);
        if (part[i] && part[i]->format->format != SDL_PIXELFORMAT_ARGB8888) {
            SDL_Surface *c = SDL_ConvertSurfaceFormat(part[i], SDL_PIXELFORMAT_ARGB8888, 0);
            SDL_FreeSurface(part[i]);
            part[i] = c;
        }
        xs[i] = x;
        if (part[i]) W = AS_MAX(W, x + part[i]->w);
        x += adv;
    }
    W = AS_MAX(W, x);
    SDL_Surface *out = W > 0 ? SDL_CreateRGBSurfaceWithFormat(0, W, H, 32, SDL_PIXELFORMAT_ARGB8888) : NULL;
    for (int i = 0; i < n; i++) {
        SDL_Surface *p = part[i];
        if (!p) continue;
        if (out) {
            int dy = asc - TTF_FontAscent(r[i].f);
            for (int y = 0; y < p->h; y++) {
                int oy = y + dy;
                if (oy < 0 || oy >= H) continue;
                const uint32_t *src = (const uint32_t *)((const uint8_t *)p->pixels + (size_t)y * p->pitch);
                uint32_t *dst = (uint32_t *)((uint8_t *)out->pixels + (size_t)oy * out->pitch);
                for (int px2 = 0; px2 < p->w; px2++) {
                    int ox = xs[i] + px2;
                    if (ox >= W) break;
                    uint32_t a = src[px2] >> 24, b = dst[ox] >> 24;   /* runs can overhang: keep the max */
                    if (a > b) dst[ox] = a << 24 | 0xFFFFFFu;
                }
            }
        }
        SDL_FreeSurface(p);
    }
    return out;
}


bool as_font_load(AsWeight w, const char *path) {
    memset(g_width, 0, sizeof g_width);
    memset(g_fit, 0, sizeof g_fit);
    snprintf(g_font_path[w], sizeof(g_font_path[w]), "%s", path);
    for (int s = 0; s <= MAX_PX; s++) if (g_font[w][s]) { TTF_CloseFont(g_font[w][s]); g_font[w][s] = NULL; }
    SDL_free(g_font_data[w]);   /* after closing: the faces read from it */
    g_font_data[w] = NULL;
    return font(16, w) != NULL;
}

static TextEntry *text_entry(const char *s, int px, AsWeight w) {
    if (!s || !*s) return NULL;
    uint32_t h = hash_str(s, (uint32_t)px * 2654435761u ^ ((uint32_t)w << 27));
    int victim = 0;
    for (int i = 0; i < TEXT_CACHE; i++) {
        if (g_text[i].tex && g_text[i].hash == h) { g_text[i].used = g_frame; return &g_text[i]; }
        if (!g_text[i].tex) { victim = i; break; }
        if (g_text[i].used < g_text[victim].used) victim = i;
    }
    TTF_Font *f = font(px, w);
    if (!f) return NULL;
    g_fb_waiting = false;
    SDL_Surface *surf = text_render(f, s, px, w);
    if (surf && g_fb_waiting) { SDL_FreeSurface(surf); return NULL; }   /* its font is loading: next frame */
    if (!surf) return NULL;
    g_stats.text_renders++;
#ifdef AS_GFX_GU
    {   /* the GE: 8-bit coverage (the glyphs are white; only their alpha matters) */
        TextEntry *e = &g_text[victim];
        uint8_t *a = malloc((size_t)surf->w * surf->h);
        if (!a) { SDL_FreeSurface(surf); return NULL; }
        const SDL_PixelFormat *fmt = surf->format;
        for (int y = 0; y < surf->h; y++) {
            const uint32_t *row = (const uint32_t *)((const uint8_t *)surf->pixels + (size_t)y * surf->pitch);
            for (int x = 0; x < surf->w; x++) a[(size_t)y * surf->w + x] = (uint8_t)((row[x] & fmt->Amask) >> fmt->Ashift);
        }
        tex_release(e->tex);
        e->tex = asgu_tex_alpha(a, surf->w, surf->h, surf->w, false);
        e->w = e->tw = AS_MIN(surf->w, 512); e->h = e->th = AS_MIN(surf->h, 512);
        e->hash = h; e->used = g_frame;
        free(a);
        SDL_FreeSurface(surf);
        if (!e->tex) { e->hash = 0; return NULL; }
        return e;
    }
#else
    /* Upload as 8-bit alpha explicitly. SDL_CreateTextureFromSurface takes the renderer's first
     * format with alpha, which on the PSP is ABGR1555: 1-bit alpha turns antialiased glyphs into
     * jagged pixels. */
    SDL_Surface *rgba = SDL_ConvertSurfaceFormat(surf, SDL_PIXELFORMAT_ABGR8888, 0);
    SDL_FreeSurface(surf);
    if (!rgba) return NULL;
    TextEntry *e = &g_text[victim];
    int w2 = rgba->w, h2 = rgba->h;
    if (e->tex && e->used + 3 < g_frame && e->tw >= w2 && e->th >= h2) {
        /* the old texture is big enough and the GPU is done with it: draw into its corner, with
         * a clear row and column after the text so filtering never picks up the old line */
        int uw = AS_MIN(e->tw, w2 + 1), uh = AS_MIN(e->th, h2 + 1);
        uint8_t *pad = (uw == w2 && uh == h2) ? NULL : calloc((size_t)uw * uh, 4);
        if (pad) for (int y = 0; y < h2; y++) memcpy(pad + (size_t)y * uw * 4, (uint8_t *)rgba->pixels + (size_t)y * rgba->pitch, (size_t)w2 * 4);
        SDL_Rect r = { 0, 0, uw, uh };
        if (pad) SDL_UpdateTexture(e->tex, &r, pad, uw * 4);
        else SDL_UpdateTexture(e->tex, &r, rgba->pixels, rgba->pitch);
        free(pad);
    } else {
        tex_release(e->tex);
        e->tex = SDL_CreateTexture(R, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, w2, h2);
        e->tw = w2; e->th = h2;
        if (e->tex) {
            SDL_UpdateTexture(e->tex, NULL, rgba->pixels, rgba->pitch);
            SDL_SetTextureBlendMode(e->tex, SDL_BLENDMODE_BLEND);
        }
    }
    e->w = w2; e->h = h2; e->hash = h; e->used = g_frame;
    SDL_FreeSurface(rgba);
    if (!e->tex) { e->hash = 0; return NULL; }
    return e;
#endif
}

/* Measuring shapes the whole string, which costs about as much as drawing it, and screens
 * measure the same labels every frame. Widths are cached by (string, size, weight); a second,
 * independent hash makes a false hit practically impossible. */

static uint32_t hash2(const char *s, uint32_t seed) {   /* djb2, independent of hash_str */
    uint32_t h = 5381u + seed;
    while (*s) h = h * 33u + (uint8_t)*s++;
    return h | 1u;
}

float as_text_w(const char *s, int px, AsWeight w) {
    if (!s || !*s) return 0;
    uint32_t seed = (uint32_t)px * 2654435761u ^ ((uint32_t)w << 27);
    uint32_t h = hash_str(s, seed), h2 = hash2(s, seed);
    unsigned slot = h & (WIDTH_CACHE - 1);
    if (g_width[slot].h2 == h2 && g_width[slot].h == h) return (float)g_width[slot].w * LP;
    int tw = 0;
    TTF_Font *f = font(px, w);
    g_fb_waiting = false;
    if (f) tw = text_size(f, s, px, w);
    if (g_fb_waiting) return (float)tw * LP;   /* its font is loading: measure again once it's in */
    g_width[slot].h = h; g_width[slot].h2 = h2; g_width[slot].w = tw;
    return (float)tw * LP;
}
float as_line_h(int px, AsWeight w) { TTF_Font *f = font(px, w); return f ? (float)TTF_FontHeight(f) * LP : (float)px; }
float as_cap_h(int px, AsWeight w) { font(px, w); return g_cap[w][AS_CLAMP(dev_font_px(px), 6, MAX_PX)] * LP; }
float as_ascent(int px, AsWeight w) { TTF_Font *f = font(px, w); return f ? (float)TTF_FontAscent(f) * LP : px * 0.9f; }
float as_text_center_y(float cy, int px, AsWeight w) {
    float asc = as_ascent(px, w);
    return roundf((cy + as_cap_h(px, w) * 0.5f - asc) * DS) * LP;
}

float as_text(const char *s, float x, float y, int px, AsWeight w, AsColor c, AsAlign al) {
    float a = c.a * galpha();
    if (a < 1) return as_text_w(s, px, w);
    TextEntry *e = text_entry(s, px, w);
    if (!e) return 0;
    if (al == AS_AL_CENTER) x -= e->w * 0.5f * LP;
    else if (al == AS_AL_RIGHT) x -= e->w * LP;
    flush();
    g_stats.text_draws++;
#ifdef AS_GFX_GU
    asgu_sprite(e->tex, 0, 0, (float)e->w, (float)e->h, roundf(x * DS), roundf(y * DS), (float)e->w, (float)e->h,
              (uint32_t)(uint8_t)(a + 0.5f) << 24 | (uint32_t)c.b << 16 | (uint32_t)c.g << 8 | c.r);
#else
    SDL_SetTextureColorMod(e->tex, c.r, c.g, c.b);
    SDL_SetTextureAlphaMod(e->tex, (uint8_t)(a + 0.5f));
    SDL_FRect dst = { roundf(x * DS), roundf(y * DS), (float)e->w, (float)e->h };
    SDL_Rect src = { 0, 0, e->w, e->h };
    SDL_RenderCopyF(R, e->tex, (e->w == e->tw && e->h == e->th) ? NULL : &src, &dst);
#endif
    return (float)e->w * LP;
}

float as_text_fit(const char *s, float x, float y, float max_w, int px, AsWeight w, AsColor c, AsAlign al) {
    if (!s) return 0;
    /* where a label gets cut depends only on (string, size, weight, width): remember it */
    uint32_t seed = (uint32_t)px * 2654435761u ^ ((uint32_t)w << 27) ^ ((uint32_t)(max_w * 4.f) * 40503u);
    uint32_t fh = hash_str(s, seed), fh2 = hash2(s, seed);
    unsigned fslot = fh & (FIT_CACHE - 1);
    if (g_fit[fslot].h == fh && g_fit[fslot].h2 == fh2) {
        if (g_fit[fslot].best == -2) return as_text(s, x, y, px, w, c, al);
        if (g_fit[fslot].best < 0) return 0;
        char t[520];
        snprintf(t, sizeof(t), "%.*s\xE2\x80\xA6", g_fit[fslot].best, s);
        return as_text(t, x, y, px, w, c, al);
    }
    g_fit[fslot].h = fh; g_fit[fslot].h2 = fh2; g_fit[fslot].best = -2;
    if (as_text_w(s, px, w) <= max_w) return as_text(s, x, y, px, w, c, al);
    /* Binary search for the longest prefix that fits with an ellipsis: a handful of measurements
     * instead of one per character, which matters when a paragraph's last line is handed the
     * whole remaining text every frame. */
    char buf[512], t[520];
    snprintf(buf, sizeof(buf), "%s", s);
    int lo = 0, hi = (int)strlen(buf), best = -1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2, cut = mid;
        while (cut > 0 && (buf[cut] & 0xC0) == 0x80) cut--;   /* stay on UTF-8 boundaries */
        int e = cut;
        while (e > 0 && buf[e - 1] == ' ') e--;               /* no space before the ellipsis */
        snprintf(t, sizeof(t), "%.*s\xE2\x80\xA6", e, buf);
        if (as_text_w(t, px, w) <= max_w) { best = e; lo = mid + 1; }
        else hi = mid - 1;
    }
    g_fit[fslot].best = best;
    if (best < 0) return 0;
    snprintf(t, sizeof(t), "%.*s\xE2\x80\xA6", best, buf);
    return as_text(t, x, y, px, w, c, al);
}

/* Chinese and Japanese have no spaces between words: a line may break before or after any of
 * their characters (kana, ideographs, CJK punctuation, full-width forms, Hangul syllables). */
static bool cjk_breaks(uint32_t c) {
    return (c >= 0x2E80 && c <= 0x9FFF) || (c >= 0xAC00 && c <= 0xD7AF) || (c >= 0xF900 && c <= 0xFAFF) ||
           (c >= 0xFE30 && c <= 0xFE4F) || (c >= 0xFF00 && c <= 0xFFEF) || (c >= 0x20000 && c <= 0x2FFFF);
}

float as_text_wrap(const char *s, float x, float y, float max_w, int px, AsWeight w, AsColor c,
                   float leading, AsAlign al, int max_lines) {
    char line[512] = "", word[160], test[700];
    float lh = as_line_h(px, w) * leading, yy = y;
    int lines = 0;
    const char *p = s;
    float ax = al == AS_AL_CENTER ? x + max_w * 0.5f : al == AS_AL_RIGHT ? x + max_w : x;
    while (*p) {
        int n = 0;
        bool sp = false;
        while (*p == ' ') { p++; sp = true; }
        if (!*p) break;
        /* a word: up to the next space, or a single CJK character (they break anywhere) */
        const char *q = p;
        if (cjk_breaks(utf8_next(&q))) {
            while (p < q && n < (int)sizeof(word) - 1) word[n++] = *p++;
        } else {
            while (*p && *p != ' ') {
                q = p;
                if (cjk_breaks(utf8_next(&q)) || n + (q - p) > (int)sizeof(word) - 1) break;
                while (p < q) word[n++] = *p++;
            }
        }
        word[n] = 0;
        if (!n) { p++; continue; }
        const char *sep = *line && sp ? " " : "";
        snprintf(test, sizeof(test), "%s%s%s", line, sep, word);
        if (*line && as_text_w(test, px, w) > max_w) {
            if (max_lines > 0 && lines == max_lines - 1) {   /* last allowed line: ellipsize the rest */
                snprintf(test, sizeof(test), "%s%s%s%s", line, sep, word, p);
                as_text_fit(test, ax, yy, max_w, px, w, c, al);
                return yy + lh - y;
            }
            as_text(line, ax, yy, px, w, c, al);
            yy += lh; lines++;
            snprintf(line, sizeof(line), "%s", word);
        } else snprintf(line, sizeof(line), "%s", test);
    }
    if (*line) { as_text(line, ax, yy, px, w, c, al); yy += lh; }
    return yy - y;
}

/* ------------------------------------------------------------------ images */
static AsImage *upload(const uint8_t *px, int w, int h) {
#ifdef AS_GFX_GU
    Tex *t = asgu_tex_rgba(px, w, h, w * 4);
    if (!t) return NULL;
#else
    SDL_Texture *t = SDL_CreateTexture(R, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, w, h);
    if (!t) return NULL;
    SDL_UpdateTexture(t, NULL, px, w * 4);
    SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(t, SDL_ScaleModeLinear);
#endif
    AsImage *img = calloc(1, sizeof(*img));
    img->tex = t; img->w = w; img->h = h;
    img->avg = as_rgba_average(px, w, h);
    return img;
}

AsImage *as_image_rgba(const uint8_t *rgba, int w, int h) { return upload(rgba, w, h); }

bool as_image_update(AsImage *img, const uint8_t *rgba, int w, int h) {
    if (!img || !rgba || img->w != w || img->h != h) return false;
#ifdef AS_GFX_GU
    if (!asgu_tex_update_rgba(img->tex, rgba, w * 4)) return false;
#else
    if (SDL_UpdateTexture(img->tex, NULL, rgba, w * 4) != 0) return false;
#endif
    img->avg = as_rgba_average(rgba, w, h);
    return true;
}

/* Box-filtered resample of a crop of src into dst (dw x dh). */
static void resample(const uint8_t *src, int sw, int sh, float cx, float cy, float cw, float ch,
                     uint8_t *dst, int dw, int dh) {
    for (int y = 0; y < dh; y++) {
        float sy0 = cy + ch * y / dh, sy1 = cy + ch * (y + 1) / dh;
        for (int x = 0; x < dw; x++) {
            float sx0 = cx + cw * x / dw, sx1 = cx + cw * (x + 1) / dw;
            int x0 = (int)sx0, x1 = AS_MAX((int)ceilf(sx1), x0 + 1), y0 = (int)sy0, y1 = AS_MAX((int)ceilf(sy1), y0 + 1);
            x1 = AS_MIN(x1, sw); y1 = AS_MIN(y1, sh);
            unsigned acc[4] = { 0 }, n = 0;
            for (int yy = y0; yy < y1; yy++)
                for (int xx = x0; xx < x1; xx++) {
                    const uint8_t *p = src + (yy * sw + xx) * 4;
                    acc[0] += p[0]; acc[1] += p[1]; acc[2] += p[2]; acc[3] += p[3]; n++;
                }
            uint8_t *d = dst + (y * dw + x) * 4;
            for (int k = 0; k < 4; k++) d[k] = n ? (uint8_t)(acc[k] / n) : 0;
        }
    }
}

AsImage *as_image_load(const char *path, int max_side) {
    int w, h, comp;
    uint8_t *px = stbi_load(path, &w, &h, &comp, 4);
    if (!px) return NULL;
    AsImage *img;
    if (max_side > 0 && AS_MAX(w, h) > max_side) {
        float s = (float)max_side / AS_MAX(w, h);
        int dw = AS_MAX(1, (int)(w * s)), dh = AS_MAX(1, (int)(h * s));
        uint8_t *d = malloc((size_t)dw * dh * 4);
        resample(px, w, h, 0, 0, (float)w, (float)h, d, dw, dh);
        img = upload(d, dw, dh);
        free(d);
    } else img = upload(px, w, h);
    stbi_image_free(px);
    return img;
}

/* Shrinks a decoded image so its longest side is at most max_side; takes ownership of px. */
static uint8_t *fit_side(uint8_t *px, int w, int h, int max_side, int *ow, int *oh) {
    if (max_side > 0 && AS_MAX(w, h) > max_side) {
        float s = (float)max_side / AS_MAX(w, h);
        int dw = AS_MAX(1, (int)(w * s)), dh = AS_MAX(1, (int)(h * s));
        uint8_t *d = malloc((size_t)dw * dh * 4);
        if (d) resample(px, w, h, 0, 0, (float)w, (float)h, d, dw, dh);
        free(px);
        px = d; w = dw; h = dh;
    }
    if (px) { *ow = w; *oh = h; }
    return px;
}

#if defined(__vita__) || defined(__psp__)
#include <turbojpeg.h>
/* JPEG through libjpeg-turbo, decoded straight at 1/2, 1/4 or 1/8 size when that still covers
 * max_side: a 1500 px cover shown at 136 px skips most of the work (several times faster on
 * the Vita than decoding it whole). NULL when it isn't a JPEG turbo can read. */
static uint8_t *jpeg_scaled(const uint8_t *data, size_t len, int max_side, int *ow, int *oh) {
    if (len < 4 || data[0] != 0xFF || data[1] != 0xD8 || len > 0x7fffffff) return NULL;
    tjhandle tj = tjInitDecompress();   /* per call: art loads on several threads */
    if (!tj) return NULL;
    int w, h, sub, cs;
    if (tjDecompressHeader3(tj, data, (unsigned long)len, &w, &h, &sub, &cs) != 0 || w <= 0 || h <= 0) { tjDestroy(tj); return NULL; }
    int nf = 0;
    tjscalingfactor *sf = tjGetScalingFactors(&nf);
    int dw = w, dh = h;
    if (max_side > 0 && sf)
        for (int i = 0; i < nf; i++) {   /* the smallest scale whose longest side still covers max_side */
            if (sf[i].num > sf[i].denom) continue;
            int sw = TJSCALED(w, sf[i]), sh = TJSCALED(h, sf[i]);
            if (AS_MAX(sw, sh) >= max_side && (size_t)sw * sh < (size_t)dw * dh) { dw = sw; dh = sh; }
        }
    uint8_t *px = malloc((size_t)dw * dh * 4);
    bool ok = px && (tjDecompress2(tj, data, (unsigned long)len, px, dw, 0, dh, TJPF_RGBA, TJFLAG_FASTDCT) == 0 ||
                     tjGetErrorCode(tj) == TJERR_WARNING);
    tjDestroy(tj);
    if (!ok) { free(px); return NULL; }
    return fit_side(px, dw, dh, max_side, ow, oh);
}
#endif

uint8_t *as_rgba_load_mem(const void *data, size_t len, int max_side, int *ow, int *oh) {
    int w, h, comp;
    if (!data || len == 0 || len > 0x7fffffff) return NULL;
#if defined(__vita__) || defined(__psp__)
    uint8_t *j = jpeg_scaled((const uint8_t *)data, len, max_side, ow, oh);
    if (j) return j;
#endif
#ifdef __psp__
    /* stb decodes at full size (and a progressive JPEG needs about twice that again): on a
     * 24 MB PSP a big image would exhaust memory, so it's refused instead */
    if (!stbi_info_from_memory((const stbi_uc *)data, (int)len, &w, &h, &comp) || (long long)w * h > 1200LL * 1200) return NULL;
#endif
    uint8_t *px = stbi_load_from_memory((const stbi_uc *)data, (int)len, &w, &h, &comp, 4);
    if (!px) return NULL;
    return fit_side(px, w, h, max_side, ow, oh);   /* stb's allocator is malloc */
}

uint8_t *as_rgba_load(const char *path, int max_side, int *ow, int *oh) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    uint8_t *buf = NULL;
    long n = -1;
    if (fseek(f, 0, SEEK_END) == 0 && (n = ftell(f)) > 0 && n < 64L * 1024 * 1024 && fseek(f, 0, SEEK_SET) == 0) {
        buf = malloc((size_t)n);
        if (buf && fread(buf, 1, (size_t)n, f) != (size_t)n) { free(buf); buf = NULL; }
    }
    fclose(f);
    if (!buf) return NULL;
    uint8_t *px = as_rgba_load_mem(buf, (size_t)n, max_side, ow, oh);
    free(buf);
    return px;
}

uint8_t *as_rgba_resize(const uint8_t *px, int w, int h, int dw, int dh, bool cover) {
    if (!px || w <= 0 || h <= 0 || dw <= 0 || dh <= 0) return NULL;
    float cx = 0, cy = 0, cw = (float)w, ch = (float)h;
    if (cover) {
        float ta = (float)dw / dh, sa = (float)w / h;
        if (sa > ta) { cw = h * ta; cx = (w - cw) * 0.5f; }
        else { ch = w / ta; cy = (h - ch) * 0.5f; }
    }
    uint8_t *d = malloc((size_t)dw * dh * 4);
    if (d) resample(px, w, h, cx, cy, cw, ch, d, dw, dh);
    return d;
}

void as_image_smooth(AsImage *img, bool smooth) {
#ifdef AS_GFX_GU
    if (img && img->tex) asgu_tex_smooth(img->tex, smooth);
#else
    if (img && img->tex) SDL_SetTextureScaleMode(img->tex, smooth ? SDL_ScaleModeLinear : SDL_ScaleModeNearest);
#endif
}

void as_rgba_round_corners(uint8_t *px, int w, int h, float rad) {
    rad = AS_MIN(rad, AS_MIN(w, h) * 0.5f);
    if (rad < 0.5f) return;
    int ri = (int)ceilf(rad);
    for (int y = 0; y < ri; y++)
        for (int x = 0; x < ri; x++) {
            /* coverage of the corner arc at this pixel, 4x4 supersampled */
            int cov = 0;
            for (int sy = 0; sy < 4; sy++)
                for (int sx = 0; sx < 4; sx++) {
                    float fx = rad - (x + (sx + .5f) / 4), fy = rad - (y + (sy + .5f) / 4);
                    if (fx <= 0 || fy <= 0 || fx * fx + fy * fy <= rad * rad) cov++;
                }
            if (cov == 16) continue;
            int xs[4] = { x, w - 1 - x, x, w - 1 - x }, ys[4] = { y, y, h - 1 - y, h - 1 - y };
            for (int k = 0; k < 4; k++) {
                uint8_t *p = px + (ys[k] * w + xs[k]) * 4;
                p[3] = (uint8_t)(p[3] * cov / 16);
            }
        }
}

AsColor as_rgba_average(const uint8_t *px, int w, int h) {
    uint64_t acc[3] = { 0 }, n = 0;
    int step = AS_MAX(1, (int)sqrtf((float)w * h / 4096.f));
    for (int y = 0; y < h; y += step)
        for (int x = 0; x < w; x += step) {
            const uint8_t *p = px + (y * w + x) * 4;
            if (p[3] < 128) continue;
            acc[0] += p[0]; acc[1] += p[1]; acc[2] += p[2]; n++;
        }
    AsColor c = { 0, 0, 0, 0 };
    if (n) { c.r = (uint8_t)(acc[0] / n); c.g = (uint8_t)(acc[1] / n); c.b = (uint8_t)(acc[2] / n); c.a = 255; }
    return c;
}

AsImage *as_image_load_round(const char *path, int dw, int dh, float rad, bool cover) {
    dw = AS_MAX(1, as_dev_px((float)dw)); dh = AS_MAX(1, as_dev_px((float)dh)); rad *= DS;   /* bake at device size */
    int w, h, comp;
    uint8_t *px = stbi_load(path, &w, &h, &comp, 4);
    if (!px) return NULL;
    float cx = 0, cy = 0, cw = (float)w, ch = (float)h;
    if (cover) {   /* crop to the target aspect, centred */
        float ta = (float)dw / dh, sa = (float)w / h;
        if (sa > ta) { cw = h * ta; cx = (w - cw) * 0.5f; }
        else { ch = w / ta; cy = (h - ch) * 0.5f; }
    }
    uint8_t *d = malloc((size_t)dw * dh * 4);
    resample(px, w, h, cx, cy, cw, ch, d, dw, dh);
    stbi_image_free(px);
    as_rgba_round_corners(d, dw, dh, rad);
    AsImage *img = upload(d, dw, dh);
    free(d);
    return img;
}

void as_image_free(AsImage *img) { if (!img) return; tex_release(img->tex); free(img); }
void as_image_size(const AsImage *img, int *w, int *h) { if (w) *w = img ? img->w : 0; if (h) *h = img ? img->h : 0; }
AsColor as_image_color(const AsImage *img) { AsColor z = { 0, 0, 0, 0 }; return img ? img->avg : z; }

void as_image_tint(const AsImage *img, AsRect d, AsColor c) {
    g_stats.image_draws++;
    if (!img) return;
    flush();
#ifdef AS_GFX_GU
    asgu_sprite(img->tex, 0, 0, (float)img->w, (float)img->h, d.x * DS, d.y * DS, d.w * DS, d.h * DS,
              (uint32_t)(uint8_t)(c.a * galpha() + .5f) << 24 | (uint32_t)c.b << 16 | (uint32_t)c.g << 8 | c.r);
#else
    SDL_SetTextureColorMod(img->tex, c.r, c.g, c.b);
    SDL_SetTextureAlphaMod(img->tex, (uint8_t)(c.a * galpha() + .5f));
    SDL_FRect r = { d.x * DS, d.y * DS, d.w * DS, d.h * DS };
    SDL_RenderCopyF(R, img->tex, NULL, &r);
#endif
}
void as_image(const AsImage *img, AsRect d, float alpha) { as_image_tint(img, d, as_hexa(0xFFFFFF, alpha)); }

/* ------------------------------------------------------------------ clipping */
static SDL_Rect g_clip[16];
static int g_clip_n;
static void set_clip(const SDL_Rect *c) {
#ifdef AS_GFX_GU
    if (c) asgu_scissor(c->x, c->y, c->x + c->w, c->y + c->h);
    else asgu_scissor(0, 0, 480, 272);
#else
    SDL_RenderSetClipRect(R, c);
#endif
}
void as_clip_push(AsRect r) {
    flush();
    int cx0 = (int)floorf(r.x * DS), cy0 = (int)floorf(r.y * DS);
    SDL_Rect c = { cx0, cy0, (int)ceilf((r.x + r.w) * DS) - cx0, (int)ceilf((r.y + r.h) * DS) - cy0 };
    if (g_clip_n > 0) {
        SDL_Rect o;
        if (!SDL_IntersectRect(&c, &g_clip[g_clip_n - 1], &o)) { o.x = c.x; o.y = c.y; o.w = o.h = 0; }
        c = o;
    }
    if (g_clip_n < 16) g_clip[g_clip_n++] = c;
    set_clip(&c);
}
bool as_clip_contains(float x, float y) {
    if (!g_clip_n) return true;
    const SDL_Rect *c = &g_clip[g_clip_n - 1];
    float px = x * DS, py = y * DS;
    return px >= c->x && py >= c->y && px < c->x + c->w && py < c->y + c->h;
}
void as_clip_pop(void) {
    flush();
    if (g_clip_n > 0) g_clip_n--;
    set_clip(g_clip_n ? &g_clip[g_clip_n - 1] : NULL);
}

/* ------------------------------------------------------------------ lifecycle */
const char *as_asset(const char *rel) {
    static char buf[4][384];
    static int k;
    k = (k + 1) & 3;
    snprintf(buf[k], sizeof(buf[k]), "%s%s%s", g_root, (*g_root && g_root[strlen(g_root) - 1] != '/' && g_root[strlen(g_root) - 1] != ':') ? "/" : "", rel);
    return buf[k];
}

bool as_gfx_init(SDL_Renderer *r, const char *root) {
    R = r;
    snprintf(g_root, sizeof(g_root), "%s", root ? root : ".");
    if (TTF_Init() != 0) { LOG("TTF_Init: %s", TTF_GetError()); return false; }
    static const char *files[AS_W_COUNT] = { "Figtree-400.ttf", "Figtree-500.ttf", "Figtree-600.ttf", "Figtree-700.ttf", "Figtree-800.ttf" };
    char rel[64];
    for (int w = 0; w < AS_W_COUNT; w++) {
        snprintf(rel, sizeof(rel), "assets/fonts/%s", files[w]);
        snprintf(g_font_path[w], sizeof(g_font_path[w]), "%s", as_asset(rel));
    }
    snprintf(g_fb_path[0], sizeof(g_fb_path[0]), "%s", as_asset("assets/fonts/NotoSansCJK-Regular.otf"));
    snprintf(g_fb_path[1], sizeof(g_fb_path[1]), "%s", as_asset("assets/fonts/NotoSansCJK-Bold.otf"));
    g_fb_missing[0] = g_fb_missing[1] = false;
    SDL_AtomicSet(&g_fb_ready[0], 0); SDL_AtomicSet(&g_fb_ready[1], 0);
#ifdef AS_GFX_GU
    if (!asgu_init()) return false;
#else
    SDL_SetRenderDrawBlendMode(R, SDL_BLENDMODE_BLEND);
#endif
#ifdef AS_MASKS
    if (!atlas_build()) LOG("mask atlas: not built, shapes use geometry");
#endif
    return font(16, AS_W_REGULAR) != NULL;
}

void as_gfx_shutdown(void) {
    dead_flush();
#ifdef AS_GFX_GU
    for (int i = 0; i < TEXT_CACHE; i++) if (g_text[i].tex) asgu_tex_free(g_text[i].tex);
#else
    for (int i = 0; i < TEXT_CACHE; i++) if (g_text[i].tex) SDL_DestroyTexture(g_text[i].tex);
    if (g_atlas) SDL_DestroyTexture(g_atlas);
#endif
    g_atlas = NULL;
    memset(g_text, 0, sizeof(g_text));
    for (int w = 0; w < AS_W_COUNT; w++)
    {
        for (int s = 0; s <= MAX_PX; s++) if (g_font[w][s]) { TTF_CloseFont(g_font[w][s]); g_font[w][s] = NULL; }
        SDL_free(g_font_data[w]);
        g_font_data[w] = NULL;
    }
    if (g_fb_thread) { SDL_WaitThread(g_fb_thread, NULL); g_fb_thread = NULL; }
    for (int b = 0; b < 2; b++) {
        if (g_fb[b]) TTF_CloseFont(g_fb[b]);
        SDL_free(g_fb_data[b]);   /* after closing: the face reads from it */
        g_fb[b] = NULL; g_fb_data[b] = NULL;
    }
    TTF_Quit();
#ifdef AS_GFX_GU
    asgu_shutdown();
#endif
}

void as_gfx_begin_frame(void) {
    /* free dead textures in batches: a full batch, or any left over after half a second */
    if (g_dead_n >= 32 || (g_dead_n && g_frame - g_dead_since > 30)) dead_flush();
    g_stats_last = g_stats; memset(&g_stats, 0, sizeof g_stats); g_frame++; nv = ni = 0; g_alpha_n = 1; g_clip_n = 0;
#ifdef AS_GFX_GU
    asgu_begin_frame();
#endif
    set_clip(NULL);
}
void as_gfx_end_frame(void) {
    flush();
#ifdef AS_GFX_GU
    g_stats.list_skips = asgu_list_skips();
    asgu_end_frame();   /* finish, wait for the GE, swap at the next vblank (as_app presents nothing) */
#endif
}
SDL_Renderer *as_gfx_renderer(void) { return R; }   /* NULL on the PSP: Astro draws to the GE itself */
void as_gfx_flush(void) { flush(); }
#ifdef AS_GFX_GU
SDL_Texture *as_image_sdl(const AsImage *img) { (void)img; return NULL; }
#else
SDL_Texture *as_image_sdl(const AsImage *img) { return img ? img->tex : NULL; }
#endif

/* Reads the whole output, which on a high-DPI window is larger than 960 x 544 (reading it into a
 * screen-sized buffer overflows), then scales it down to the Vita's resolution. */
bool as_screenshot(const char *path) {
#ifdef AS_GFX_GU
    (void)path;
    return false;   /* (the screenshot harness is desktop-only; the PSP preview takes them) */
#else
    flush();
    int ow = as_dev_px(AS_SCREEN_W), oh = as_dev_px(AS_SCREEN_H);
    if (SDL_GetRendererOutputSize(R, &ow, &oh) != 0 || ow <= 0 || oh <= 0) { ow = as_dev_px(AS_SCREEN_W); oh = as_dev_px(AS_SCREEN_H); }
    uint8_t *px = malloc((size_t)ow * oh * 4);
    if (!px) return false;
    /* the logical-size viewport would clip the read; read the full output in pixels */
    SDL_Rect vp;
    float sx, sy;
    SDL_RenderGetViewport(R, &vp);
    SDL_RenderGetScale(R, &sx, &sy);
    SDL_Rect all = { 0, 0, ow, oh };
    SDL_RenderSetViewport(R, NULL);
    SDL_RenderSetScale(R, 1.f, 1.f);
    bool ok = SDL_RenderReadPixels(R, &all, SDL_PIXELFORMAT_ABGR8888, px, ow * 4) == 0;
    SDL_RenderSetScale(R, sx, sy);
    SDL_RenderSetViewport(R, &vp);
    const int w = as_dev_px(AS_SCREEN_W), h = as_dev_px(AS_SCREEN_H);
    if (ok && (ow != w || oh != h)) {
        uint8_t *d = malloc((size_t)w * h * 4);
        if (d) resample(px, ow, oh, 0, 0, (float)ow, (float)oh, d, w, h);
        free(px);
        px = d;
        ok = d != NULL;
    }
    ok = ok && stbi_write_png(path, w, h, 4, px, w * 4) != 0;
    free(px);
    return ok;
#endif
}
