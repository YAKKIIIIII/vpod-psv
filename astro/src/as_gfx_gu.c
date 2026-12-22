/* as_gfx_gu.c - the PSP's native renderer (see as_gfx_gu.h). */
#ifdef __psp__
#include "as_gfx_gu.h"
#include <malloc.h>
#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <pspkernel.h>
#include <stdlib.h>
#include <string.h>

#define SCR_W 480
#define SCR_H 272
#define FB_STRIDE 512
#define FB_BYTES (FB_STRIDE * SCR_H * 4)   /* 8888: gradients and soft shadows band at 16 bpp */

/* The display list holds every vertex and index of a frame. It overflows silently on hardware
 * (corrupting whatever follows), so every allocation checks the room left first. */
#define LIST_BYTES (512 * 1024)
static uint8_t g_list[LIST_BYTES] __attribute__((aligned(64)));
static int g_skips;

static uint32_t g_clut[256] __attribute__((aligned(16)));   /* white with alpha 0..255, for T8 */

struct GuTex {
    void *px;
    int w, h, tw, th, psm, bpp;
    bool smooth, vram;
};

static const GuTex *g_bound;
static bool g_bound_smooth, g_clut_loaded, g_display_on;
static unsigned g_swap_vc = 0xFFFFFFFFu;

/* VRAM after the two framebuffers: a bump allocator for permanent textures (the mask atlas).
 * Everything else lives in RAM, where it can be freed. */
static uint8_t *g_vram;
static unsigned g_vram_used, g_vram_size;

/* Textures freed during a frame may still be read by the GE until that frame's sync. */
static GuTex **g_dead;
static int g_dead_n, g_dead_cap;

#define VTYPE (GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D)

static int pow2(int v) { int p = 1; while (p < v) p <<= 1; return p; }

static bool room(int bytes) {
    if (sceGuCheckList() + bytes + 4096 <= LIST_BYTES) return true;
    g_skips++;
    return false;
}

bool asgu_init(void) {
    for (int i = 0; i < 256; i++) g_clut[i] = ((uint32_t)i << 24) | 0x00FFFFFFu;
    sceKernelDcacheWritebackRange(g_clut, sizeof g_clut);
    g_vram = (uint8_t *)sceGeEdramGetAddr();
    g_vram_size = sceGeEdramGetSize();
    g_vram_used = 2 * FB_BYTES;

    sceGuInit();
    guSwapBuffersBehaviour(PSP_DISPLAY_SETBUF_NEXTFRAME);   /* swaps land at a vblank, never mid-scan */
    sceGuStart(GU_DIRECT, g_list);
    sceGuDrawBuffer(GU_PSM_8888, (void *)0, FB_STRIDE);
    sceGuDispBuffer(SCR_W, SCR_H, (void *)FB_BYTES, FB_STRIDE);
    sceGuOffset(2048 - SCR_W / 2, 2048 - SCR_H / 2);
    sceGuViewport(2048, 2048, SCR_W, SCR_H);
    sceGuScissor(0, 0, SCR_W, SCR_H);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDepthMask(GU_TRUE);   /* no depth buffer: painter's order */
    sceGuDisable(GU_CULL_FACE);
    sceGuShadeModel(GU_SMOOTH);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    sceGuDisable(GU_DITHER);
    sceGuEnable(GU_TEXTURE_2D);   /* every draw is textured (shapes sample the atlas) */
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    sceGuClearColor(0xFF000000u);
    sceGuClear(GU_COLOR_BUFFER_BIT);
    sceGuFinish();
    sceGuSync(0, 0);
    sceDisplayWaitVblankStart();
    return true;
}

static void dead_free(void) {
    for (int i = 0; i < g_dead_n; i++) {
        if (!g_dead[i]->vram) free(g_dead[i]->px);
        free(g_dead[i]);
    }
    g_dead_n = 0;
}

void asgu_shutdown(void) {
    sceGuDisplay(GU_FALSE);
    sceGuTerm();
    dead_free();
    free(g_dead);
    g_dead = NULL;
    g_dead_cap = 0;
}

