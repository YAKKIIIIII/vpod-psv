/* as_gfx.h - Astro's drawing layer: the only part of the library that talks to a renderer.
 *
 * The shipped backend is SDL2 (GXM on the Vita); the PSP draws straight to its GE (as_gfx_gu.c),
 * with shapes 9-sliced from a mask atlas baked at start-up. It only uses paths that are verified on the
 * Vita's GXM backend: untextured SDL_RenderGeometry triangles, plain texture copies and colour
 * modulation. Textured geometry does NOT draw on GXM, which is why images are rounded by baking
 * the corners into the pixels (as_image_bake_round) instead of masking at draw time.
 *
 * Untextured shapes are batched: consecutive shapes go out in one draw call and the batch is
 * flushed only when a texture is drawn, the clip changes, or the frame ends. Keep shapes and
 * text interleaved sensibly (all card backgrounds, then all labels) when a screen gets heavy. */
#pragma once
#include "as_core.h"

typedef enum { AS_W_REGULAR, AS_W_MEDIUM, AS_W_SEMIBOLD, AS_W_BOLD, AS_W_HEAVY, AS_W_COUNT } AsWeight;
typedef enum { AS_AL_LEFT, AS_AL_CENTER, AS_AL_RIGHT } AsAlign;

typedef struct AsImage AsImage;   /* opaque GPU texture */

/* ---- lifecycle (as_app.h calls these for you) ---- */
typedef struct SDL_Renderer SDL_Renderer;
/* Where Astro's diagnostic lines go (font loads, failures): stderr unless set. Set it before
 * as_app_init to see them on a console, in the app's own log. */
void as_set_log(void (*fn)(const char *line));
bool as_gfx_init(SDL_Renderer *r, const char *asset_root);
void as_gfx_shutdown(void);
void as_gfx_begin_frame(void);
void as_gfx_end_frame(void);      /* flushes; call before SDL_RenderPresent */
SDL_Renderer *as_gfx_renderer(void);
/* Draws any batched shapes now. Call before drawing with the SDL_Renderer yourself (e.g. a video
 * texture) so your draw lands in the right order relative to Astro's shapes. */
void as_gfx_flush(void);
/* The SDL texture behind an image, for apps that draw parts of it with SDL themselves. */
typedef struct SDL_Texture SDL_Texture;
SDL_Texture *as_image_sdl(const AsImage *img);
/* Device scale: Astro lays out in 960 x 544 Vita coordinates on every target. as_dev_scale() is
 * device pixels per layout pixel (1 on the Vita and desktop, 0.5 on the PSP); as_dev_px() turns a
 * layout size into device pixels, for art baked at its final size and drawn into a layout rect. */
float as_dev_scale(void);
int   as_dev_px(float v);
/* What the last frame drew: geometry calls and the indices (3 per triangle) they carried, text
 * blits, and text rasterised from scratch (a cache miss). For profiling slow targets. */
/* list_skips: PSP only, draws dropped because the GE's display list was full (should stay 0). */
typedef struct AsGfxStats { int geometry_calls, indices, text_draws, text_renders, image_draws, list_skips; } AsGfxStats;
const AsGfxStats *as_gfx_stats(void);
/* Path of an asset under the root passed to as_gfx_init (app0: on the Vita). */
const char *as_asset(const char *rel);

/* ---- shapes ---- */
void as_clear(AsColor c);
void as_fill(AsRect r, float radius, AsColor c);
/* Vertical gradient (top -> bottom). */
void as_fill_v(AsRect r, float radius, AsColor top, AsColor bottom);
/* Four corner colours: top-left, top-right, bottom-left, bottom-right. */
void as_fill_4(AsRect r, float radius, AsColor tl, AsColor tr, AsColor bl, AsColor br);
/* Stroke drawn inside the rect's edge. */
void as_stroke(AsRect r, float radius, float width, AsColor c);
/* Soft shadow cast by a rounded rect: blur is the falloff distance, spread grows the core. */
void as_shadow(AsRect r, float radius, float blur, float spread, AsColor c);
/* Radial-ish glow: an ellipse fading from c at the centre to transparent at the edge. */
void as_glow(float cx, float cy, float rx, float ry, AsColor c);
void as_circle(float cx, float cy, float r, AsColor c);
void as_ring(float cx, float cy, float r, float width, AsColor c);
/* Arc of a ring, angles in turns (0 = 12 o'clock, clockwise; 1 = full circle). */
void as_arc(float cx, float cy, float r, float width, float t0, float t1, AsColor c);
void as_line(float x0, float y0, float x1, float y1, float width, AsColor c);
void as_tri(float x0, float y0, float x1, float y1, float x2, float y2, AsColor c);
/* Polyline with round-ish joins, for icons. */
void as_polyline(const float *xy, int n, float width, AsColor c, bool closed);

