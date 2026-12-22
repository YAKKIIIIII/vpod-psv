#include "astro/as_input.h"
#include <math.h>
#include <string.h>

#define BIT(b) (1u << (b))
#define REPEAT_DELAY 0.34f
#define REPEAT_RATE  0.072f
#define REPEAT_FAST  0.040f    /* after holding for a while, lists accelerate */
#define STICK_DEAD   0.24f
#define STICK_DPAD   0.55f

static AsInput g_in;
static float g_hold_t[AS_BTN_COUNT], g_rep_t[AS_BTN_COUNT];
static bool g_confirm_cross = true;
static bool g_consumed;
static uint32_t g_inject;
void as__touch_update(const AsInput *in, float dt, bool buttons_used);
void as_input_inject(AsButton b) { b = as_resolve(b); if (b >= 0 && b < AS_BTN_COUNT) g_inject |= BIT(b); }

static float dead(float v) {
    float a = fabsf(v);
    if (a < STICK_DEAD) return 0;
    return (v < 0 ? -1.f : 1.f) * (a - STICK_DEAD) / (1.f - STICK_DEAD);
}

void as_input_update(AsInput *in, uint32_t held, float lx, float ly, float rx, float ry, float dt) {
    in->lx = dead(lx); in->ly = dead(ly); in->rx = dead(rx); in->ry = dead(ry);
    in->buttons = held;   /* the real buttons, for games: no stick, no injected presses */
    /* left stick doubles as the D-pad */
    if (lx < -STICK_DPAD) held |= BIT(AS_LEFT);
    if (lx > STICK_DPAD) held |= BIT(AS_RIGHT);
    if (ly < -STICK_DPAD) held |= BIT(AS_UP);
    if (ly > STICK_DPAD) held |= BIT(AS_DOWN);

    uint32_t real = held;
    held |= g_inject;   /* tapped hints press their button for exactly one frame */
    uint32_t injected = g_inject;
    g_inject = 0;
    uint32_t prev = in->held;
    in->held = held;
    in->pressed = held & ~prev;
    in->pressed |= injected;
    in->released = prev & ~held;
    in->nav = in->pressed;
    static const AsButton rep[] = { AS_UP, AS_DOWN, AS_LEFT, AS_RIGHT, AS_L, AS_R };
    for (size_t i = 0; i < AS_LEN(rep); i++) {
        AsButton b = rep[i];
        if (!(held & BIT(b))) { g_hold_t[b] = 0; g_rep_t[b] = 0; continue; }
        if (in->pressed & BIT(b)) { g_hold_t[b] = 0; g_rep_t[b] = REPEAT_DELAY; continue; }
        g_hold_t[b] += dt;
        g_rep_t[b] -= dt;
        if (g_rep_t[b] <= 0) {
            in->nav |= BIT(b);
            g_rep_t[b] += g_hold_t[b] > 1.6f ? REPEAT_FAST : REPEAT_RATE;
        }
    }
    /* input mode: touch until a real button is pressed. The first D-pad press after touching
     * only brings the focus edge back; it doesn't move focus, so you never lose your place. */
    bool was_touch = as_touch_mode();
    bool buttons_used = (in->pressed & real) != 0;
    as__touch_update(in, dt, buttons_used);
    if (was_touch && buttons_used) {
        uint32_t dirs = BIT(AS_UP) | BIT(AS_DOWN) | BIT(AS_LEFT) | BIT(AS_RIGHT);
        in->pressed &= ~dirs;
        in->nav &= ~dirs;
    }
    g_consumed = false;
    if (in != &g_in) g_in = *in;
}

const AsInput *as_in(void) { return &g_in; }
AsInput *as_in_mut(void) { return &g_in; }

void as_set_confirm_cross(bool cross) { g_confirm_cross = cross; }
AsButton as_confirm_btn(void) { return g_confirm_cross ? AS_CROSS : AS_CIRCLE; }
AsButton as_back_btn(void) { return g_confirm_cross ? AS_CIRCLE : AS_CROSS; }
AsButton as_resolve(AsButton b) {
    if (b == AS_CONFIRM) return as_confirm_btn();
    if (b == AS_BACK) return as_back_btn();
    return b;
}

