# Astro

A Astro palette. A theme is colour only: spacing, sizes, type and motion are fixed by
Astro and nothing in this file can change them.

Colours are `#RRGGBB`, or `#RRGGBBAA` for tokens drawn see-through. Every mode needs
every token. Check this file with `astro_theme check <file>`: it must pass the contrast
rules noted beside each token.

## Dusk

The default: for dim rooms and handheld play.

| Token | Colour | Used for |
|---|---|---|
| `bg_top` | #201A26 | Ground gradient, top (nearest the lamp) |
| `bg_bottom` | #121016 | Ground gradient, bottom |
| `surface1` | #27212D | Cards and rows |
| `surface2` | #312B39 | Raised controls |
| `surface3` | #3E3747 | Focused surface |
| `well` | #18141C | Pressed-in tracks and inputs |
| `rim` | #FFEEDD13 | 1 px lamp highlight along raised top edges |
| `hairline` | #FFF0E616 | Separators |
| `text` | #F7F1EB | Primary text (7:1 on every surface) |
| `text2` | #CBC1BC | Secondary text (4.5:1) |
| `text3` | #AFA4A9 | Meta text only (4.5:1) |
| `focus` | #FFF5E8 | Focus edge (3:1 on the ground) |
| `success` | #88E4B0 | Success |
| `warning` | #FFCC80 | Warning |
| `danger` | #FF9393 | Destructive actions and errors (4.5:1) |
| `on_danger` | #2E0B0E | Text on danger |
| `shadow` | #060408 | Shadow ink (Astro sets the strength) |
| `scrim` | #0B080EA3 | Dims the screen behind dialogs and sheets |
| `glyph_bg` | #3B3443 | Button-glyph discs in hints |
| `glyph_fg` | #F7F1EB | Glyphs on those discs |
| `lamp` | #FFDCC00E | Glow of the lamp above the screen |

## Daylight

Light: for bright places.

| Token | Colour | Used for |
|---|---|---|
| `bg_top` | #F5F2F7 | Ground gradient, top (nearest the lamp) |
| `bg_bottom` | #E8E3EE | Ground gradient, bottom |
| `surface1` | #FFFFFF | Cards and rows |
| `surface2` | #FFFFFF | Raised controls |
| `surface3` | #FFFFFF | Focused surface |
| `well` | #E5DFEA | Pressed-in tracks and inputs |
| `rim` | #FFFFFF00 | 1 px lamp highlight along raised top edges |
| `hairline` | #2A1A3A1A | Separators |
| `text` | #1C1722 | Primary text (7:1 on every surface) |
| `text2` | #564E5E | Secondary text (4.5:1) |
| `text3` | #645C6D | Meta text only (4.5:1) |
| `focus` | #1C1722 | Focus edge (3:1 on the ground) |
| `success` | #1C7448 | Success |
| `warning` | #8A5200 | Warning |
| `danger` | #BF3129 | Destructive actions and errors (4.5:1) |
| `on_danger` | #FFFFFF | Text on danger |
| `shadow` | #2B1838 | Shadow ink (Astro sets the strength) |
| `scrim` | #1C17225C | Dims the screen behind dialogs and sheets |
| `glyph_bg` | #2B2531 | Button-glyph discs in hints |
| `glyph_fg` | #FFFFFF | Glyphs on those discs |
| `lamp` | #FFDCC000 | Glow of the lamp above the screen |

## Ink

True black ground with Dusk's warm surfaces.

| Token | Colour | Used for |
|---|---|---|
| `bg_top` | #000000 | Ground gradient, top (nearest the lamp) |
| `bg_bottom` | #000000 | Ground gradient, bottom |
| `surface1` | #17141B | Cards and rows |
| `surface2` | #221E27 | Raised controls |
| `surface3` | #302A36 | Focused surface |
| `well` | #0B090D | Pressed-in tracks and inputs |
| `rim` | #FFEEDD13 | 1 px lamp highlight along raised top edges |
| `hairline` | #FFF0E616 | Separators |
| `text` | #F7F1EB | Primary text (7:1 on every surface) |
| `text2` | #CBC1BC | Secondary text (4.5:1) |
| `text3` | #AFA4A9 | Meta text only (4.5:1) |
| `focus` | #FFF5E8 | Focus edge (3:1 on the ground) |
| `success` | #88E4B0 | Success |
| `warning` | #FFCC80 | Warning |
| `danger` | #FF9393 | Destructive actions and errors (4.5:1) |
| `on_danger` | #2E0B0E | Text on danger |
| `shadow` | #060408 | Shadow ink (Astro sets the strength) |
| `scrim` | #0B080EA3 | Dims the screen behind dialogs and sheets |
| `glyph_bg` | #2E2934 | Button-glyph discs in hints |
| `glyph_fg` | #F7F1EB | Glyphs on those discs |
| `lamp` | #FFDCC000 | Glow of the lamp above the screen |

## OLED

Pure black with neutral greys, for OLED Vitas. A palette may leave this table out and use Astro's.

| Token | Colour | Used for |
|---|---|---|
| `bg_top` | #000000 | Ground gradient, top (nearest the lamp) |
| `bg_bottom` | #000000 | Ground gradient, bottom |
| `surface1` | #0B0B0B | Cards and rows |
| `surface2` | #161616 | Raised controls |
| `surface3` | #242424 | Focused surface |
| `well` | #000000 | Pressed-in tracks and inputs |
| `rim` | #FFFFFF1A | 1 px lamp highlight along raised top edges |
| `hairline` | #FFFFFF21 | Separators |
| `text` | #F5F5F5 | Primary text (7:1 on every surface) |
| `text2` | #C4C4C4 | Secondary text (4.5:1) |
| `text3` | #A6A6A6 | Meta text only (4.5:1) |
| `focus` | #FFFFFF | Focus edge (3:1 on the ground) |
| `success` | #7EE0A6 | Success |
| `warning` | #FFC870 | Warning |
| `danger` | #FF8C8C | Destructive actions and errors (4.5:1) |
| `on_danger` | #2A0808 | Text on danger |
| `shadow` | #000000 | Shadow ink (Astro sets the strength) |
| `scrim` | #000000B8 | Dims the screen behind dialogs and sheets |
| `glyph_bg` | #262626 | Button-glyph discs in hints |
| `glyph_fg` | #F5F5F5 | Glyphs on those discs |
| `lamp` | #FFFFFF00 | Glow of the lamp above the screen |

## Accents

One accent per app; the first is the default. Dark is used in Dusk and Ink, light in
Daylight. The "on" colours are text drawn on the accent (4.5:1).

| Accent | Dark | On dark | Light | On light |
|---|---|---|---|---|
| Iris | #B4ADFF | #19143A | #5545D6 | #FFFFFF |
| Peach | #FFB58F | #3A1A0B | #A8461A | #FFFFFF |
| Mint | #82E2C0 | #0A2C21 | #17694C | #FFFFFF |
| Rose | #FFA0B7 | #3A0F1D | #AD2D57 | #FFFFFF |
| Sky | #8FCBFF | #0A2238 | #1D69B0 | #FFFFFF |
