/* Screen off + lock screen.
 *
 * The Vita's power button puts the whole console to sleep, which stops every app, so Mixtape offers
 * its own: SELECT (or the moon button on Now Playing) turns the screen off and the music keeps
 * playing. Touch is ignored while it's dark (pockets). Any button turns the screen back on,
 * straight to where you were (the press itself does nothing else).
 *
 * The lock screen below (the time, the cover, what's playing, ✕ play / pause, L / R previous /
 * next; START or the unlock pill goes back) is no longer on the way: only the screenshot harness
 * opens it. While the screen is off it's still drawn, without its controls, ten times a second:
 * on a PCH-1000 the system can light the screen on the first press without passing the press to
 * us, and a reporter saw a black screen there until a second press. Now that shows the time and
 * the song, and the next press opens the app.
 *
 * Lock screen: clock 72 px at y 88 · date 24 · cover 232 at x 32, y 216 · column x 296: title /
 * artist / seek / transport · unlock pill centred at y 488. */
#include "mixtape.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef __vita__
#include <psp2/power.h>
#include <psp2/rtc.h>
#elif defined(__psp__)
#include <psppower.h>
#include <psprtc.h>
#endif

enum { L_OFF, L_DARK, L_SHOWN };
static int g_state;
static float g_idle;
static uint32_t g_prev;     /* physical buttons last frame: a press is a button that wasn't held */
static bool g_settle;       /* woken: the app ignores input until every button is let go */
static int g_reassert;      /* frames left to repeat "display on" after a wake */
#define RELOCK_AFTER 10.f

static void display(bool on) {
#ifdef __vita__
    if (on) scePowerRequestDisplayOn(); else scePowerRequestDisplayOff();
#else
    /* (the PSP stays at 333 MHz: changing clocks while the GPU and Media Engine are busy is a
     * known way to destabilise a PSP, and a homebrew app can't switch the backlight off anyway) */
    (void)on;
#endif
}

bool mixtape_locked(void) { return g_state != L_OFF; }
bool mixtape_lock_dark(void) { return g_state == L_DARK; }

void mixtape_lock(void) {
    if (g_state != L_OFF) return;
    g_state = L_DARK;
    g_prev = as_in()->buttons;   /* SELECT is still down: it mustn't count as the press that wakes */
    display(false);
    as_input_consume();
}

static void unlock(void) {
    g_state = L_OFF;
    g_settle = true;   /* the waking button, held on, mustn't then seek or move anything */
    display(true);
    g_reassert = 10;   /* again for a few frames: one request may land while the panel is still turning off */
    as_input_consume();
}

/* Called every frame before the screens run. After a wake-up, nothing reaches the app until all
 * buttons are released and the sticks are back at rest. */
void mixtape_lock_settle(void) {
    if (g_reassert > 0 && g_state == L_OFF) { g_reassert--; if (g_reassert % 3 == 0) display(true); }
    if (!g_settle) return;
    const AsInput *in = as_in();
    bool sticks = fabsf(in->lx) > 0.f || fabsf(in->ly) > 0.f || fabsf(in->rx) > 0.f || fabsf(in->ry) > 0.f;
    if (in->buttons || sticks) as_input_consume();
    else g_settle = false;
}

static void wake(void) {
    g_state = L_SHOWN;
    g_idle = 0;
    display(true);
    as_input_consume();
}

void mixtape_lock_wake(void) { if (g_state != L_OFF) wake(); }
/* The system turned the display back on itself (back from LiveArea, a wake from standby): show
 * the app, not a dark lock screen. */
void mixtape_unlock(void) { if (g_state != L_OFF) unlock(); }

