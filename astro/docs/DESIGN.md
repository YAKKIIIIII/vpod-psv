# Astro design language

Astro is the shared design system for our PlayStation Vita and PSP homebrew. One look and one
button grammar across every app. Colours live in a palette file (`themes/astro.md`); the fixed
tokens (grid, sizes, type, motion) live in `as_theme.h`; each component is one file in `src/ui/`.
Specimens in `design/specimens/` are rendered by the gallery (`ASTRO_SHOT=design/specimens ./build/astro_gallery`).

## The idea: a lamp-lit room

People play a Vita in their hands, often in dim rooms. Astro designs for that. Picture a soft lamp
above the screen:

- **Grounds** are warm plum-ink, a touch lighter at the top where the lamp is.
- **Raised surfaces** (cards, buttons, keycaps) have a rim of light along the top edge, a body
  that gets slightly darker toward the bottom, and a shadow that falls *down*. Shadows always
  carry an offset and a soft blur. No zero-offset glows.
- **Sunken wells** (toggle tracks, sliders, progress, segmented controls) are pressed into the
  surface. Their top inner edge is in shadow and their lower lip catches the light.
- **Focus rises into the light.** The focused thing lifts 2–4 px, brightens toward surface 3,
  casts a deeper shadow, and gets a quiet 1 px edge on its own outline (the focus colour at
  28%), not a ring around it: the lift and the brighter fill already set it apart. Focus is always the
  brightest thing on screen.
- **Ambient colour.** The room takes on the colour of what you're looking at, like the focused
  cover or the playing album (`as_ambient`). It drifts slowly, so it never flickers while you scroll.

## Principles (carried from EmuStation's critiques)

1. **Buttons and touch, both complete.** Every screen works fully with the D-pad, face buttons and
   L/R, and fully by touch. Neither is a fallback for the other.
2. **One button grammar.** Confirm (✕, or ○ on Japanese consoles) acts. Back goes back.
   △ opens options for the focused thing. □ is the secondary action. L/R switch tabs. Start
   opens the app menu. Every screen shows its hints in the bottom bar.
3. **Selected ≠ focused.** "Current" (a tab, a filter, a category, the playing track) is shown
   with the accent: a gliding pill under a tab, a dot plus accent text on a chip or row. It is
   never a fill louder than the focus treatment.
4. **One navigation structure per screen.** Tabs pick the area. Inside an area there is one
   structure: hero + shelf, a tile row, a grid, a list, or grouped lists.
5. **Content brings the colour.** Art, tiles and ambient light carry hue. Chrome stays calm and
   uses a single accent per app.
6. **Every state is designed.** Empty states, loading, toasts, and confirmation dialogs.
   Destructive dialogs open with focus on Cancel and say exactly what will be kept.

## Touch

The Vita is a touchscreen, so every Astro component is touch-native. The gesture engine lives in
`src/as_touch.c` and is tested by `./build/astro_touch_test` (28 checks).

| Gesture | Means | Where |
|---|---|---|
| Tap | what confirm does on that thing | buttons, rows, chips, tabs, segments, covers, tiles, toggles, transport, mini player, page dots, empty-state actions |
| Long press (0.45 s) | what △ does (options) | anything that returns `AsGesture` |
| Drag | scrub / scroll, following the finger 1:1 | sliders and seek (tap to jump too), shelves, grids, lists |
| Fling | coasts with momentum and rests wherever it slows (no snapping); bounces softly at the ends | shelves, grids, lists |
| Swipe left / right | next / previous tab (`as_tabs_nav`) | anywhere a horizontal drag isn't scrolling something |
| Tap a hint | presses that button | every hint bar: "○ Back" works by touch on every screen for free |
| Tap outside a dialog | cancel | dialogs (sheets block touches to the screen behind) |
| Tap a toast | dismiss | toasts |

Rules:
- **Hit areas are at least 48 × 48**, centred on the control, even when it looks smaller (a 32 px
  icon button, a 24 px glyph). The topmost thing under the finger wins.
- **A tap must stay put.** Moving more than 12 px (about 1.4 mm on the glass) turns it into a
  scroll, a drag or a swipe and cancels the tap, so scrolling a shelf never opens the cover under
  your finger.