/* ---- text (y is the top of the line box) ---- */
bool  as_font_load(AsWeight w, const char *path);    /* override a weight's face */
float as_text(const char *s, float x, float y, int px, AsWeight w, AsColor c, AsAlign al);
float as_text_fit(const char *s, float x, float y, float max_w, int px, AsWeight w, AsColor c, AsAlign al);
float as_text_w(const char *s, int px, AsWeight w);
float as_line_h(int px, AsWeight w);    /* font line height */
float as_cap_h(int px, AsWeight w);     /* visual cap height, for optical centring */
float as_ascent(int px, AsWeight w);    /* top of line box to baseline, for baseline alignment */
/* Optical vertical centre: y to pass to as_text so the caps sit centred on cy. */
float as_text_center_y(float cy, int px, AsWeight w);
/* Word-wrapped paragraph; returns the height used. Pass alpha-0 colour to measure only. */
float as_text_wrap(const char *s, float x, float y, float max_w, int px, AsWeight w, AsColor c,
                   float leading, AsAlign al, int max_lines);

/* ---- images ---- */
AsImage *as_image_load(const char *path, int max_side);            /* PNG/JPEG, downscaled */
AsImage *as_image_rgba(const uint8_t *rgba, int w, int h);
/* Load + bake rounded corners (radius in output pixels) at the given display size. */
AsImage *as_image_load_round(const char *path, int w, int h, float radius, bool cover);
void     as_image_free(AsImage *img);
/* Replace an image's pixels in place (same size only; false otherwise). Much cheaper than free +
 * create on the Vita, where SDL waits for the GPU to go idle before freeing a texture. Don't
 * update an image that was drawn in the last couple of frames: the GPU may still be reading it. */
bool     as_image_update(AsImage *img, const uint8_t *rgba, int w, int h);
void     as_image_size(const AsImage *img, int *w, int *h);
void     as_image_smooth(AsImage *img, bool smooth);   /* false: nearest (sharp pixel art) */
void     as_image(const AsImage *img, AsRect dst, float alpha);
void     as_image_tint(const AsImage *img, AsRect dst, AsColor tint);  /* white artwork x tint */
/* Average colour of an image (sampled at load time): the ambient colour for media screens. */
AsColor  as_image_color(const AsImage *img);

/* CPU helpers on RGBA buffers, for art pipelines that run on a worker thread. */
/* Decode a PNG/JPEG to RGBA, downscaled to max_side (0 = full size). Free with free(). Safe to
 * call off the main thread; upload the result with as_image_rgba() on the main thread. */
uint8_t *as_rgba_load(const char *path, int max_side, int *w, int *h);
/* Same as as_rgba_load, from an encoded image in memory (album art embedded in a tag). */
uint8_t *as_rgba_load_mem(const void *data, size_t len, int max_side, int *w, int *h);
/* Box-filtered resample to exactly dw x dh. cover = crop to the target aspect (centred) instead of
 * stretching. Returns a new malloc'd buffer (free with free()); thread-safe. */
uint8_t *as_rgba_resize(const uint8_t *rgba, int w, int h, int dw, int dh, bool cover);
void as_rgba_round_corners(uint8_t *rgba, int w, int h, float radius);
AsColor as_rgba_average(const uint8_t *rgba, int w, int h);

/* ---- clipping (nested; intersects with the current clip) ---- */
void as_clip_push(AsRect r);
bool as_clip_contains(float x, float y);   /* is this point inside the current clip (or no clip)? */
void as_clip_pop(void);

/* ---- global alpha (for fading whole groups, e.g. a sheet) ---- */
void  as_alpha_push(float a);
void  as_alpha_pop(void);

/* ---- screenshots (desktop + Vita) ---- */
bool as_screenshot(const char *png_path);