bool as_pressed(AsButton b) { b = as_resolve(b); return !g_consumed && b >= 0 && b < AS_BTN_COUNT && (g_in.pressed & BIT(b)); }
bool as_held(AsButton b) { b = as_resolve(b); return !g_consumed && b >= 0 && b < AS_BTN_COUNT && (g_in.held & BIT(b)); }
bool as_nav(AsButton b) { b = as_resolve(b); return !g_consumed && b >= 0 && b < AS_BTN_COUNT && (g_in.nav & BIT(b)); }
void as_input_consume(void) { g_consumed = true; }

/* ------------------------------------------------------------------ focus models */
static void follow(float *target, int index, float visible, int count) {
    /* keep one item of context above / below focus when there is room */
    float pad = visible >= 4 ? 1.f : 0.f;
    if (index - pad < *target) *target = index - pad;
    if (index + 1 + pad > *target + visible) *target = index + 1 + pad - visible;
    float max = AS_MAX(0.f, count - visible);
    *target = AS_CLAMP(*target, 0.f, max);
}

void as_list_focus(AsList *l, int index, float visible) {
    if (l->count <= 0) return;
    l->index = AS_CLAMP(index, 0, l->count - 1);
    follow(&l->scroll_target, l->index, visible, l->count);
}

void as_grid_focus(AsGrid *g, int index, float visible_rows) {
    if (g->count <= 0 || g->cols <= 0) return;
    g->index = AS_CLAMP(index, 0, g->count - 1);
    int rows = (g->count + g->cols - 1) / g->cols;
    follow(&g->scroll_target, g->index / g->cols, visible_rows, rows);
}

void as_list_set(AsList *l, int count, int index) {
    l->count = count;
    l->index = count ? AS_CLAMP(index, 0, count - 1) : 0;
}

bool as_list_nav(AsList *l, bool horiz, float visible) {
    if (l->count <= 0) return false;
    int old = l->index;
    AsButton prev = horiz ? AS_LEFT : AS_UP, next = horiz ? AS_RIGHT : AS_DOWN;
    if (as_nav(prev)) {
        if (l->index > 0) l->index--;
        else if (l->wrap && as_pressed(prev)) l->index = l->count - 1;   /* wrap on a fresh press only */
    }
    if (as_nav(next)) {
        if (l->index < l->count - 1) l->index++;
        else if (l->wrap && as_pressed(next)) l->index = 0;
    }
    l->index = AS_CLAMP(l->index, 0, l->count - 1);
    follow(&l->scroll_target, l->index, visible, l->count);
    return l->index != old;
}

bool as_grid_nav(AsGrid *g, float visible_rows) {
    if (g->count <= 0 || g->cols <= 0) return false;
    int old = g->index, col = g->index % g->cols;
    if (as_nav(AS_LEFT) && col > 0) g->index--;
    if (as_nav(AS_RIGHT) && col < g->cols - 1 && g->index < g->count - 1) g->index++;
    if (as_nav(AS_UP) && g->index - g->cols >= 0) g->index -= g->cols;
    if (as_nav(AS_DOWN)) {
        if (g->index + g->cols < g->count) g->index += g->cols;
        else if (g->index / g->cols < (g->count - 1) / g->cols) g->index = g->count - 1;   /* ragged last row */
    }
    int rows = (g->count + g->cols - 1) / g->cols;
    follow(&g->scroll_target, g->index / g->cols, visible_rows, rows);
    return g->index != old;
}

int as_tabs_nav(int *index, int n, bool wrap) {
    if (n <= 0) return 0;
    int d = as_swipe();
    if (as_nav(AS_L)) d = -1;
    if (as_nav(AS_R)) d = 1;
    if (!d) return 0;
    int i = *index + d;
    if (i < 0) i = wrap ? n - 1 : 0;
    if (i >= n) i = wrap ? 0 : n - 1;
    if (i == *index) return 0;
    *index = i;
    return d;
}
