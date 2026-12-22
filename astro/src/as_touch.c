/* Astro touch: a one-finger gesture recogniser with immediate-mode hit testing.
 *
 * Frame N:   the finger lands. Components register rects during the frame (as_touch_item /
 *            as_touch_scroll / as_touch_block); the last one under the finger is topmost.
 * Frame N+1: the update resolves the owner, then tracks movement: tap, long press, drag,
 *            scroll (with fling + snap) or swipe. Events are visible to components for the frame
 *            they happen in.
 *
 * Feel details that matter on the glass:
 *   - a scroll is anchored where it is recognised, so content never jumps by the slop distance
 *   - release velocity comes from the last ~100 ms of samples, not a per-frame average: the
 *     panel samples out of step with the display, and a finger that stops before lifting
 *     should not fling
 *   - a fling coasts with free momentum (velocity decays exponentially, like iOS) and comes to
 *     rest wherever it slows down: no snapping to items. It bounces softly at the ends.
 *   - touching coasting content stops it, without tapping what is under the finger
 *   - the panel samples out of step with the display; a frame that sees no new sample predicts
 *     the finger from its speed instead of holding still, so drags don't judder
 *   - inside scroll regions the pressed look waits PRESS_DELAY, so drags never flash it */
#include "astro/as_input.h"
#include "astro/as_gfx.h"
#include <math.h>
#include <string.h>

#define PRESS_DELAY 0.15f   /* s: pressed look inside a scroll region waits this long */
#define TAP_FLASH   0.12f   /* s: a tap shorter than the delay still shows the press briefly */
#define MIN_PRESS   0.10f   /* s: every tap shows its pressed look for at least this long */
#define VEL_WINDOW  0.10f   /* s: release velocity is measured over this much history */
#define MOMENTUM    0.325f  /* s: coasting velocity decays by e every MOMENTUM (distance = v * MOMENTUM) */
#define REST_SPEED  12.f    /* px/s: coasting below this comes to rest */
#define BOUNCE_V    5.f     /* units/s: the most speed carried into the bounce at an end */
#define PREDICT_MAX (1.f / 30.f)   /* s: never predict the finger further ahead than this */
#define HIST 16

typedef enum { PH_IDLE, PH_PENDING, PH_DRAG, PH_SCROLL, PH_SWIPE, PH_LONG, PH_DEAD } Phase;

typedef struct Cand { AsId id; AsRect r; unsigned flags; bool set; } Cand;
typedef struct Sample { float x, y, t; } Sample;

static struct {
    Phase ph;
    float sx, sy, t;         /* start, time since touch-down */
    float rx, ry;            /* latest raw sample */
    float x, y;              /* presented finger: raw, or predicted on a frame with no new sample */
    double last_ts; float st, since;   /* last sample's timestamp; its time on our clock; time since */
    float ax, ay;            /* where the scroll was recognised (its anchor) */
    float vx, vy;            /* release velocity, px/s */
    Sample hist[HIST]; int nhist, hhead;
    bool resolving;          /* this frame is the touch-down frame: registrations are candidates */
    Cand item, sh, sv;       /* candidates: topmost item, horizontal and vertical scroll regions */
    Cand owner;              /* resolved item */
    bool owner_in_scroll;    /* the owner sits on a scroll region: delay its pressed look */
    AsId sh_id, sv_id;       /* resolved scroll regions */
    AsId scroll_id; bool scroll_base_set; float scroll_base;
    /* per-frame events */
    AsId tap_id, long_id, fling_id;
    float fling_v;
    AsId flash_id; float flash_t;
    /* momentum: one region coasts at a time */
    AsId mom_id; float mom_x, mom_v; AsRect mom_r; uint32_t mom_frame;
    bool caught;             /* this touch landed on coasting content: it stops it and taps nothing */
    uint32_t frame;
    int swipe;
    bool touch_mode;
    float vis;
} G = { .vis = 1.f };