static void date_line(char *out, size_t n) {
    static const char *const DAYS[] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
    static const char *const MONTHS[] = { "January", "February", "March", "April", "May", "June", "July",
                                          "August", "September", "October", "November", "December" };
#ifdef __vita__
    SceDateTime t;
    sceRtcGetCurrentClockLocalTime(&t);
    int dow = sceRtcGetDayOfWeek(t.year, t.month, t.day);
    snprintf(out, n, "%s %d %s", DAYS[AS_CLAMP(dow, 0, 6)], t.day, MONTHS[AS_CLAMP(t.month - 1, 0, 11)]);
#elif defined(__psp__)
    ScePspDateTime t;
    sceRtcGetCurrentClockLocalTime(&t);
    int dow = sceRtcGetDayOfWeek(t.year, t.month, t.day);
    snprintf(out, n, "%s %d %s", DAYS[AS_CLAMP(dow, 0, 6)], t.day, MONTHS[AS_CLAMP(t.month - 1, 0, 11)]);
#else
    time_t now = time(NULL);
    struct tm *lt = localtime(&now);
    if (getenv("ASTRO_SHOT")) { snprintf(out, n, "Saturday 21 November"); return; }
    snprintf(out, n, "%s %d %s", DAYS[lt->tm_wday], lt->tm_mday, MONTHS[lt->tm_mon]);
#endif
}

static void lock_draw(bool live);

/* Runs instead of the app's screens while locked. */
void mixtape_lock_frame(void) {
    const AsInput *in = as_in();
    /* new presses from the physical buttons themselves (never the sticks or touch): Astro
     * swallows the first D-pad press after touch use (it only brings the focus ring back),
     * which mustn't stop a wake-up */
    uint32_t fresh = in->buttons & ~g_prev;
    g_prev = in->buttons;
    if (g_state == L_DARK) {
        /* dark: a button (not touch: pockets) turns it back on. The lock screen is drawn, without
         * its controls, in case the system lights the screen on its own (see the top) */
        if (fresh) { unlock(); as_clear(as_hex(0x000000)); return; }
        lock_draw(false);
        return;
    }
    /* lock screen */
    bool any = fresh || in->front.down;
    g_idle = any ? 0 : g_idle + as_dt();
    if (g_idle > RELOCK_AFTER) { g_state = L_DARK; display(false); return; }
    if (as_pressed(AS_START)) { unlock(); return; }
    if (as_pressed(AS_SELECT)) { g_state = L_DARK; display(false); as_input_consume(); return; }
    /* the lock screen ignores the sticks and the D-pad: nothing here seeks */
    if (as_pressed(AS_CONFIRM)) pl_toggle();
    if (as_pressed(AS_L)) pl_prev();
    if (as_pressed(AS_R)) pl_next();
    lock_draw(true);
}

