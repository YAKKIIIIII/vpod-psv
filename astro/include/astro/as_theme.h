/* as_theme.h - Astro design tokens.
 *
 * The world: a lamp-lit room at night. The lamp hangs above the screen, so every raised surface
 * is a touch brighter at its top edge and casts its shadow downward; wells (tracks, inputs) are
 * pressed into the surface and shaded the other way. Focus is the thing that rises into the
 * light. Colour comes from content (cover art, album art) and from one soft accent.
 *
 * Read tokens through as_theme() every frame; switching mode, accent or palette re-tints
 * everything. */
#pragma once
#include "as_gfx.h"

/* ------------------------------------------------------------------ modes */
typedef enum {
    AS_MODE_DUSK,      /* default: warm plum-ink, for dim rooms and handheld play */
    AS_MODE_DAYLIGHT,  /* light: soft lilac-grey paper, for bright places */
    AS_MODE_INK,       /* true black ground (OLED Vitas), Dusk's warm surfaces */
    AS_MODE_OLED,      /* pure black: neutral greys, cards edged by hairlines, no lamp */
    AS_MODE_COUNT
} AsMode;

/* Accents: one per app; content brings the rest of the colour. A palette lists up to
 * AS_ACCENT_MAX named accents; these names index the default palette's five. */
typedef int AsAccent;
enum { AS_ACCENT_IRIS, AS_ACCENT_PEACH, AS_ACCENT_MINT, AS_ACCENT_ROSE, AS_ACCENT_SKY };
#define AS_ACCENT_MAX 8

typedef struct AsTheme {
    AsMode mode;
    bool light;
    /* ground: the room. Vertical gradient; the top is where the lamp is. */
    AsColor bg_top, bg_bottom;
    /* surfaces, low to high. surface1 = cards and rows; surface2 = raised controls;
     * surface3 = focused/hovered surface; well = pressed-in tracks and inputs. */
    AsColor surface1, surface2, surface3, well;
    AsColor rim;            /* 1 px top highlight on raised surfaces (lamp light) */
    AsColor hairline;       /* separators */
    AsColor text, text2, text3;   /* text3 is for meta only: never for anything you must read */
    AsColor accent, accent_text, on_accent, accent_wash;
    AsColor focus;          /* focus edge */
    AsColor success, warning, danger, on_danger;
    AsColor shadow;         /* shadow ink; alpha is applied by the elevation tokens */
    AsColor scrim;
    AsColor glyph_bg, glyph_fg;   /* button-glyph discs in hints */
    AsColor lamp;           /* the glow of the lamp above the screen; transparent for none */
} AsTheme;

void           as_theme_set(AsMode mode, AsAccent accent);
const AsTheme *as_theme(void);
AsMode         as_theme_mode(void);
AsAccent       as_theme_accent(void);
const char    *as_mode_name(AsMode m);
const char    *as_accent_name(AsAccent a);
int            as_accent_count(void);   /* accents in the current palette */

/* ------------------------------------------------------------------ palettes
 * A palette is a theme: colour and nothing else. Spacing, sizes, type, radii and motion are
 * fixed by Astro and no palette can change them. Palettes are written as markdown (see
 * themes/astro.md, the default): one table of colour tokens per mode and one table of accents.
 * Check a palette with `astro_theme check <file>`; it must parse and pass the contrast rules. */
typedef struct AsModeColors {
    AsColor bg_top, bg_bottom, surface1, surface2, surface3, well, rim, hairline;
    AsColor text, text2, text3, focus, success, warning, danger, on_danger;
    AsColor shadow, scrim, glyph_bg, glyph_fg, lamp;
} AsModeColors;

typedef struct AsAccentColors {
    char name[24];
    AsColor dark, on_dark;      /* used in Dusk and Ink */
    AsColor light, on_light;    /* used in Daylight */
} AsAccentColors;

typedef struct AsPalette {
    char name[48];
    AsModeColors mode[AS_MODE_COUNT];
    AsAccentColors accent[AS_ACCENT_MAX];
    int accents;
} AsPalette;

const AsPalette *as_palette_default(void);
const AsPalette *as_palette(void);                 /* the palette in use */
void             as_palette_use(const AsPalette *p);   /* copies it; keeps the mode and accent */
/* Parse palette markdown. On failure returns false and writes a message (with line number) to
 * err. Every token must be present in every mode; a token Astro doesn't know is an error. */
