# RetroShell as the PSP benchmark

RetroShell (beta.7-astro, `~/Code/Retroshell/source`) is the first real PSP app drawn in Astro. This
note compares how it puts Astro on the PSP with how Astro's own PSP target (used by Hum) does, and
says what the PSP kit should take from it.

## The big difference: how pixels get drawn

| | RetroShell | Astro PSP target (Hum) |
|---|---|---|
| Renderer | Its own GU renderer (`platform/psp/gu_renderer.cpp`); the only file that calls `sceGu*` | SDL2's PSP renderer, under `as_gfx_sdl.c` |
| Rounded rect | Anti-aliased corner mask baked once at boot (an 8-bit alpha texture), drawn 9-sliced: 9 sprites, **18 vertices** | Feathered ring geometry: about 36 triangles, **about 108 vertices** after SDL expands the indices |
| Soft shadow | Two rounded rects (a tight core and a wider, fainter penumbra): **36 vertices** | Two- or three-band rings sized to the blur: up to about 180 triangles, **about 540 vertices** |
| Focus ring | Baked ring mask per radius and stroke, 9-sliced | Stroke rings |
| Text | Figtree pre-baked into 4-bit atlases (`assets/fonts/*.rsf`); a whole string is one batched draw | SDL_ttf + FreeType rasterising at run time, one texture per string, one draw call per string |
| Icons | Baked masks and Figma console icons | nanosvg, rasterised once per size |
| Vertex path | Written straight into the GU display list, sprites use `GU_SPRITES` (2 vertices per quad) | `SDL_RenderGeometry` → SDL's command queue → the PSP backend converts every vertex on the CPU |
| Framebuffer | 8888, no depth buffer, painter's order | 8888 (since this week), SDL allocates depth too |

The measured result on a real PSP Go: Hum's Albums grid cost 39 ms a frame at about 11,000
triangles. After cutting segment counts and shadows it draws about 4,000. The same screen built
RetroShell's way would be roughly 60 vertices per cover (shadow, art sprite, caption) instead of
about 600: **about 10× less geometry**, with no per-string draw calls for text.

That is the benchmark: RetroShell shows that Astro's look — rim light, soft shadows, warm focus
ring, gradients on an 8888 framebuffer — doesn't need triangle-heavy geometry on the PSP. Baked
masks drawn as sprites get the same appearance for a fraction of the work.

## Tokens: where the two disagree

RetroShell's `docs/DESIGN.md` and Astro's `astro-psp.md` / mockup both start from "the PSP is half
a Vita", but they have drifted. Astro should settle each of these once:

| Token | RetroShell | Astro PSP (mockup, Hum) | Suggestion |
|---|---|---|---|
| Screen frame | top bar 0–27 · body 36–238 · hints 246–271 | top 8–32 · body 44–244 · hints 248–268 | RetroShell's: it gives the body 2 px more and pins the bars to the screen edges |
| Row | 24 (lists 26, save slots 28) | 28 · detail 40 · dense 24 | Keep three heights, but take 24 / 26 for single-line lists |
| Title type | 14 SemiBold | 16 / 20 | Pick one; 14 matches RetroShell's panel titles |
| Focus ring | 2 px, 2 px out, radius grown 4 | 2 px, 2 px gap | Same; adopt RetroShell's "grow radius by 4" so it stays concentric |
| Keycap focus | row inset 2 px so the ring stays inside the row | ring drawn outside | RetroShell's: lists don't need extra padding for the ring |
| Accent | Moonlight (Crescent's gold) first, then Astro's five | Iris first | Astro's accent list per app; Moonlight belongs in the shared table |
| Motion | Exponential `Smooth`, no overshoot | Springs with one soft overshoot | Astro's springs are cheap at 333 MHz; RetroShell lists porting them as a known gap |
| Box art corners | Square (not yet baked round) | Baked round (`as_rgba_round_corners`) | Astro's: RetroShell lists it as a gap |

## Done: Astro's native GU backend (2026-11-26)

Astro's PSP build now draws straight to the GE (`src/as_gfx_gu.c`, under `as_gfx_sdl.c`), as
RetroShell does. Astro's API is unchanged. What's in it:
- A mask atlas baked at start-up: exact anti-aliased corner coverage for every radius up to 24
  device px, 1 and 2 px rings, a shadow falloff and a radial glow.
- Fills, strokes, shadows and glows are 9-sliced from the atlas. Plain geometry samples a white
  texel, so all shapes batch into one indexed draw.
- Text is stored as 8-bit textures, and every image and text draw is a single GE sprite.
- Static textures are swizzled, there's no depth buffer, swaps land on vblank, and a 512 KB display
  list is guarded: a draw that won't fit is skipped and counted, never allowed to overflow.
- The desktop PSP preview draws the same masks through SDL, so review shots match the PSP.

Triangles per frame (Hum, PSP preview):

| Screen | SDL path (start) | After segment/shadow cuts | GU + masks |
|---|---|---|---|
| Albums grid | 11,010 | 4,038 | 826 |
| Songs | 2,978 | 1,470 | 476 |
| Now Playing | 4,258 | 2,082 | 366 |
| Album page | 4,752 | 2,136 | 372 |

Checked in PPSSPP (its software GE, framebuffer read back over the debugger): every screen draws
correctly at 60 fps with no dropped draws. Not yet measured on a real PSP. SDL's own PSP renderer is
still linked (SDL's event code pulls in its video code), so its 1 MB list is still in the binary,
unused.

## What the PSP kit should take

1. ~~**A native GU backend for Astro**~~ (done, above) (`as_gfx_gu.c`, chosen for `__psp__`), modelled on
   RetroShell's renderer: masks baked at boot for corners, rings, shadows and discs; 9-sliced
   sprites; 4-bit text atlases; vertices written straight into the display list. Astro's drawing
   API (`as_fill`, `as_shadow`, `as_text`…) stays the same, so Hum and every other Astro app gets the
   speed without changes. This is the change that matters; everything else is tuning.
2. **Baked text.** Astro's six PSP type sizes as 4-bit atlases (RetroShell's `.rsf` approach), with
   SDL_ttf kept only for glyphs outside the atlas. This removes text rasterising from frame time
   and most of the text memory.
3. **The token decisions above**, written into `astro-psp.md`, so RetroShell, Hum and the mockup
   agree.
4. **Keep what Astro already does better**: springs, round-baked art, the frame-timing log, the
   PSP-specific fixes from Hum's hardware testing (FPU traps off on every thread, background work
   below the UI's priority, decode-ahead audio).

## Caveats

- RetroShell's own Astro build is "only checked in PPSSPP" (its DESIGN.md, Known gaps): its 8888
  frame rate hasn't been measured on hardware either. Its renderer design, though, is the same one
  its earlier betas shipped on real PSPs.
- This comparison is from reading the source; RetroShell wasn't run side by side with Hum.
