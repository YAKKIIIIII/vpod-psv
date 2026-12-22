/* as_gfx_gu.h - the PSP's native renderer, under as_gfx_sdl.c (internal to Astro).
 *
 * On the PSP, Astro draws straight to the GE through sceGu instead of SDL's PSP renderer: no SDL
 * command queue, no per-vertex conversion, indexed triangles as they are, sprites for images and
 * text. as_gfx_sdl.c keeps all of Astro's drawing logic and calls these few functions where it
 * would otherwise call SDL. Modelled on RetroShell's GU renderer (8888 double buffer, no depth,
 * swizzled textures, vblank-timed swaps). */
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct GuTex GuTex;
/* GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D: screen pixels, UVs in
 * texels, colour 0xAABBGGRR. */
typedef struct GuVert { float u, v; uint32_t color; float x, y, z; } GuVert;

bool asgu_init(void);
void asgu_shutdown(void);
void asgu_begin_frame(void);   /* waits for the last swap's vblank if needed, starts the list */
void asgu_end_frame(void);     /* finishes the list, waits for the GE, swaps at the next vblank */
void asgu_clear(uint32_t abgr);

/* Indexed textured triangles (every Astro shape samples the atlas; plain geometry samples a
 * white texel), and single sprites for text and images. */
void asgu_draw(const GuTex *t, const GuVert *v, int nv, const uint16_t *idx, int ni);
void asgu_sprite(const GuTex *t, float sx, float sy, float sw, float sh, float dx, float dy, float dw, float dh, uint32_t abgr);

/* Textures: RGBA 8888, or 8-bit coverage drawn as white with that alpha (text, masks). In RAM
 * and swizzled; `vram` puts a permanent texture (the mask atlas) in VRAM. Freed textures go once
 * the GE has finished the frame that may still read them. */
GuTex *asgu_tex_rgba(const uint8_t *rgba, int w, int h, int pitch);
GuTex *asgu_tex_alpha(const uint8_t *a, int w, int h, int pitch, bool vram);
bool   asgu_tex_update_rgba(GuTex *t, const uint8_t *rgba, int pitch);
void   asgu_tex_free(GuTex *t);
void   asgu_tex_smooth(GuTex *t, bool smooth);

void asgu_scissor(int x0, int y0, int x1, int y1);   /* device pixels, end exclusive */
/* Draws skipped because the display list was full this frame (it must never overflow). */
int  asgu_list_skips(void);
