/* astro_touch_test: drives synthetic finger input through the real components, frame by frame, and
 * checks what they report. Exit status 1 on any failure.
 *
 *   ./build/astro_touch_test        (from the astro/ folder; needs the fonts in assets/) */
#include "astro/astro.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int g_fail, g_pass;
#define CHECK(cond, ...) do { if (cond) g_pass++; else { g_fail++; printf("  FAIL %s:%d  ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ---- harness ---------------------------------------------------------------------------- */
typedef void (*SceneFn)(void *ctx);
static bool g_down;
static uint32_t g_buttons;
static double g_ts;   /* panel timestamp for the next frame (0 = unknown, like the desktop) */

/* One frame: finger at (x, y) if down, buttons held, then the scene draws. */
static void frame(SceneFn scene, void *ctx, bool down, float x, float y) {
    AsInput *in = as_in_mut();
    in->front.tapped = down && !g_down;
    in->front.released = !down && g_down;
    in->front.down = down;
    if (down) { in->front.x = x; in->front.y = y; }
    in->front.t = g_ts;
    in->rear.down = in->rear.tapped = in->rear.released = false;
    g_down = down;
    as_input_update(in, g_buttons, 0, 0, 0, 0, 1.f / 60);
    as_motion_begin_frame(1.f / 60);
    as_gfx_begin_frame();
    scene(ctx);
    as_gfx_end_frame();
}
static void idle(SceneFn s, void *c, int n) { for (int i = 0; i < n; i++) frame(s, c, false, 0, 0); }
/* Finger down at a, (optionally) move to b over `steps` frames, hold `hold` frames, lift. */
static void gesture(SceneFn s, void *c, float ax, float ay, float bx, float by, int steps, int hold) {
    frame(s, c, true, ax, ay);
    for (int i = 1; i <= steps; i++) frame(s, c, true, ax + (bx - ax) * i / steps, ay + (by - ay) * i / steps);
    for (int i = 0; i < hold; i++) frame(s, c, true, bx, by);
    frame(s, c, false, bx, by);
}
static void tap(SceneFn s, void *c, float x, float y) { gesture(s, c, x, y, x, y, 0, 2); }