static AsRect hit_rect(AsRect r) {
    float w = AS_MAX(r.w, AS_TOUCH_MIN), h = AS_MAX(r.h, AS_TOUCH_MIN);
    return as_center(r, w, h);
}

static void hist_push(float x, float y, float t) {
    G.hist[G.hhead] = (Sample){ x, y, t };
    G.hhead = (G.hhead + 1) % HIST;
    if (G.nhist < HIST) G.nhist++;
}
/* Velocity over the last VEL_WINDOW: newest sample minus the oldest one inside the window. */
static void hist_velocity(float *vx, float *vy) {
    *vx = *vy = 0;
    if (G.nhist < 2) return;
    const Sample *n = &G.hist[(G.hhead + HIST - 1) % HIST], *o = n;
    for (int i = 1; i < G.nhist; i++) {
        const Sample *s = &G.hist[(G.hhead + HIST - 1 - i) % HIST];
        if (n->t - s->t > VEL_WINDOW) break;
        o = s;
    }
    float span = n->t - o->t;
    if (span < 1.f / 120.f) return;
    *vx = (n->x - o->x) / span;
    *vy = (n->y - o->y) / span;
}

/* Called from as_input_update() after the platform has filled in->front. */
void as__touch_update(const AsInput *in, float dt, bool buttons_used) {
    /* resolve the frame the finger landed on */
    if (G.resolving) {
        G.resolving = false;
        G.owner = G.item;
        if (G.caught) memset(&G.owner, 0, sizeof(G.owner));
        G.sh_id = G.sh.set ? G.sh.id : 0;
        G.sv_id = G.sv.set ? G.sv.id : 0;
        G.owner_in_scroll = G.sh_id || G.sv_id;
        if (G.owner.set && (G.owner.flags & AS_TOUCH_DRAG) && G.ph == PH_PENDING) G.ph = PH_DRAG;
    }
    G.tap_id = G.long_id = G.fling_id = 0;
    G.swipe = 0;
    G.frame++;
    if (G.flash_t > 0 && (G.flash_t -= dt) <= 0) G.flash_id = 0;

    const AsTouch *f = &in->front;
    if (f->tapped) {
        G.ph = PH_PENDING;
        G.sx = G.x = G.rx = G.ax = f->x; G.sy = G.y = G.ry = G.ay = f->y;
        G.vx = G.vy = 0; G.t = 0;
        G.last_ts = f->t; G.st = 0; G.since = 0;
        G.caught = G.mom_id && as_contains(G.mom_r, f->x, f->y);
        if (G.caught) G.mom_id = 0;   /* the finger stops coasting content where it is */
        G.nhist = 0; G.hhead = 0;
        hist_push(f->x, f->y, 0);
        G.resolving = true;
        memset(&G.item, 0, sizeof(G.item)); memset(&G.sh, 0, sizeof(G.sh)); memset(&G.sv, 0, sizeof(G.sv));
        memset(&G.owner, 0, sizeof(G.owner));
        G.owner_in_scroll = false;
        G.sh_id = G.sv_id = 0;
        G.scroll_id = 0; G.scroll_base_set = false;
        G.flash_id = 0; G.flash_t = 0;
        G.touch_mode = true;
    } else if (f->down && G.ph != PH_IDLE) {
        G.t += dt;
        bool fresh = f->t == 0 || f->t != G.last_ts || f->x != G.rx || f->y != G.ry;
        if (fresh) {
            /* sample time on our clock: from the panel's timestamps when it has them */
            G.st = (f->t != 0 && G.last_ts != 0) ? G.st + (float)(f->t - G.last_ts) : G.t;
            G.last_ts = f->t; G.since = 0;
            G.rx = f->x; G.ry = f->y;
            hist_push(G.rx, G.ry, G.st);
            hist_velocity(&G.vx, &G.vy);
            G.x = G.rx; G.y = G.ry;
        } else {
            /* no new sample this frame: carry the finger on at its speed rather than stall */
            G.since += dt;
            float ahead = AS_MIN(G.since, PREDICT_MAX);
            G.x = G.rx + G.vx * ahead; G.y = G.ry + G.vy * ahead;
        }
        float dx = G.rx - G.sx, dy = G.ry - G.sy;
        if (G.ph == PH_PENDING) {
            if (sqrtf(dx * dx + dy * dy) > AS_TOUCH_SLOP) {
                bool horiz = fabsf(dx) > fabsf(dy);
                if (horiz && G.sh_id) { G.ph = PH_SCROLL; G.scroll_id = G.sh_id; }
                else if (!horiz && G.sv_id) { G.ph = PH_SCROLL; G.scroll_id = G.sv_id; }
                else if (horiz) G.ph = PH_SWIPE;
                else G.ph = PH_DEAD;
                /* content starts moving from here, with the finger: no catch-up jump */
                G.ax = G.x; G.ay = G.y;
            } else if (G.t >= AS_TOUCH_LONG && G.owner.set) {
                G.ph = PH_LONG;
                G.long_id = G.owner.id;
            }
        }
    } else if (f->released || (!f->down && G.ph != PH_IDLE)) {
        float dx = G.rx - G.sx, dy = G.ry - G.sy;
        /* release speed is the last measured one; a finger that paused already reported still
         * samples while it held (the panel keeps sampling), so it reads as still */
        if (G.ph == PH_PENDING && G.owner.set && as_contains(as_grow(hit_rect(G.owner.r), AS_TOUCH_SLOP), G.rx, G.ry)) {
            G.tap_id = G.owner.id;
            /* a quick tap still reads: press visibly, then spring back to rest */
            float shown = G.owner_in_scroll ? G.t - PRESS_DELAY : G.t;
            float need = G.owner_in_scroll ? TAP_FLASH : MIN_PRESS;
            if (shown < need) { G.flash_id = G.owner.id; G.flash_t = need - AS_MAX(shown, 0.f); }
        } else if (G.ph == PH_SCROLL) {
            G.fling_id = G.scroll_id;
            G.fling_v = G.scroll_id == G.sh_id ? G.vx : G.vy;
        } else if (G.ph == PH_SWIPE) {
            if ((fabsf(dx) > 64 || fabsf(G.vx) > 500) && fabsf(dx) > fabsf(dy) * 1.5f) G.swipe = dx < 0 ? 1 : -1;
        }
        G.ph = PH_IDLE;
    }
    if (buttons_used) G.touch_mode = false;
    /* focus edges fade out quickly when touch takes over and back in when buttons do */
    float target = G.touch_mode ? 0.f : 1.f, k = 1.f - expf(-18.f * dt);
    G.vis += (target - G.vis) * (dt > 0 ? k : 1.f);
    if (fabsf(G.vis - target) < 0.01f) G.vis = target;
}

