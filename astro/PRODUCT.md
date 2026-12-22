# Product

<!-- impeccable:product-schema 1 -->

## Platform

native: PlayStation Vita homebrew (960×544 OLED/LCD, D-pad + face buttons + shoulders, front and rear touch). Desktop SDL2 build exists only for iteration and screenshots.

## Stack
C11 on SDL2 (GXM backend on Vita via VitaSDK `vdpm install sdl2 sdl2_ttf`), SDL_ttf for text. This is what the user's homebrew already runs on (EmuStation). Drawing sits behind a small backend seam so a vita2d or vitaGL backend can be added later without touching components.

## Users
One developer building several Vita homebrew apps, and the players who install them. Players hold the console in two hands at arm's length, often in dim rooms or on the go, switching freely between the D-pad and face buttons and the touchscreen.

## Product Purpose
Astro is the shared design system and UI library for all of the user's Vita homebrew: tokens, a renderer seam, layout, focus/navigation, motion and a component set. Success means every app built on it looks and behaves like one family, at a level of finish that holds up next to first-party console software, and a new app gets a polished shell in an afternoon.

## Positioning
Built only for the Vita's real conditions: a 5-inch 960×544 touch panel, controller and touch sharing one focus, PlayStation button grammar, and the GXM path (untextured geometry + textures) that is verified to work fast. Generic UI kits assume a mouse and a browser; Astro assumes a thumb on a D-pad or on the glass.

## Operating Context
- First consumers: launchers/frontends (EmuStation, a libretro frontend: library, covers, system tiles, settings, in-game quick menu) and media apps (music/video players, readers, now-playing views).
- Apps are separate processes; the library is vendored or linked as a static lib per app.
- Verification happens on desktop (headless screenshots), in Vita3K, and later on hardware.

## Capabilities and Constraints
- 60 fps target on a 444 MHz ARM Cortex-A9; menus must stay cheap (few draw calls, cached text).
- No shader compiler at runtime; untextured triangles, textured quads and colour mod only.
- Input: Cross/Circle confirm swap follows the console region setting.
- Fonts must be bundled (no system font). Licence must allow redistribution.

## Brand Commitments
- Direction chosen by the user: **Soft console** — warm, rounded, tactile layers with gentle depth and generous type; friendly like a modern handheld OS, but not iOS.
- Proven rules carried from EmuStation's critiques: focus is the brightest thing on screen; selected ≠ focused; shoulders, face buttons and touch all first-class; one navigation system per screen; content brings the colour; every state designed; destructive actions confirm and default to Cancel.

## Evidence on Hand
- EmuStation (`../EmuStation`): working SDL2 renderer (`src/ui/gfx.c`), prior system (`src/ui/ds.c`, "Moonlight"), critiques in `.impeccable/critique/`, specimens in `design/specimens/`.
- Inter font files in EmuStation's assets. No real box art or album art bundled; demo content must be labelled as sample data.

## Product Principles
1. Buttons and touch, both complete: every screen is fully usable with D-pad, face buttons and shoulders, and fully usable by touch (tap, long press, drag, fling, swipe).
2. Composable over configurable: small primitives that stack into screens, no god-components.
3. One family: an app built on Astro is recognisable before you read a word.
4. Cheap to draw: design within GXM's budget, not against it.
5. Content leads: covers, art and media carry colour; chrome stays calm.

## Accessibility & Inclusion
Text legible at arm's length on a 5" panel (no body text under 18 px, no meta under 17 px: smaller read poorly on hardware); contrast ≥ 4.5:1 for text; motion can be switched off globally; focus never relies on colour alone.