/* ---- scenes ------------------------------------------------------------------------------- */
typedef struct { int taps, longs, taps_b; AsRect r; } BtnCtx;
static void scene_button(void *p) {
    BtnCtx *c = p;
    AsButtonSpec b = { "Resume", NULL, AS_CONFIRM, AS_BTN_PRIMARY };
    AsGesture g = as_button(as_id("t.btn"), c->r, &b, false);
    if (g == AS_G_TAP) c->taps++;
    if (g == AS_G_LONG_PRESS) c->longs++;
}
static void scene_overlap(void *p) {   /* two buttons overlapping: the later one is on top */
    BtnCtx *c = p;
    AsButtonSpec b = { "Under", NULL, 0, AS_BTN_SECONDARY };
    if (as_button(as_id("t.under"), as_rect(100, 100, 200, 48), &b, false) == AS_G_TAP) c->taps++;
    if (as_button(as_id("t.over"), as_rect(200, 100, 200, 48), &b, false) == AS_G_TAP) c->taps_b++;
}
typedef struct { int taps; } IconCtx;
static void scene_icon(void *p) {
    IconCtx *c = p;
    if (as_icon_button(as_id("t.icon"), 400, 300, 32, as_icon_heart, false, false) == AS_G_TAP) c->taps++;
}
/* A transport-style button the app focuses when tapped (as the gallery does). */
typedef struct { bool focused; int taps; } FocusCtx;
static void scene_focus(void *p) {
    FocusCtx *c = p;
    if (as_icon_button(as_id("t.next"), 400, 300, 48, as_icon_next, false, c->focused) == AS_G_TAP) { c->taps++; c->focused = true; }
}
typedef struct { AsList list; AsHit last; int taps; } ShelfCtx;
static AsGesture shelf_item(int i, AsRect r, bool f, void *u) {
    (void)u;
    AsArt a = { NULL, "Item", NULL, as_hex(0x5D3B78), NULL };
    return as_cover(as_idx(as_id("t.cover"), i), r, 1.f, &a, f);
}
static void scene_shelf(void *p) {
    ShelfCtx *c = p;
    AsHit h = as_shelf(as_id("t.shelf"), as_rect(32, 200, 896, 160), &c->list, 104, 24, true, shelf_item, NULL);
    if (h.gesture == AS_G_TAP) { c->taps++; c->last = h; }
}
typedef struct { float v; } SliderCtx;
static void scene_slider(void *p) {
    SliderCtx *c = p;
    c->v = as_slider(as_id("t.slider"), as_rect(100, 200, 400, 24), c->v, false);
}
typedef struct { bool back_seen; } HintCtx;
static void scene_hints(void *p) {
    HintCtx *c = p;
    if (as_pressed(AS_BACK)) c->back_seen = true;
    AsHint h[] = { { AS_CONFIRM, 0, "Select" }, { AS_BACK, 0, "Back" } };
    as_hints(as_frame_hints(), h, 2);
}
typedef struct { int under_taps, result; } DialogCtx;
static void scene_dialog(void *p) {
    DialogCtx *c = p;
    AsButtonSpec b = { "Behind", NULL, 0, AS_BTN_SECONDARY };
    if (as_button(as_id("t.behind"), as_rect(32, 32, 160, 48), &b, false) == AS_G_TAP) c->under_taps++;
    AsDialog d = { "Delete?", "This can't be undone.", "Cancel", "Delete", true, 0 };
    int r = as_dialog(as_id("t.dialog"), &d, 1.f);
    if (r >= 0) c->result = r;
}
typedef struct { int tab, swipes; } SwipeCtx;
static void scene_swipe(void *p) {
    SwipeCtx *c = p;
    if (as_tabs_nav(&c->tab, 4, false)) c->swipes++;
    as_card(as_rect(32, 88, 896, 400));   /* no scroll regions: horizontal drags are swipes */
}
typedef struct { AsList list; } NavCtx;
static void scene_nav(void *p) {
    NavCtx *c = p;
    as_list_nav(&c->list, false, 6);
    AsRowSpec r = { NULL, "Row" };
    for (int i = 0; i < 6; i++) as_row(as_idx(as_id("t.row"), i), as_rect(32, 88 + i * 56, 400, 56), &r, i == c->list.index);
}
typedef struct { int tapped; } TabsCtx;
static void scene_tabs(void *p) {
    TabsCtx *c = p;
    static const char *const L[] = { "Home", "Games", "Music" };
    int t = as_tabs(as_id("t.tabs"), as_frame_top(), L, 3, 0);
    if (t >= 0) c->tapped = t;
}

