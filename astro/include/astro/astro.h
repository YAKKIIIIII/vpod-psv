/* astro.h - Astro, the design system and UI library for PlayStation Vita homebrew.
 *
 *   as_core.h    colour, rect-cut layout, ids, springs
 *   as_gfx.h     drawing (SDL2 / GXM backend), text, images, clipping
 *   as_theme.h   tokens: modes, accents, ambient colour, type scale, space, radii, elevation
 *   as_input.h   buttons, repeat, confirm/back, list / grid / tab focus models
 *   as_icons.h   icons (Mage Icons, SVG via nanosvg)
 *   as_ui.h      components
 *   as_app.h     optional app shell (window, input, frame loop)
 *
 * Design rules live in docs/DESIGN.md. */
#pragma once
#define ASTRO_VERSION "0.1.0"
#include "as_core.h"
#include "as_gfx.h"
#include "as_theme.h"
#include "as_input.h"
#include "as_icons.h"
#include "as_ui.h"
#include "as_app.h"