void asgu_begin_frame(void) {
    dead_free();   /* the last frame was synced in asgu_end_frame: nothing reads these now */
    /* the last swap waits for a vblank; until then the buffer we'd draw into is on screen */
    if ((unsigned)sceDisplayGetVcount() == g_swap_vc) sceDisplayWaitVblankStart();
    sceGuStart(GU_DIRECT, g_list);
    sceGuScissor(0, 0, SCR_W, SCR_H);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    sceGuEnable(GU_TEXTURE_2D);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    g_bound = NULL;
    g_clut_loaded = false;
    g_skips = 0;
}

void asgu_end_frame(void) {
    sceGuFinish();
    sceGuSync(0, 0);
    sceGuSwapBuffers();
    g_swap_vc = (unsigned)sceDisplayGetVcount();
    if (!g_display_on) { sceGuDisplay(GU_TRUE); g_display_on = true; }
}

void asgu_clear(uint32_t abgr) {
    sceGuClearColor(abgr);
    sceGuClear(GU_COLOR_BUFFER_BIT);
}

void asgu_scissor(int x0, int y0, int x1, int y1) {
    x0 = x0 < 0 ? 0 : x0 > SCR_W ? SCR_W : x0;
    y0 = y0 < 0 ? 0 : y0 > SCR_H ? SCR_H : y0;
    x1 = x1 < x0 ? x0 : x1 > SCR_W ? SCR_W : x1;
    y1 = y1 < y0 ? y0 : y1 > SCR_H ? SCR_H : y1;
    sceGuScissor(x0, y0, x1, y1);   /* (despite its parameter names, pspsdk takes the end corner) */
}

int asgu_list_skips(void) { return g_skips; }

static void bind(const GuTex *t) {
    if (t == g_bound && t->smooth == g_bound_smooth) return;
    if (t->psm == GU_PSM_T8 && !g_clut_loaded) {
        sceGuClutMode(GU_PSM_8888, 0, 0xFF, 0);
        sceGuClutLoad(256 / 8, g_clut);
        g_clut_loaded = true;
    }
    sceGuTexMode(t->psm, 0, 0, 1);   /* swizzled */
    sceGuTexImage(0, t->tw, t->th, t->tw, t->px);
    int f = t->smooth ? GU_LINEAR : GU_NEAREST;
    sceGuTexFilter(f, f);
    sceGuTexFlush();
    g_bound = t;
    g_bound_smooth = t->smooth;
}

void asgu_draw(const GuTex *t, const GuVert *v, int nv, const uint16_t *idx, int ni) {
    if (!t || nv <= 0 || ni <= 0) return;
    int vb = nv * (int)sizeof(GuVert), ib = (ni * 2 + 15) & ~15;
    if (!room(vb + ib + 64)) return;
    GuVert *dv = (GuVert *)sceGuGetMemory(vb);
    uint16_t *di = (uint16_t *)sceGuGetMemory(ib);
    memcpy(dv, v, (size_t)vb);
    memcpy(di, idx, (size_t)ni * 2);
    /* the GE reads memory, not the CPU's cache */
    sceKernelDcacheWritebackRange(dv, (unsigned)vb);
    sceKernelDcacheWritebackRange(di, (unsigned)ib);
    bind(t);
    sceGuDrawArray(GU_TRIANGLES, VTYPE | GU_INDEX_16BIT, ni, di, dv);
}

void asgu_sprite(const GuTex *t, float sx, float sy, float sw, float sh, float dx, float dy, float dw, float dh, uint32_t abgr) {
    if (!t || !room(2 * (int)sizeof(GuVert) + 64)) return;
    GuVert *v = (GuVert *)sceGuGetMemory(2 * (int)sizeof(GuVert));
    v[0] = (GuVert){ sx, sy, abgr, dx, dy, 0.f };
    v[1] = (GuVert){ sx + sw, sy + sh, abgr, dx + dw, dy + dh, 0.f };
    sceKernelDcacheWritebackRange(v, 2 * sizeof(GuVert));
    bind(t);
    sceGuDrawArray(GU_SPRITES, VTYPE, 2, NULL, v);
}