static void candidate(Cand *c, AsId id, AsRect r, unsigned flags) {
    if (!G.resolving) return;
    if (!as_contains(r, G.sx, G.sy)) return;
    /* the part of an item that's clipped off isn't there to tap: a cover scrolled up under a
     * header must not take a tap meant for the chips above it */
    if (!as_clip_contains(G.sx, G.sy)) return;
    c->id = id; c->r = r; c->flags = flags; c->set = true;
}

AsGesture as_touch_item(AsId id, AsRect r, unsigned flags) {
    candidate(&G.item, id, hit_rect(r), flags);
    if (G.tap_id == id) return AS_G_TAP;
    if (G.long_id == id) return AS_G_LONG_PRESS;
    return AS_G_NONE;
}

AsGesture as_touch_block(AsId id, AsRect r) {
    if (G.resolving && as_contains(r, G.sx, G.sy)) {
        /* a blocker hides everything beneath it, scroll regions included */
        G.item = (Cand){ id, r, 0, true };
        memset(&G.sh, 0, sizeof(G.sh)); memset(&G.sv, 0, sizeof(G.sv));
    }
    return G.tap_id == id ? AS_G_TAP : AS_G_NONE;
}

bool as_touch_pressed(AsId id) {
    if (!id) return false;
    if (G.flash_id == id) return true;
    if (!G.owner.set || G.owner.id != id) return false;
    if (G.ph == PH_LONG || G.ph == PH_DRAG) return true;
    return G.ph == PH_PENDING && (!G.owner_in_scroll || G.t >= PRESS_DELAY);
}