bool as_palette_parse(const char *markdown, AsPalette *out, char *err, int err_len);
bool as_palette_load(const char *path, AsPalette *out, char *err, int err_len);
/* Write a palette as markdown. Returns the full length (like snprintf). */
int  as_palette_format(const AsPalette *p, char *buf, int len);

/* Ambient colour: the room picks up the colour of what you are looking at (the focused cover,
 * the playing album). Drifts slowly; pass alpha 0 to clear. Drawn by as_backdrop(). */
void    as_ambient(AsColor c);
AsColor as_ambient_now(void);

/* ------------------------------------------------------------------ type (Figtree)
 * Every style has a fixed line height on a 4 px baseline, so stacked text lands on the grid no
 * matter what the font metrics say. as_txt() centres the glyphs inside that line box. */
typedef enum {
    AS_T_DISPLAY,    /* 40 / 48  semibold - hero titles, now-playing title */
    AS_T_TITLE,      /* 28 / 36  semibold - screen titles, sheet titles */
    AS_T_HEADING,    /* 20 / 28  semibold - section titles, top tabs */
    AS_T_LABEL,      /* 18 / 24  semibold - buttons, row labels */
    AS_T_BODY,       /* 18 / 24  medium   - body copy, values */
    AS_T_CALLOUT,    /* 18 / 24  medium   - descriptions, secondary lines */
    AS_T_META,       /* 17 / 24  medium   - meta, hints, timestamps */
    AS_T_TINY,       /* 14 / 20  bold     - badges, counters */
    AS_T_COUNT
} AsType;

typedef struct AsTypeSpec { int px; AsWeight weight; int lh; } AsTypeSpec;
const AsTypeSpec *as_type(AsType t);

float as_txt(AsType t, const char *s, float x, float y, AsColor c, AsAlign al);   /* y = top of line box */
float as_txt_fit(AsType t, const char *s, float x, float y, float max_w, AsColor c, AsAlign al);
/* Text with its cap height optically centred on a rect's vertical centre (labels in controls). */
float as_txt_mid(AsType t, const char *s, AsRect r, AsColor c, AsAlign al);
float as_txt_w(AsType t, const char *s);
float as_txt_h(AsType t);   /* the style's line height */
float as_txt_wrap(AsType t, const char *s, float x, float y, float max_w, AsColor c, AsAlign al, int max_lines);

/* ------------------------------------------------------------------ the 8 px grid
 * Spacing and component sizes are whole units of 8. AS_HALF (4) is the only sub-step, reserved
 * for tight internal gaps (a glyph pair, a keycap inside its well). Strokes (1-3 px) are details,
 * not spacing. Shapes snap to whole pixels when drawn. */
#define AS_GRID 8.0f
#define AS_U(n) ((float)(n) * 8.0f)
#define AS_HALF 4.0f
#define AS_MARGIN 32.0f            /* page margin on the 960 x 544 screen */

/* Radii: soft, never sharp, on a 4 px scale. Pills (radius = h / 2) are for small controls. */
enum { AS_R_XS = 4, AS_R_SM = 8, AS_R_MD = 12, AS_R_LG = 16, AS_R_XL = 24 };

/* Control sizes, all multiples of 8. */
#define AS_H_BUTTON     48.0f
#define AS_H_BUTTON_SM  40.0f
#define AS_H_ROW        56.0f
#define AS_H_ROW_DETAIL 72.0f      /* row with a second line */
#define AS_H_ROW_DENSE  48.0f
#define AS_H_TABS       48.0f
#define AS_H_HINTS      40.0f
#define AS_H_CHIP       40.0f
#define AS_H_BADGE      24.0f
#define AS_H_MINI       64.0f      /* mini player */
#define AS_GLYPH        24.0f      /* button-glyph disc */

/* The screen frame every Astro screen shares (960 x 544):
 *   top bar   y 16..64    tabs + status
 *   body      y 88..488   content
 *   hints     y 496..536  hint bar */
AsRect as_frame_top(void);
AsRect as_frame_body(void);
AsRect as_frame_hints(void);
/* Round up to the next multiple of 8 (for content-sized widths). */
float as_ceil8(float v);

/* Elevation: offset-down shadows from the lamp above. 0 = flat on the ground. */
typedef enum { AS_ELEV_0, AS_ELEV_1, AS_ELEV_2, AS_ELEV_3 } AsElev;
void as_elevation(AsRect r, float radius, AsElev e);
/* Continuous elevation for animated lifts: e in 0..3. */
void as_elevation_f(AsRect r, float radius, float e);