- **Pressed state.** While a finger is down, controls sink: buttons drop 2 px, covers and tiles
  shrink slightly, rows show their keycap. It's the same treatment as holding ✕. Inside anything
  that scrolls, the pressed look waits 150 ms so starting a drag never flashes it; a quicker tap
  still shows it briefly.
- **Scrolling feel.** Content moves from the moment a scroll is recognised, with no catch-up jump.
  Release speed is measured over the last 100 ms, so a finger that stops before lifting doesn't
  fling. A fling coasts at the finger's speed, slowing exponentially (it travels about speed ×
  0.325 s), and rests wherever it stops: snapping to items astro like the shelf kept catching. At an
  end it bounces softly and settles. Touching coasting content stops it without tapping anything.
  `as_touch_scroll()` owns this animation; components just draw the position it returns.
- **Out-of-step samples.** The panel samples out of step with the display, so some frames see no
  new sample. On those frames Astro carries the finger on at its measured speed instead of holding
  still, which keeps drags from juddering.
- **Carousels.** A shelf with page dots sets `touch_selects` on its `AsList`; touch scrolling then
  carries the current item (and its dot and ambient colour) along with the finger.
- **Dropped samples.** The Vita panel can miss one report mid-contact; Astro holds the touch for
  one frame, so a drag survives it.
- **One focus for both inputs.** Apps move focus to whatever was tapped (for example, tap a
  cover to bring it into the hero, and tap it again to play). While touch is in use, the whole
  focused look stays down, edge and lift alike: a tapped control presses (for at least 0.1 s, even
  on the quickest tap), then springs back to rest instead of staying raised. The first D-pad press brings them back without moving focus, and the next press moves.
- **Every button action has a touch path.** Tappable hints inject their button
  (`as_input_inject`), so app code written for buttons works by touch unchanged. Back-style
  affordances in the top bar (like "○ Library") are tappable the same way.
- **The rear touchpad is the app's.** Astro leaves `as_in()->rear` raw for things like
  hold-to-fast-forward. The gallery uses a rear tap to switch screens.
- **Desktop:** the left mouse button is the front touch and the right button is the rear.

## Colour

| Role | Dusk (default) | Daylight | Ink | OLED |
|---|---|---|---|---|
| ground top / bottom | `#201A26` / `#121016` | `#F5F2F7` / `#E8E3EE` | `#000000` | `#000000` |
| surface 1 / 2 / 3 | `#27212D` / `#312B39` / `#3E3747` | white (raised by shadow only) | `#17141B` / `#221E27` / `#302A36` | `#0B0B0B` / `#161616` / `#242424` |
| well | `#18141C` | `#E5DFEA` | `#0B090D` | `#000000` |
| text / 2 / 3 | `#F7F1EB` / `#CBC1BC` / `#AFA4A9` | `#1C1722` / `#564E5E` / `#645C6D` | as Dusk | `#F5F5F5` / `#C4C4C4` / `#A6A6A6` |
| focus edge | `#FFF5E8` warm white | `#1C1722` | as Dusk | `#FFFFFF` |
| success / warning / danger | `#88E4B0` / `#FFCC80` / `#FF9393` | `#1C7448` / `#8A5200` / `#BF3129` | as Dusk | `#7EE0A6` / `#FFC870` / `#FF8C8C` |

**Ink and OLED** both sit on true black. Ink keeps Dusk's warm plum surfaces and lamp-lit look;
OLED is pure black with neutral greys: no lamp, a quieter ambient glow, and cards told apart by a
brighter rim and hairline because shadows can't show on black. A palette may leave out its OLED
table (OLED was added later) and use Astro's.

**Accents.** Each app picks one: Iris (default) `#B4ADFF` / `#5545D6`, Peach, Mint, Rose, Sky
(the first value is for dark modes, the second for Daylight). Text on an accent uses `on_accent`.

