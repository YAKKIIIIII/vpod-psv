/* as_ui.h - Astro components.
 *
 * Every component is a function that draws into a rect you give it. Components never decide
 * layout or navigation: you cut the rect (as_core.h), you own the focus index (as_input.h), and
 * you tell the component whether it is focused. That is what keeps them composable.
 *
 * Shared vocabulary
 *   AsId id        stable id for the component's animation (as_id("play"), as_idx(list, i))
 *   bool focused   the D-pad cursor is on it. Focus rises into the light: the surface lifts,
 *                  brightens and gains a deeper shadow, with a quiet 1 px edge.
 *   selected       "this is the current one" (tab, segment, playing track). Shown with the
 *                  accent in a small mark or text, never with a fill louder than focus.
 *
 * Touch-native
 *   Every interactive component registers its own hit area (at least 48 x 48) and returns what
 *   the finger did this frame: AsGesture (AS_G_TAP, AS_G_LONG_PRESS), a tapped index, or a new
 *   value for draggable controls. While a finger is down on something it shows a pressed state.
 *   Convention: tap = what confirm does on the focused thing; long press = what triangle does.
 *   Apps usually move focus to a tapped item too, so buttons and touch stay in step.
 *
 * Raised vs. sunken
 *   Raised surfaces (cards, buttons, keycaps) are lit at the top and cast shadows down.
 *   Sunken wells (toggle tracks, sliders, progress, segmented controls) are pressed in.
 */
#pragma once
#include "as_theme.h"
#include "as_input.h"
#include "as_icons.h"

/* ------------------------------------------------------------------ frame + backdrop */
/* The room: ground gradient + the ambient colour pooled under the lamp. Call first. */
void as_backdrop(void);

/* ------------------------------------------------------------------ surfaces */
typedef enum { AS_RAISED, AS_SUNKEN, AS_FLAT } AsSurfaceKind;
/* A raised card (lit top edge + shadow) or a sunken well. `lift` 0..1 raises it toward focus. */
void as_surface(AsRect r, float radius, AsSurfaceKind kind, float lift);
void as_card(AsRect r);                                  /* raised, AS_R_LG, surface1 */
/* The focus edge alone: a quiet 1 px line on r's outline. amount 0..1 fades it. */
void as_focus_ring(AsRect r, float radius, float amount);
/* Returns the animated focus amount (0..1) for an id; most components call this for you. */
float as_focus_anim(AsId id, bool focused);
void as_divider(float x, float y, float w);

/* ------------------------------------------------------------------ text helpers */
void as_section(AsRect r, const char *title, const char *trailing);  /* section header row */
/* Paragraph with **emphasis** spans drawn in `strong`. Returns height. */
float as_rich(AsType t, const char *s, float x, float y, float max_w, AsColor normal, AsColor strong);

/* ------------------------------------------------------------------ glyphs + hints */
/* PlayStation button glyph in a disc of diameter d, centred on (cx, cy). AS_CONFIRM/AS_BACK ok. */
void  as_glyph(AsButton b, float cx, float cy, float d);
float as_glyph_w(AsButton b, float d);
/* b2 = 0 means no second glyph (pair glyphs like L + R, or up + down with b = AS_UP). */
typedef struct AsHint { AsButton b, b2; const char *label; } AsHint;
/* Hint bar: right-aligned glyph + label pairs in r (usually the bottom AS_H_HINTS strip). */
/* Tapping a hint presses its button on the next frame (as_input_inject), so every action an app
 * handles with buttons is reachable by touch with no extra code. Returns the tapped button. */
AsButton as_hints(AsRect r, const AsHint *hints, int n);

/* ------------------------------------------------------------------ status */
/* Clock + battery, right-aligned at (right, cy). */
void as_status(float right, float cy);
void as_battery(float x, float cy, int percent, bool charging);

/* ------------------------------------------------------------------ buttons */
typedef enum {
    AS_BTN_PRIMARY,    /* one per screen: the thing you came to do (Play, Resume) */
    AS_BTN_SECONDARY,  /* raised keycap */
    AS_BTN_QUIET,      /* text only until focused (Not now, Cancel) */
    AS_BTN_DANGER      /* destructive; only ever inside a confirmation */
} AsButtonKind;