/* live: the lock screen's touch controls and hints; not while dark (touch is ignored then) */
static void lock_draw(bool live) {
    const NowInfo *n = pl_now();
    AsArt art = { art_get('d', n->art_key), n->album, NULL, as_hexa(0, 0), as_icon_music };
    as_ambient(as_art_color(&art));
    as_backdrop();
    /* a touch on bare ground does nothing (and keeps the screen awake) */
    if (live) as_touch_block(as_id("lock.ground"), as_screen());

    AsRect body = as_frame_body();
    int h, m;
    as_local_time(&h, &m);
    char clock[16], date[64];
    if (as_clock_24h()) snprintf(clock, sizeof clock, "%d:%02d", h, m);
    else snprintf(clock, sizeof clock, "%d:%02d", h % 12 ? h % 12 : 12, m);
    date_line(date, sizeof date);
    as_text(clock, body.x, AS_U(4), 72, AS_W_SEMIBOLD, TH->text, AS_AL_LEFT);
#ifdef AS_PSP_SCALE
    float date_y = AS_U(15);   /* the clock's type doesn't halve on the PSP (72 -> 43 px): give the date room */
#else
    float date_y = AS_U(14);
#endif
    as_txt(AS_T_BODY, date, body.x, date_y, TH->text2, AS_AL_LEFT);
    as_battery(as_right(body) - AS_U(4), AS_U(5), as_battery_percent(NULL), false);

    if (pl_active()) {
        AsRect ar = as_rect(body.x, AS_U(21), AS_U(29), AS_U(29));
        as_elevation(ar, AS_R_LG, AS_ELEV_2);
        as_art(ar, AS_R_LG, &art);
        float x = body.x + AS_U(29) + AS_U(4), w = as_right(body) - x, y = AS_U(22);
        as_txt_fit(AS_T_TITLE, n->title, x, y, w, TH->text, AS_AL_LEFT);
        y += as_txt_h(AS_T_TITLE);
        as_txt_fit(AS_T_BODY, n->artist, x, y, w, TH->text2, AS_AL_LEFT);
        y += as_txt_h(AS_T_BODY) + AS_U(3);
        /* progress is shown, not draggable: a locked screen shouldn't scrub by accident */
        float len = (float)pl_len(), pos = (float)pl_pos();
        AsRect tr = as_rect(x, y + AS_U(1), w, AS_U(1));
        as_surface(tr, AS_HALF, AS_SUNKEN, 0);
        if (len > 0) as_fill(as_rect(tr.x, tr.y, roundf(AS_MAX(tr.h, tr.w * AS_CLAMP(pos / len, 0.f, 1.f))), tr.h), AS_HALF, TH->accent);
        char a[16], b[16];
        as_format_time(a, sizeof a, pos);
        as_format_time(b, sizeof b, len);
        as_txt(AS_T_META, a, x, y + AS_U(3), TH->text2, AS_AL_LEFT);
        as_txt(AS_T_META, b, as_right(tr), y + AS_U(3), TH->text2, AS_AL_RIGHT);
        y += AS_U(7);
        float cx = roundf(x + w * 0.5f), cy = y + AS_U(5);
        if (!live) return;   /* dark: the time and the song only */
        if (as_icon_button(as_id("lock.prev"), cx - AS_U(12), cy, AS_U(6), as_icon_prev, false, false) == AS_G_TAP) { g_idle = 0; pl_prev(); }
        if (as_icon_button(as_id("lock.play"), cx, cy, AS_U(8), pl_playing() ? as_icon_pause : as_icon_play, true, false) == AS_G_TAP) { g_idle = 0; pl_toggle(); }
        if (as_icon_button(as_id("lock.next"), cx + AS_U(12), cy, AS_U(6), as_icon_next, false, false) == AS_G_TAP) { g_idle = 0; pl_next(); }
    } else {
        as_txt(AS_T_HEADING, "Nothing playing", body.x, AS_U(24), TH->text2, AS_AL_LEFT);
    }
    if (!live) return;

    /* unlock pill: hold it (a pocket brush won't do it) */
#ifdef AS_PSP_SCALE
    const char *label = "Unlock";   /* no touchscreen: START is the only way, and the pill says so */
#else
    const char *label = "Hold to unlock";
#endif
    float gw = as_glyph_w(AS_START, AS_GLYPH);
    float pw = as_ceil8(AS_U(2) + gw + AS_U(1) + ceilf(as_txt_w(AS_T_LABEL, label)) + AS_U(3));
    AsRect pill = as_rect(roundf((AS_SCREEN_W - pw) * 0.5f), AS_U(55), pw, AS_U(6));
    AsId pid = as_id("lock.pill");
    AsGesture g = as_touch_item(pid, pill, 0);
    float press = as_spring(as_idx(pid, 1), as_touch_pressed(pid) ? 1.f : 0.f, AS_SPRING_SNAP);
    AsRect pr = as_offset(pill, 0, roundf(press * 2));
    as_surface(pr, pr.h * 0.5f, AS_RAISED, press);
    as_glyph(AS_START, pr.x + AS_U(2) + gw * 0.5f, as_cy(pr), AS_GLYPH);
    as_txt_mid(AS_T_LABEL, label, as_rect(pr.x + AS_U(3) + gw, pr.y, pw - AS_U(5) - gw, pr.h), TH->text, AS_AL_LEFT);
    if (g == AS_G_LONG_PRESS) unlock();
    else if (g == AS_G_TAP) as_toast_show(AS_TOAST_INFO, "Hold to unlock, or press START");
    AsHint hh[] = { { AS_CONFIRM, 0, pl_playing() ? "Pause" : "Play" }, { AS_L, AS_R, "Previous / next" }, { AS_SELECT, 0, "Screen off" } };
    as_hints(as_frame_hints(), hh, 3);
}