**A theme is colour only.** Every colour above lives in a palette: a markdown file with one table
of tokens per mode and one table of accents (`themes/astro.md` is the default). An app can ship
its own (`AsAppConfig.theme`, or `ASTRO_THEME=file.md` on desktop) or switch at runtime with
`as_palette_use()`. Nothing else is themeable: spacing, sizes, radii, type, elevation and motion
are fixed, and a palette row that isn't a colour is an error, not a setting. How colours combine
(the accent wash, which accent shade a mode uses, shadow strength) is Astro's too. A palette that
fails to load falls back to the default, so a broken theme never stops an app.

**Contrast is enforced.** `./build/astro_theme check [file.md]` checks every text role on every
surface in all 3 modes × every accent: text ≥ 7:1, secondary/meta/accent text ≥ 4.5:1. It exits
non-zero on failure. The default palette reports 0 failing pairs; a custom one must too.

Placeholder art draws from a fixed set of deep, dusty tones (plum, teal, ocean, moss, clay, rose,
ochre, slate). It never uses neon or pastel.

## Type: Figtree (OFL), five static weights

Each style has a fixed line height on a **4 px baseline**. `as_txt()` centres the glyphs in that
line box, so stacked text (title over meta, label over detail) lands on the grid no matter what
the font's own metrics say.

| Style | Size / line / weight | Use |
|---|---|---|
| Display | 40 / 48 semibold | hero titles, now-playing title |
| Title | 28 / 36 semibold | screen and sheet titles |
| Heading | 20 / 28 semibold | section titles, top tabs |
| Label | 18 / 24 semibold | buttons, row labels |
| Body | 18 / 24 medium | body copy, values |
| Callout | 18 / 24 medium | descriptions, secondary lines (same size as Body, set in a secondary colour) |
| Meta | 17 / 24 medium | meta, hints, timestamps (the floor for readable text) |
| Tiny | 14 / 20 bold | badges only |

The small end was raised 20% after testing on hardware: 14 px meta was too small to read at
arm's length on the 5" panel.

Labels inside controls are optically centred on cap height (`as_txt_mid`). Captions ellipsize.
Paragraphs wrap with a line limit and always take whole line boxes.

## The 8 px grid

**Spacing and component sizes are whole units of 8** (`AS_U(n)`). The only sub-step is
**4 px** (`AS_HALF`), reserved for tight internal gaps: a glyph pair in a hint, a keycap inside
its well, a focused row's inset. Strokes (1–3 px) are details, not spacing.

- **Screen frame**, shared by every screen (`as_frame_top / body / hints`):
  margin 32 · top bar y 16–64 · body y 88–488 · hint bar y 496–536.
- **Radii**: 4 / 8 / 12 / 16 / 24. Cards are 16, sheets 24, keycap rows 12. Pills (h / 2) are for
  small controls only (buttons, chips, toggles, badges, toasts).
- **Sizes**: button 48 (small 40) · row 56 (detail 72, dense 48) · tabs 48 · chip 40 · badge 24 ·
  glyph 24 · toggle 56 × 32 (knob 24) · mini player 64 · icon buttons 40 / 48 / 64 · hint bar 40.
- **Anatomy** (also documented above each component in `src/ui/`):
  - Button: 24 · [glyph 24] · 8 · label · 24, width rounded up to 8.
  - Row: card padding 16 · icon 24 · 16 · label. Labels start at 56 (or 16 without an icon), and
    hairlines start where labels do. The focused row is a 48 px keycap inset 4 px.
  - Chip: 16 · dot 8 · 8 · label · 16. The dot's space is always reserved, so chips never change width.
  - Hint bar: glyph · 8 · label, with 24 between hints.
  - Cover: art · 8 · title (24) · meta (20).
- **Icons** render at even pixel sizes (16 / 20 / 24 / 28 / 32 / 40 / 56). Each one is centred on
  its visible ink, not its SVG box, so asymmetric glyphs (chevrons, music notes) sit centred in
  discs and rows.
- **Auditing**: `ASTRO_GRID=1 ./build/astro_gallery` overlays the 8 px grid and the frame bands.
  Every edge on a Astro screen should land on a line.

**Elevation** runs 0–3 and is continuous (`as_elevation_f`), so lifts animate. Lifts and presses
move in whole pixels, so a settled control always sits on the grid. In Daylight, shadows are
lighter and there is no rim light.

## Motion

