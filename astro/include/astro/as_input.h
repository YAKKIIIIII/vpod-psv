/* as_input.h - input: buttons, key repeat, confirm/back resolution, touch gestures, and the
 * focus models (list, grid) that every Astro screen is built on.
 *
 * Astro is controller-first AND touch-native. Every screen works fully with either:
 *   buttons  D-pad moves focus, the face buttons act (grammar below)
 *   touch    tap acts, long press = options, drag scrolls with momentum, swipe switches tabs,
 *            tapping a hint in the hint bar presses that button
 * Both drive the same focus. While you touch, the focus edge hides; the first D-pad press
 * brings it back without moving, so you never lose your place.
 *
 * Grammar (every Astro app follows it, and the hint bar always says so):
 *   confirm (✕, or ○ on Japanese consoles) acts · back (the other one) goes back
 *   △ options for the focused thing · □ secondary action (favourite, queue)
 *   L / R switch tabs · Start opens the app menu · D-pad / left stick move focus */
#pragma once
#include "as_core.h"

typedef enum {
    AS_UP, AS_DOWN, AS_LEFT, AS_RIGHT,
    AS_CROSS, AS_CIRCLE, AS_SQUARE, AS_TRIANGLE,
    AS_L, AS_R, AS_SELECT, AS_START,
    AS_L2, AS_R2, AS_L3, AS_R3,       /* PlayStation TV with a DualShock */
    AS_BTN_COUNT,
    AS_CONFIRM = 100, AS_BACK = 101,  /* resolved to Cross/Circle by the console's region */
    AS_NO_BTN = -1
} AsButton;

typedef struct AsTouch {
    bool down, tapped, released;
    float x, y;
    double t;   /* when the panel took this sample, s, on any steady clock; 0 = unknown */
} AsTouch;

typedef struct AsInput {
    uint32_t held, pressed, released;  /* bit per AsButton; the left stick counts as the D-pad */
    uint32_t buttons;                  /* physical buttons only (no stick, no tapped hints): for games */
    uint32_t nav;                      /* pressed + auto-repeat (directions, L/R) */
    float lx, ly, rx, ry;              /* sticks, -1..1 with dead zone applied */
    AsTouch front, rear;               /* both in screen pixels */
    bool quit;
} AsInput;

/* Raw state comes from the platform layer (as_app.c); this adds repeat and the stick-as-D-pad. */
void           as_input_update(AsInput *in, uint32_t held, float lx, float ly, float rx, float ry, float dt);
const AsInput *as_in(void);
AsInput       *as_in_mut(void);

void     as_set_confirm_cross(bool cross);  /* from the system setting; apps may override */
AsButton as_confirm_btn(void);
AsButton as_back_btn(void);
AsButton as_resolve(AsButton b);            /* AS_CONFIRM/AS_BACK -> real button */

bool as_pressed(AsButton b);    /* this frame (no repeat) */
bool as_held(AsButton b);
bool as_nav(AsButton b);        /* pressed or auto-repeating: use for moving focus */
/* Swallow all input for the rest of the frame (a sheet that opened this frame, for example). */
void as_input_consume(void);

/* ------------------------------------------------------------------ touch + gestures
 * Front touch only (the rear panel stays raw in as_in()->rear for app-specific uses such as
 * hold-to-fast-forward). One finger is tracked.
 *
 * Immediate-mode hit testing: interactive things call as_touch_item() with their rect every
 * frame. The topmost (last registered) item under the finger when it lands owns the gesture.
 * Hit areas grow to at least AS_TOUCH_MIN square around their centre.
 *
 * A gesture starts PENDING. Moving past AS_TOUCH_SLOP turns it into a scroll (if a scroll region
 * along that axis is under the finger), a drag (if the item asked for AS_TOUCH_DRAG), or a swipe;
 * the pending tap is cancelled. Holding still for AS_TOUCH_LONG is a long press. */
