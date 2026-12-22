# Astro

Astro is the design system and UI library for our PlayStation Vita and PSP homebrew. It's written in
C11 on SDL2, which uses the GXM backend on the Vita; on the PSP it draws straight to the GE. It is immediate mode, fully usable with buttons and
fully usable by touch, and you build screens by composing small pieces. Design rules are in [docs/DESIGN.md](docs/DESIGN.md);
specimens are in [design/specimens](design/specimens).

Apps built on it: [Mixtape](https://github.com/dadcapgamer/Mixtape) (music), [Cutscene](https://github.com/dadcapgamer/Cutscene) (video) and [EmuStation](https://github.com/dadcapgamer/EmuStation) (emulator frontend).

## Use it in an app

```cmake
add_subdirectory(../astro astro)          # ASTRO_DESKTOP=ON for the desktop build
target_link_libraries(myapp astro)
# Vita: ship the fonts and package a VPK (safe for paths with spaces)
set(FILES ${CMAKE_SOURCE_DIR}/sce_sys/icon0.png sce_sys/icon0.png)
astro_add_assets(FILES)
astro_create_vpk(MyApp.vpk MYAP00001 "My App" 01.00 eboot.bin ${FILES})
```

```c
#include "astro/astro.h"

int main(void) {
    AsAppConfig cfg = { .title = "Tunes", .mode = AS_MODE_DUSK, .accent = AS_ACCENT_IRIS };
    if (!as_app_init(&cfg)) return 1;
    AsList list = { .count = 20 };
    while (as_frame_begin()) {
        as_list_nav(&list, false, 6);
        as_backdrop();
        AsRect area = as_screen_safe();
        AsRect hints = as_cut_bottom(&area, AS_H_HINTS);
        for (int i = 0; i < 6; i++) {
            AsRowSpec row = { as_icon_music, "Harbour Lights", .acc = AS_ACC_CHEVRON };
            as_row(as_idx(as_id("songs"), i), as_cut_top(&area, AS_H_ROW), &row, i == list.index);
        }
        as_hints(hints, (AsHint[]){ { AS_CONFIRM, 0, "Play" }, { AS_BACK, 0, "Back" } }, 2);
        as_frame_end();
    }
    as_app_shutdown();
}
```

## Themes

A Astro theme is colour only. The default palette is [themes/astro.md](themes/astro.md): one table of
colour tokens per mode (Dusk, Daylight, Ink, OLED) and one table of accents. To make your own, copy it,
change the colours and check it:

```bash
./build/astro_theme check mytheme.md        # must parse and pass contrast
ASTRO_THEME=mytheme.md ./build/astro_gallery # preview every screen with it
```

Ship it with your app and point `AsAppConfig.theme` at it (relative to the asset root), or load
it yourself with `as_palette_load()` + `as_palette_use()`. Spacing, sizes, type and motion can't
be changed by a theme.

## Build

```bash
brew install sdl2 sdl2_ttf cmake pkg-config
cmake -S . -B build -DASTRO_DESKTOP=ON && cmake --build build -j
./build/astro_gallery                                    # Select = next screen, Start = theme
ASTRO_SHOT=design/specimens ./build/astro_gallery          # re-render specimens (GPU, like the Vita)
ASTRO_GRID=1 ./build/astro_gallery                         # overlay the 8 px grid to audit alignment
./build/astro_theme check [file.md]                      # palette + WCAG check, all modes x accents
./build/astro_theme test themes/astro.md                  # palette reader tests; file matches the default
./build/astro_touch_test                                 # gesture tests (tap, drag, fling, swipe, hints...)

export VITASDK=$HOME/vitasdk PATH=$VITASDK/bin:$PATH
cmake -S . -B build-vita -DCMAKE_BUILD_TYPE=Release && cmake --build build-vita -j
# -> build-vita/AstroGallery.vpk
```

Desktop keys: arrows = D-pad, X = ✕, Z = ○, A = □, S = △, Q / W = L / R, Enter = Start,
Backspace = Select. Left mouse = front touch, right mouse = rear touch (in the gallery, a rear
tap switches screens).

## Layout

| Path | What |
|---|---|
| `include/astro/` | public headers (`astro.h` includes everything) |
| `src/` | core, SDL backend, tokens, palettes, input and touch, icons, app shell |
| `src/ui/` | one file per component, plus the shared material (`material.c`) |
| `components.json` | every component: files, what it needs, API (for copying single components) |
| `themes/` | palettes; `astro.md` is the default |
| `examples/gallery/` | every component on launcher- and media-shaped screens; all content in it is made up |
| `tools/` | palette tool (`astro_theme`), touch tests, LiveArea icon generator, Mage Icons sync script |
| `assets/fonts/` | Figtree 400–800 (SIL OFL 1.1) |
| `assets/icons/` | Mage Icons SVGs (Apache 2.0, see `LICENSE-MageIcons.txt`) + Astro's own `astro/shuffle.svg` |
| `third_party/` | stb_image (public domain), nanosvg (zlib) |

## Licence

MIT; see `LICENSE`. Figtree, Mage Icons, NanoSVG, stb and the libraries Vita builds link are listed
in `THIRD_PARTY_NOTICES.md`. `astro_add_assets()` ships that file and Astro's licence in every
app's VPK, beside the fonts and icons.