typedef struct AsButtonSpec {
    const char *label;
    AsIcon icon;        /* optional leading icon */
    AsButton glyph;     /* optional leading button glyph; 0 or AS_NO_BTN for none */
    AsButtonKind kind;
    bool disabled;
    bool small;
} AsButtonSpec;
/* Natural width for a spec (to size rects before drawing). */
float as_button_w(const AsButtonSpec *b);
AsGesture as_button(AsId id, AsRect r, const AsButtonSpec *b, bool focused);
/* Round icon button (transport controls, toolbars). `big` = primary filled disc. */
AsGesture as_icon_button(AsId id, float cx, float cy, float d, AsIcon icon, bool big, bool focused);

/* ------------------------------------------------------------------ selection controls */
AsGesture as_toggle(AsId id, float x, float cy, bool on);              /* 56 x 32, right edge at x */
#define AS_TOGGLE_W 56.0f
/* Sunken segmented control: the selected segment is a raised keycap inside the well. */
/* Returns the tapped segment, or -1. */
int  as_segmented(AsId id, AsRect r, const char *const *labels, int n, int selected, bool focused);
/* Filter chip. selected = accent dot + accent text; focused = ring. */
float as_chip_w(const char *label);
AsGesture as_chip(AsId id, AsRect r, const char *label, bool selected, bool focused);
/* Shoulder tabs: L glyph, labels, R glyph. Selected tab has an accent pill beneath. Tapping a
 * label returns its index; tapping L / R presses them. Returns -1 when nothing was tapped. */
int   as_tabs(AsId id, AsRect r, const char *const *labels, int n, int selected);

/* ------------------------------------------------------------------ values */
/* Slider in a sunken track; value 0..1. Shows a raised knob when focused or touched.
 * Touch anywhere on it to jump and drag to scrub; returns the (possibly new) value. */
float as_slider(AsId id, AsRect r, float value, bool focused);
/* Determinate progress (value 0..1) or indeterminate (value < 0). */
void as_progress(AsId id, AsRect r, float value);
/* Spinner: three soft dots breathing in sequence. */
void as_spinner(float cx, float cy, float size, AsColor c);
int  as_page_dots(float cx, float cy, int n, int current);   /* returns tapped dot or -1 */
/* Thin scroll indicator along the right edge of r. pos/visible/total in any unit. */
void as_scrollbar(AsRect r, float pos, float visible, float total);
void as_badge(float x, float cy, const char *text, bool accent, AsAlign al);  /* "NEW", "12" */

/* ------------------------------------------------------------------ lists */
typedef enum { AS_ACC_NONE, AS_ACC_CHEVRON, AS_ACC_VALUE, AS_ACC_CYCLE, AS_ACC_TOGGLE, AS_ACC_CHECK,
               AS_ACC_ICON   /* acc_icon in the accent colour (a favourite heart) */ } AsAccessory;
typedef struct AsRowSpec {
    AsIcon icon;
    const char *label;
    const char *detail;      /* second line under the label */
    const char *value;       /* right-hand value (VALUE / CYCLE) */
    AsAccessory acc;
    bool on;                 /* TOGGLE state, CHECK state */
    bool danger;
    bool disabled;
    bool selected;           /* "current": accent label + leading accent mark */
    AsIcon acc_icon;         /* ICON accessory */
    float icon_w;            /* icon slot width; 0 = a glyph (24). An avatar or thumbnail passes its size */
} AsRowSpec;
/* Which item of a collection was touched this frame (index -1 = none). */
typedef struct AsHit { int index; AsGesture gesture; } AsHit;

/* One row: a tappable strip; the focused (or pressed) row lifts as a keycap. */
AsGesture as_row(AsId id, AsRect r, const AsRowSpec *row, bool focused);
/* Grouped list in one raised card, rows separated by hairlines. Returns the height used.
 * Pass focused = -1 when the group does not have focus. `hit` (may be NULL) reports a touch. */
float as_group(AsId id, float x, float y, float w, const AsRowSpec *rows, int n, int focused, AsHit *hit);
float as_group_h(const AsRowSpec *rows, int n);

/* ------------------------------------------------------------------ content
 * Content brings the colour. Art is an AsImage you load (ideally baked round, see as_gfx.h);
 * when it is missing, Astro draws a placeholder from the title so every item still differs. */