#define AS_TOUCH_MIN  48.0f    /* minimum hit size, px */
#define AS_TOUCH_SLOP 12.0f    /* movement that turns a tap into a drag, px (~1.4 mm on the Vita) */
#define AS_TOUCH_LONG 0.45f    /* long-press time, s */

typedef enum { AS_G_NONE, AS_G_TAP, AS_G_LONG_PRESS } AsGesture;
enum { AS_TOUCH_DRAG = 1 };   /* item tracks the finger from touch-down (sliders) */

/* Register an interactive rect and get this frame's gesture for it. */
AsGesture as_touch_item(AsId id, AsRect r, unsigned flags);
/* Finger is down on this item and hasn't turned into a scroll (for pressed visuals). Inside a
 * scroll region the pressed look waits ~150 ms, so starting a drag never flashes it; a quick tap
 * still shows it briefly. */
bool as_touch_pressed(AsId id);
/* AS_TOUCH_DRAG items: true while the finger drags it; writes the finger position. */
bool as_touch_drag(AsId id, float *x, float *y);
/* Block touches from reaching anything registered earlier this frame inside r (sheets, scrims).
 * Returns AS_G_TAP when the blocker itself is tapped (e.g. tap outside a dialog to cancel). */
AsGesture as_touch_block(AsId id, AsRect r);
/* Scroll region: drag along the axis to scroll `*target` (in units of `unit` px, 0..max_units).
 * A fling coasts with free momentum and rests wherever it slows down (no snapping); it bounces
 * softly at the ends, and touching coasting content stops it. Owns the scroll animation too:
 * returns the position to draw this frame (1:1 under the finger, then the coast, or a glide to
 * *target when buttons move it). Call once per frame. */
float as_touch_scroll(AsId id, AsRect r, bool horizontal, float *target, float unit, float max_units);
/* True while touch is moving this scroll region: the finger drags it, or it is coasting. */
bool as_touch_scrolling(AsId id);
/* An unclaimed horizontal swipe this frame: +1 (finger moved left: next), -1 (previous), 0. */
int  as_swipe(void);
/* as_swipe, only for a swipe that began inside r (so a drag that misses a slider nearby doesn't count) */
int  as_swipe_in(AsRect r);
/* True while touch is the active input (focus edges hide). */
bool as_touch_mode(void);
/* 0..1, eased: how visible focus edges should be (1 = buttons, 0 = touch). */
float as_focus_visibility(void);
/* Press a button virtually on the next frame (tappable hints use this). */
void as_input_inject(AsButton b);

/* ------------------------------------------------------------------ focus models
 * A list: one index, a scroll offset that glides to keep focus in view, wrap optional.
 * Call as_list_nav() once per frame with the viewport size in items. */
typedef struct AsList {
    int count, index;
    float scroll;        /* in items, animated */
    float scroll_target;
    bool wrap;
    bool touch_selects;  /* touch scrolling carries the index along (carousels with page dots) */
} AsList;
/* Moves with up/down (or left/right when horizontal). Returns true if the index changed. */
bool as_list_nav(AsList *l, bool horizontal, float visible_items);
void as_list_set(AsList *l, int count, int index);
/* Move focus to index (a tap) and scroll it into view. */
void as_list_focus(AsList *l, int index, float visible_items);

/* A grid of `cols` columns. Left/right wrap within the row only when wrap_rows is set. */
typedef struct AsGrid {
    int count, cols, index;
    float scroll, scroll_target;   /* in rows */
} AsGrid;
bool as_grid_nav(AsGrid *g, float visible_rows);
void as_grid_focus(AsGrid *g, int index, float visible_rows);
static inline int as_grid_row(const AsGrid *g) { return g->cols ? g->index / g->cols : 0; }

/* Tabs: L / R (or a horizontal swipe) step through n tabs. Returns -1, 0 or +1. */
int as_tabs_nav(int *index, int n, bool wrap);