All motion uses springs (`as_spring`). They are frame-rate independent and can be interrupted.
Turning off **Reduce motion** in Settings is the opposite: `as_motion_enable(false)` makes every
spring jump straight to its target.

| Spring | Feel | Used for |
|---|---|---|
| SNAP | fast, no overshoot | focus edge, toggles, press-down |
| SOFT | one small overshoot | lifts, tiles, covers, toasts |
| GLIDE | smooth | scrolling, the tab marker, segment keycap, sheets |
| DRIFT | slow | ambient colour |

The signature moment is the lift: the surface rises with a little bounce while the ring snaps
into place, settling inward as it fades in. Holding ✕ on a button presses it down.

## Components

Surfaces (`as_surface`, `as_card`, `as_focus_ring`), section header, rich text, button glyphs and
hint bar, status (clock + battery), buttons (primary, secondary, quiet, danger, with a glyph or
icon), icon buttons, toggle, segmented control, chip, shoulder tabs, slider, progress
(determinate or indeterminate), spinner, page dots, scrollbar, badge, row (chevron / value /
cycle / toggle / check accessories), grouped list, art + placeholder, cover, tile, shelf,
transport, seek bar, mini player, scrim, sheet, dialog, toast, and empty state.

Each component is one file in `src/ui/`, made from the shared material in `src/ui/material.c`
(raised and sunken surfaces, the focus edge, focus and press animations). `components.json`
lists every component with its files, what it needs, and its API, so a single component can be
copied into a project with only the core and its dependencies.

## Icons: Mage Icons

Astro uses [Mage Icons](https://mageicons.com) (Apache 2.0). They're shipped as SVG in
`assets/icons/` and rendered with nanosvg: each icon is rasterised once per pixel size into a
white mask, cached, and tinted at draw time (a plain texture copy, which is GXM-safe). Icons snap to whole pixels.

- **Stroke** icons (1.5 stroke on a 24 grid) for all interface icons.
- **Filled** ("bulk") icons only where "on" must read at a glance (heart, star) and for
  transport glyphs (play, pause, previous, next).
- `as_icon_weight()` changes the stroke weight for every stroke icon at once.
- To add an icon, list it in `tools/sync_mage_icons.sh`, re-run the script against a clone of
  github.com/Mage-Icons/mage-icons, then call `as_icon_svg()` or add an `AS_MAGE` line.
- Mage has no shuffle icon, so `assets/icons/astro/shuffle.svg` is Astro's own, drawn in Mage's
  grammar (same grid, stroke and arrowheads as its Repeat). The sync script never touches
  `assets/icons/astro/`.

The contract: a component draws into a rect you give it. You own the layout (rect cuts), the focus
index (`AsList`, `AsGrid`, `as_tabs_nav`) and the state. The component owns only its animation,
keyed by an `AsId`.

## Renderer notes (GXM)

- Only untextured geometry, plain texture copies and colour mod are used. All three are verified
  in Vita3K. Textured geometry doesn't draw on GXM, so image corners are **baked**
  (`as_image_load_round`, `as_rgba_round_corners`).
- Antialiasing comes from a 1 px transparent feather ring around every shape. No shaders needed.
- **Sharpness rule:** shapes snap to whole pixels, so each edge lands on a pixel boundary and the
  feather resolves to a crisp edge. Stroke and ring widths are whole numbers. Icons draw at even
  sizes on whole pixels. Text uses full hinting. Shadows are the only thing left sub-pixel.
- **Specimens render on the GPU** (Metal on the Mac). SDL's software rasteriser snaps triangle
  vertices to whole pixels, which collapses the 1 px antialiasing band into stair-steps, so a
  software-rendered screenshot shows jagged curves the Vita never draws.
- Shapes are batched into one `SDL_RenderGeometry` call. The batch is flushed by text, images
  and clip changes.
- Measured: the Games screen runs at 60–61 FPS in Vita3K 0.2.1. Still to do: measure every
  screen on hardware.

## Known gaps

- Only the Games screen's frame rate has been measured, in Vita3K. The gallery has been tried on hardware, but not profiled there.
- There is no on-screen keyboard. Use the system IME dialog.
- Figtree covers Latin only. CJK titles need a fallback face (`as_font_load`).