bool as_touch_drag(AsId id, float *x, float *y) {
    bool on = G.owner.set && G.owner.id == id && G.ph == PH_DRAG;
    if (on) { if (x) *x = G.x; if (y) *y = G.y; }
    return on;
}

bool as_touch_scrolling(AsId id) {
    return id && ((G.ph == PH_SCROLL && G.scroll_id == id) || G.mom_id == id);
}

float as_touch_scroll(AsId id, AsRect r, bool horizontal, float *target, float unit, float max_units) {
    AsId sp = as_idx(id, 0x5c);
    max_units = AS_MAX(0.f, max_units);
    /* nothing to scroll: leave the drag free to become a swipe */
    if (max_units > 0) candidate(horizontal ? &G.sh : &G.sv, id, r, 0);
    if (unit <= 0) return as_spring(sp, *target, AS_SPRING_GLIDE);
    if (G.ph == PH_SCROLL && G.scroll_id == id) {
        if (!G.scroll_base_set) { G.scroll_base = *target; G.scroll_base_set = true; }
        float d = horizontal ? G.x - G.ax : G.y - G.ay;
        float v = G.scroll_base - d / unit;
        /* rubber band past the ends: resistance grows the further you pull */
        if (v < 0) v = -(1.f - 1.f / (1.f - v * 0.6f)) / 0.6f * 0.5f;
        if (v > max_units) { float o = v - max_units; v = max_units + (1.f - 1.f / (1.f + o * 0.6f)) / 0.6f * 0.5f; }
        *target = v;
        as_spring_set(sp, v);   /* follow the finger 1:1 */
        return v;
    }
    if (G.fling_id == id) {
        float from = *target, vu = -G.fling_v / unit;
        if (from < 0 || from > max_units) {
            *target = AS_CLAMP(from, 0.f, max_units);   /* released past an end: settle back */
            as_spring_set(sp, from);
        } else if (fabsf(vu) * unit > REST_SPEED) {
            G.mom_id = id; G.mom_x = from; G.mom_v = vu; G.mom_r = r; G.mom_frame = G.frame - 1;
        }
    }
    if (G.mom_id == id && *target != G.mom_x) G.mom_id = 0;   /* buttons took over: glide there */
    if (G.mom_id == id) {
        if (G.mom_frame != G.frame) {   /* integrate once per frame */
            G.mom_frame = G.frame;
            float dt = as_dt(), decay = expf(-dt / MOMENTUM);
            /* exact integral of an exponentially decaying velocity over the frame */
            G.mom_x += G.mom_v * MOMENTUM * (1.f - decay);
            G.mom_v *= decay;
            if (G.mom_x < 0 || G.mom_x > max_units) {
                /* reached an end: bounce softly against it and settle */
                float edge = AS_CLAMP(G.mom_x, 0.f, max_units);
                as_spring_kick(sp, edge, AS_CLAMP(G.mom_v, -BOUNCE_V, BOUNCE_V));
                *target = edge;
                G.mom_id = 0;
                return as_spring(sp, *target, AS_SPRING_GLIDE);
            }
            if (fabsf(G.mom_v) * unit < REST_SPEED) G.mom_id = 0;   /* comes to rest right here */
        }
        G.mom_r = r;
        *target = G.mom_x;
        as_spring_set(sp, G.mom_x);
        return G.mom_x;
    }
    return as_spring(sp, *target, AS_SPRING_GLIDE);
}

int as_swipe(void) { return G.swipe; }
int as_swipe_in(AsRect r) { return G.swipe && as_contains(r, G.sx, G.sy) ? G.swipe : 0; }
bool as_touch_mode(void) { return G.touch_mode; }
float as_focus_visibility(void) { return G.vis; }