/* The GE reads swizzled textures (16-byte x 8-row blocks) much faster than linear ones. */
static void swizzle(uint8_t *dst, const uint8_t *src, int pitch, int height) {
    int blocks = pitch / 16;
    for (int by = 0; by < height / 8; by++)
        for (int bx = 0; bx < blocks; bx++)
            for (int row = 0; row < 8; row++) {
                memcpy(dst, src + (by * 8 + row) * pitch + bx * 16, 16);
                dst += 16;
            }
}

/* Pads to the GE's power-of-two size (repeating the last row and column, so filtering never
 * reaches garbage), swizzles, and writes it back from the cache. */
static bool fill_tex(GuTex *t, const uint8_t *src, int pitch) {
    int rowb = t->w * t->bpp, tp = t->tw * t->bpp;
    size_t size = (size_t)tp * t->th;
    uint8_t *stage = calloc(1, size);
    if (!stage) return false;
    for (int y = 0; y < t->h; y++) {
        uint8_t *d = stage + (size_t)y * tp;
        memcpy(d, src + (size_t)y * pitch, (size_t)rowb);
        if (t->w < t->tw) memcpy(d + rowb, d + rowb - t->bpp, (size_t)t->bpp);
    }
    if (t->h < t->th) memcpy(stage + (size_t)t->h * tp, stage + (size_t)(t->h - 1) * tp, (size_t)tp);
    swizzle(t->px, stage, tp, t->th);
    free(stage);
    sceKernelDcacheWritebackRange(t->px, (unsigned)size);
    return true;
}

static GuTex *make(const uint8_t *src, int w, int h, int pitch, int psm, int bpp, bool vram) {
    if (!src || w <= 0 || h <= 0) return NULL;
    if (w > 512) w = 512;   /* the GE's limit: wider text is cropped */
    if (h > 512) h = 512;
    GuTex *t = calloc(1, sizeof *t);
    if (!t) return NULL;
    t->w = w; t->h = h; t->psm = psm; t->bpp = bpp; t->smooth = true;
    t->tw = pow2(w); t->th = pow2(h);
    if (t->tw * bpp < 16) t->tw = 16 / bpp;   /* swizzle blocks are 16 bytes x 8 rows */
    if (t->th < 8) t->th = 8;
    size_t size = (size_t)t->tw * bpp * t->th;
    if (vram && g_vram_used + size <= g_vram_size) {
        t->px = g_vram + g_vram_used;
        g_vram_used += (unsigned)((size + 15) & ~(size_t)15);
        t->vram = true;
    } else t->px = memalign(16, size);
    if (!t->px || !fill_tex(t, src, pitch)) {
        if (!t->vram) free(t->px);
        free(t);
        return NULL;
    }
    return t;
}

GuTex *asgu_tex_rgba(const uint8_t *rgba, int w, int h, int pitch) { return make(rgba, w, h, pitch, GU_PSM_8888, 4, false); }
GuTex *asgu_tex_alpha(const uint8_t *a, int w, int h, int pitch, bool vram) { return make(a, w, h, pitch, GU_PSM_T8, 1, vram); }

bool asgu_tex_update_rgba(GuTex *t, const uint8_t *rgba, int pitch) {
    if (!t || t->psm != GU_PSM_8888) return false;
    if (t == g_bound) g_bound = NULL;   /* rebind so the GE drops its texture cache */
    return fill_tex(t, rgba, pitch);
}

void asgu_tex_free(GuTex *t) {
    if (!t) return;
    if (g_dead_n == g_dead_cap) {
        int cap = g_dead_cap ? g_dead_cap * 2 : 64;
        GuTex **d = realloc(g_dead, sizeof *d * (size_t)cap);
        if (!d) return;   /* leak rather than free something the GE may still read */
        g_dead = d;
        g_dead_cap = cap;
    }
    g_dead[g_dead_n++] = t;
    if (t == g_bound) g_bound = NULL;
}

void asgu_tex_smooth(GuTex *t, bool smooth) { if (t) t->smooth = smooth; }
#endif