/* ---- tests -------------------------------------------------------------------------------- */
int main(void) {
    setenv("ASTRO_SHOT", "1", 1);   /* hidden window */
    AsAppConfig cfg = { .title = "touch test" };
    if (!as_app_init(&cfg)) { printf("init failed (run from the astro/ folder)\n"); return 2; }

    printf("tap\n");
    { BtnCtx c = { .r = as_rect(100, 100, 160, 48) };
      idle(scene_button, &c, 2);
      tap(scene_button, &c, 150, 124);
      CHECK(c.taps == 1, "button tap fired %d times", c.taps);
      gesture(scene_button, &c, 150, 124, 156, 128, 3, 2);
      CHECK(c.taps == 2, "a wobble within the slop still taps (%d)", c.taps);
      gesture(scene_button, &c, 150, 124, 150, 124, 0, 40);
      CHECK(c.longs == 1 && c.taps == 2, "long press fires once and suppresses the tap (longs %d taps %d)", c.longs, c.taps);
      gesture(scene_button, &c, 150, 124, 150, 190, 6, 1);
      CHECK(c.taps == 2, "dragging off a button cancels its tap");
      tap(scene_button, &c, 600, 400);
      CHECK(c.taps == 2, "tapping empty space taps nothing"); }

    printf("hit area\n");
    { IconCtx c = { 0 };
      idle(scene_icon, &c, 2);
      tap(scene_icon, &c, 400 + 22, 300);   /* outside the 32 px disc, inside the 48 px target */
      CHECK(c.taps == 1, "32 px icon button has a 48 px target (%d)", c.taps);
      tap(scene_icon, &c, 400 + 30, 300);
      CHECK(c.taps == 1, "but not beyond it"); }

    printf("topmost wins\n");
    { BtnCtx c = { 0 };
      idle(scene_overlap, &c, 2);
      tap(scene_overlap, &c, 250, 124);
      CHECK(c.taps_b == 1 && c.taps == 0, "overlap: top %d, under %d", c.taps_b, c.taps); }

    printf("shelf\n");
    { ShelfCtx c = { 0 };
      as_list_set(&c.list, 12, 0);
      idle(scene_shelf, &c, 2);
      tap(scene_shelf, &c, 32 + 128 + 52, 252);   /* second cover */
      CHECK(c.taps == 1 && c.last.index == 1, "tap on a cover reports it (taps %d index %d)", c.taps, c.last.index);
      gesture(scene_shelf, &c, 600, 252, 450, 252, 12, 2);   /* slow drag left by 150 px */
      idle(scene_shelf, &c, 30);
      CHECK(c.taps == 1, "dragging a shelf never taps the cover under the finger");
      CHECK(c.list.scroll_target >= 1 && fabsf(c.list.scroll - c.list.scroll_target) < 0.001f,
            "drag scrolls and comes to rest where it slows, no snapping (target %.3f)", c.list.scroll_target);
      float before = c.list.scroll_target;
      gesture(scene_shelf, &c, 700, 252, 560, 252, 3, 0);    /* quick flick */
      idle(scene_shelf, &c, 30);
      CHECK(c.list.scroll_target > before + 1.5f, "fling coasts further than the finger moved (%.2f -> %.2f)", before, c.list.scroll_target);
      gesture(scene_shelf, &c, 300, 252, 900, 252, 10, 2);  /* drag far past the start */
      idle(scene_shelf, &c, 40);
      CHECK(c.list.scroll_target == 0, "rubber band settles back at the start (%.3f)", c.list.scroll_target); }

    printf("scroll feel\n");
    { ShelfCtx c = { 0 };
      as_list_set(&c.list, 12, 0);
      idle(scene_shelf, &c, 2);
      AsId cover2 = as_idx(as_id("t.cover"), 2);
      /* a slow drag starting on a cover, 2 px a frame */
      float x = 32 + 2 * 128 + 52, prev = c.list.scroll, worst = 0;
      bool flashed = false;
      frame(scene_shelf, &c, true, x, 252);
      for (int i = 1; i <= 40; i++) {
          frame(scene_shelf, &c, true, x - 2 * i, 252);
          if (as_touch_pressed(cover2)) flashed = true;
          worst = AS_MAX(worst, fabsf(c.list.scroll - prev) * 128);
          prev = c.list.scroll;
      }
      CHECK(worst <= 2.5f, "scrolling starts with the finger, no jump (largest step %.1f px)", worst);
      CHECK(!flashed, "starting a drag on a cover never shows its pressed look");
      /* stop, hold still, then lift: no coast */
      float at = c.list.scroll;
      for (int i = 0; i < 10; i++) frame(scene_shelf, &c, true, x - 80, 252);
      frame(scene_shelf, &c, false, x - 80, 252);
      CHECK(fabsf(c.list.scroll_target - at) < 0.01f, "a finger that stops before lifting doesn't fling (%.2f from %.2f)", c.list.scroll_target, at);
      idle(scene_shelf, &c, 60);

      /* a flick: the glide continues at the finger's speed and never overshoots its snap */
      as_list_set(&c.list, 12, 0); c.list.scroll_target = 0; idle(scene_shelf, &c, 60);
      frame(scene_shelf, &c, true, 700, 252);
      for (int i = 1; i <= 4; i++) frame(scene_shelf, &c, true, 700 - 12 * i, 252);   /* 720 px/s */
      float before = c.list.scroll;
      frame(scene_shelf, &c, false, 652, 252);
      float r0 = c.list.scroll;
      frame(scene_shelf, &c, false, 0, 0);
      float r1 = c.list.scroll;
      /* the finger moved 12 px a frame; the first glide frame should carry most of that speed */
      CHECK((r1 - r0) * 128 > 12 * 0.7f, "the glide picks up the finger's speed on release (%.1f px in the first frame)", (r1 - r0) * 128);
      CHECK(r0 >= before - 0.001f, "no snap back at the moment of release (%.3f -> %.3f)", before, r0);
      float peak = 0;
      for (int i = 0; i < 90; i++) { frame(scene_shelf, &c, false, 0, 0); peak = AS_MAX(peak, c.list.scroll); }
      CHECK(peak <= c.list.scroll_target + 0.01f, "the glide doesn't overshoot (peak %.3f, target %.3f)", peak, c.list.scroll_target);
      /* a hard flick toward the end: the glide stops at the end instead of bouncing past it */
      float maxu = 12 - (896 + 24) / 128.f;
      c.list.scroll_target = maxu - 1; idle(scene_shelf, &c, 60);   /* one item from the end */
      frame(scene_shelf, &c, true, 600, 252);
      frame(scene_shelf, &c, true, 510, 252);                          /* 90 px in one frame */
      frame(scene_shelf, &c, false, 510, 252);
      peak = 0;
      for (int i = 0; i < 90; i++) { frame(scene_shelf, &c, false, 0, 0); peak = AS_MAX(peak, c.list.scroll); }
      CHECK(c.list.scroll_target == maxu && peak <= maxu + 0.25f && fabsf(c.list.scroll - maxu) < 0.002f,
            "a hard fling bounces softly at the end and settles there (peak %.3f, end %.3f, now %.3f)", peak, maxu, c.list.scroll);

      /* a quick tap on a cover still shows the press, briefly */
      bool shown = false;
      AsId cover1 = as_idx(as_id("t.cover"), (int)floorf((128 + 52) / 128.f + c.list.scroll));
      frame(scene_shelf, &c, true, 32 + 128 + 52, 252);
      frame(scene_shelf, &c, true, 32 + 128 + 52, 252);
      shown |= as_touch_pressed(cover1);
      frame(scene_shelf, &c, false, 32 + 128 + 52, 252);
      shown |= as_touch_pressed(cover1);
      frame(scene_shelf, &c, false, 0, 0);
      shown |= as_touch_pressed(cover1);
      CHECK(shown, "a quick tap inside a shelf still flashes the pressed look");
      for (int i = 0; i < 10; i++) frame(scene_shelf, &c, false, 0, 0);
      CHECK(!as_touch_pressed(cover1), "and the flash ends"); }

    printf("momentum\n");
    { ShelfCtx c = { 0 };
      as_list_set(&c.list, 40, 0);   /* long shelf: room to coast */
      idle(scene_shelf, &c, 30);
      /* a 900 px/s flick travels about v x 0.325 s further, then rests (no snap) */
      frame(scene_shelf, &c, true, 700, 252);
      for (int i = 1; i <= 6; i++) frame(scene_shelf, &c, true, 700 - 15 * i, 252);
      frame(scene_shelf, &c, false, 610, 252);
      float rel = c.list.scroll;
      idle(scene_shelf, &c, 120);
      float coast = (c.list.scroll - rel) * 128;
      CHECK(coast > 900 * 0.325f * 0.8f && coast < 900 * 0.325f * 1.2f, "a flick coasts about speed x 0.325 s (%.0f px)", coast);
      CHECK(!as_touch_scrolling(as_idx(as_id("t.shelf"), 0x7c)), "and comes to rest");

      /* touching coasting content stops it, and doesn't tap the cover under the finger */
      frame(scene_shelf, &c, true, 700, 252);
      for (int i = 1; i <= 4; i++) frame(scene_shelf, &c, true, 700 - 40 * i, 252);
      frame(scene_shelf, &c, false, 540, 252);
      for (int i = 0; i < 6; i++) frame(scene_shelf, &c, false, 0, 0);
      int taps = c.taps;
      tap(scene_shelf, &c, 400, 252);
      float caught = c.list.scroll;
      idle(scene_shelf, &c, 30);
      CHECK(c.taps == taps, "a tap on coasting content doesn't open anything");
      CHECK(fabsf(c.list.scroll - caught) < 0.01f, "it stops the coast where it is (moved %.3f after)", c.list.scroll - caught);
      tap(scene_shelf, &c, 400, 252);
      CHECK(c.taps == taps + 1, "the next tap works normally"); }

    printf("sample timing\n");
    { ShelfCtx c = { 0 };
      as_list_set(&c.list, 40, 0);
      idle(scene_shelf, &c, 2);
      /* the panel runs out of step: every third frame sees no new sample, the next sees two
       * samples' worth of movement. The scroll should still move evenly. */
      g_ts = 1.0;
      float x = 800, prev, lo = 1e9f, hi = 0;
      frame(scene_shelf, &c, true, x, 252);
      for (int i = 1; i <= 8; i++) { g_ts += 1 / 60.0; x -= 6; frame(scene_shelf, &c, true, x, 252); }
      prev = c.list.scroll;
      for (int i = 0; i < 24; i++) {
          if (i % 3 != 2) { g_ts += 1 / 60.0; x -= 6; }   /* repeat: same sample, same timestamp */
          if (i % 3 == 0 && i) { g_ts += 1 / 60.0; x -= 6; }   /* catch-up frame */
          frame(scene_shelf, &c, true, x, 252);
          float st = (c.list.scroll - prev) * 128; prev = c.list.scroll;
          lo = AS_MIN(lo, st); hi = AS_MAX(hi, st);
      }
      frame(scene_shelf, &c, false, x, 252);
      g_ts = 0;
      CHECK(lo > 3.f && hi < 9.f, "drag stays smooth over repeated samples (steps %.1f..%.1f px, finger 6 px)", lo, hi);
      idle(scene_shelf, &c, 60); }

    printf("carousel\n");
    { ShelfCtx c = { 0 };
      as_list_set(&c.list, 12, 0);
      c.list.touch_selects = true;
      idle(scene_shelf, &c, 2);
      gesture(scene_shelf, &c, 800, 252, 100, 252, 30, 10);   /* drag all the way to the end */
      idle(scene_shelf, &c, 30);
      CHECK(c.list.index == 11, "touch scrolling a carousel carries the index to the end (%d)", c.list.index);
      gesture(scene_shelf, &c, 100, 252, 800, 252, 30, 10);
      idle(scene_shelf, &c, 30);
      CHECK(c.list.index == 0, "and back (%d)", c.list.index); }

    printf("states\n");
    { FocusCtx c = { false, 0 };
      AsId id = as_id("t.next");
      idle(scene_focus, &c, 2);
      /* a quick tap: one frame down */
      int pressed_frames = 0;
      frame(scene_focus, &c, true, 400, 300);
      frame(scene_focus, &c, false, 400, 300); pressed_frames += as_touch_pressed(id);
      for (int i = 0; i < 20; i++) { frame(scene_focus, &c, false, 0, 0); pressed_frames += as_touch_pressed(id); }
      CHECK(c.taps == 1 && pressed_frames >= 5, "a quick tap shows the press for at least 0.1 s (%d frames)", pressed_frames);
      CHECK(!as_touch_pressed(id), "then the press lets go");
      idle(scene_focus, &c, 30);
      CHECK(c.focused && as_focus_anim(id, true) < 0.02f, "a tapped control goes back to rest, not stuck lifted (%.2f)", as_focus_anim(id, true));
      g_buttons = 1u << AS_LEFT; frame(scene_focus, &c, false, 0, 0); g_buttons = 0; idle(scene_focus, &c, 40);
      CHECK(as_focus_anim(id, true) > 0.95f, "a D-pad press brings its focused look back (%.2f)", as_focus_anim(id, true)); }

    printf("slider\n");
    { SliderCtx c = { 0.5f };
      idle(scene_slider, &c, 2);
      gesture(scene_slider, &c, 400, 212, 400, 212, 0, 2);
      CHECK(fabsf(c.v - 0.75f) < 0.01f, "touch jumps to the finger (%.3f)", c.v);
      gesture(scene_slider, &c, 400, 212, 200, 212, 8, 1);
      CHECK(fabsf(c.v - 0.25f) < 0.01f, "drag scrubs (%.3f)", c.v);
      gesture(scene_slider, &c, 200, 212, 700, 212, 8, 1);
      CHECK(c.v == 1.f, "clamped at the end (%.3f)", c.v); }

    printf("hints\n");
    { HintCtx c = { false };
      idle(scene_hints, &c, 2);
      AsRect hb = as_frame_hints();
      tap(scene_hints, &c, as_right(hb) - 16, as_cy(hb));   /* "Back" label */
      idle(scene_hints, &c, 1);
      CHECK(c.back_seen, "tapping a hint presses its button");
      CHECK(as_touch_mode(), "an injected press keeps touch mode"); }

    printf("dialog\n");
    { DialogCtx c = { 0, -1 };
      idle(scene_dialog, &c, 2);
      tap(scene_dialog, &c, 100, 56);   /* the button behind the scrim */
      CHECK(c.under_taps == 0, "the scrim blocks touches to the screen behind");
      CHECK(c.result == 0, "tapping outside the dialog cancels (%d)", c.result); }

    printf("swipe\n");
    { SwipeCtx c = { 1, 0 };
      idle(scene_swipe, &c, 2);
      gesture(scene_swipe, &c, 700, 300, 520, 300, 4, 0);
      CHECK(c.tab == 2, "swipe left moves to the next tab (%d)", c.tab);
      gesture(scene_swipe, &c, 300, 300, 480, 300, 4, 0);
      CHECK(c.tab == 1, "swipe right moves back (%d)", c.tab);
      gesture(scene_swipe, &c, 300, 300, 320, 400, 4, 0);
      CHECK(c.tab == 1, "a vertical drag is not a swipe"); }

    printf("tabs\n");
    { TabsCtx c = { -1 };
      idle(scene_tabs, &c, 2);
      /* L glyph 32 + 16 gap, "Home" label, 32 gap, then "Games" */
      float x = 32 + 32 + 16 + as_txt_w(AS_T_HEADING, "Home") + 32 + 10;
      tap(scene_tabs, &c, x, 40);
      CHECK(c.tapped == 1, "tapping a tab label selects it (%d)", c.tapped); }

    printf("modes\n");
    { NavCtx c = { 0 };
      as_list_set(&c.list, 6, 2);
      idle(scene_nav, &c, 2);
      tap(scene_nav, &c, 600, 500);
      idle(scene_nav, &c, 20);
      CHECK(as_touch_mode() && as_focus_visibility() < 0.05f, "touch hides focus rings (%.2f)", as_focus_visibility());
      g_buttons = 1u << AS_DOWN; frame(scene_nav, &c, false, 0, 0); g_buttons = 0; idle(scene_nav, &c, 1);
      CHECK(c.list.index == 2 && !as_touch_mode(), "first D-pad press only reveals focus (index %d)", c.list.index);
      g_buttons = 1u << AS_DOWN; frame(scene_nav, &c, false, 0, 0); g_buttons = 0; idle(scene_nav, &c, 20);
      CHECK(c.list.index == 3, "the next press moves (index %d)", c.list.index);
      CHECK(as_focus_visibility() > 0.95f, "rings are back (%.2f)", as_focus_visibility()); }

    printf("\n%d passed, %d failed\n", g_pass, g_fail);
    as_app_shutdown();
    return g_fail ? 1 : 0;
}