typedef struct AsArt {
    const AsImage *image;    /* may be NULL */
    const char *title;       /* used for the placeholder and the caption */
    const char *meta;        /* caption second line */
    AsColor tint;            /* placeholder base colour; alpha 0 = derive from title */
    AsIcon mark;             /* placeholder emblem (system logo icon, music note...) */
    float progress;          /* > 0: a progress line along the art's foot (resume point), 0..1 */
    bool quiet;              /* placeholder: a plain neutral tile with the emblem centred, no
                              * colour or monogram (for art that is still loading) */
    float fade_in;           /* > 0: the image is still fading in over the placeholder, 1..0 */
} AsArt;

/* Art alone in r: image, or the placeholder (soft two-tone gradient + emblem + title), plus the
 * progress line when art->progress > 0. */
void as_art(AsRect r, float radius, const AsArt *art);
/* Where the art lands in r: images keep their aspect (fitted, centred, resting on the bottom). */
AsRect as_art_rect(AsRect r, const AsArt *art);
AsColor as_art_color(const AsArt *art);   /* image average or placeholder colour */
/* Cover card: art plus a caption beneath. Focus lifts and scales the art; the caption brightens.
 * r covers art + caption; art is square unless aspect != 1 (w/h, e.g. 0.75 for box art). */
AsGesture as_cover(AsId id, AsRect r, float aspect, const AsArt *art, bool focused);
/* Launcher tile: a raised tile carrying the content colour as a soft wash, an emblem and a name. */
AsGesture as_tile(AsId id, AsRect r, const AsArt *art, const char *count, bool focused);

/* Horizontal shelf with gliding scroll; drag to scroll, fling to coast with momentum.
 * Draws the items you supply via callback (which returns the item's gesture) so the shelf owns
 * spacing, scrolling, clipping and touch, and you own the content. Returns the touched item. */
typedef AsGesture (*AsShelfItemFn)(int index, AsRect r, bool focused, void *user);
AsHit as_shelf(AsId id, AsRect r, AsList *list, float item_w, float gap, bool focused,
               AsShelfItemFn draw, void *user);

/* ------------------------------------------------------------------ media */
typedef struct AsTransport { bool playing, shuffle, repeat; int focus; /* -1 none, 0..4 */ } AsTransport;
/* shuffle · previous · play/pause · next · repeat, centred in r. Returns the tapped button
 * (0..4) or -1. */
int   as_transport(AsId id, AsRect r, const AsTransport *t);
/* Seek bar with elapsed / remaining under it. Drag to scrub; returns the (possibly new) position. */
float as_seek(AsId id, AsRect r, float pos_s, float len_s, bool focused);
/* Mini player strip: small art, title / artist, play state, progress hairline. Tap to open. */
AsGesture as_mini_player(AsId id, AsRect r, const AsArt *art, bool playing, float progress, bool focused);
/* The same, with button glyphs beside the play state saying what opens the full player (for
 * targets without touch, where the strip can't be tapped): one button, or a pair pressed together
 * such as L + R. AS_NO_BTN for none. */
AsGesture as_mini_player_glyph(AsId id, AsRect r, const AsArt *art, bool playing, float progress, bool focused,
                               AsButton glyph, AsButton glyph2);
void as_format_time(char *out, size_t n, float seconds);

/* ------------------------------------------------------------------ overlays */
void  as_scrim(float amount);
/* Sheet rising from the bottom edge (or centred when centered = true). open 0..1 animates it.
 * Touches on the sheet never reach what's underneath. Returns the content rect inside the
 * sheet's padding. */
AsRect as_sheet(AsRect r, float open, bool centered);
/* Confirmation dialog. Buttons are drawn for you; `focus` 0 = cancel, 1 = confirm.
 * Destructive dialogs must start with focus on Cancel. Tapping outside cancels.
 * Returns the tapped choice: 0 cancel, 1 confirm, -1 nothing. */
typedef struct AsDialog {
    const char *title, *body;
    const char *cancel, *confirm;
    bool destructive;
    int focus;
} AsDialog;
int  as_dialog(AsId id, const AsDialog *d, float open);
/* Toast at the top centre: icon + one line. Appears via as_toast_show(), auto-dismisses;
 * tap to dismiss early. */
typedef enum { AS_TOAST_INFO, AS_TOAST_SUCCESS, AS_TOAST_ERROR } AsToastKind;
void as_toast_show(AsToastKind kind, const char *text);
void as_toast_draw(void);
/* Empty state: emblem, title, one line saying what to do, and the action's glyph. Tapping the
 * action presses its glyph's button (like a hint) and returns AS_G_TAP. */
AsGesture as_empty(AsRect r, AsIcon icon, const char *title, const char *line, AsButton glyph, const char *action);
