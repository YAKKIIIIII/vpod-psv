/* Now Playing: art 312 x 312 at (32, 88) · 48 · column x 392: title 48 / artist · album 24 / 32 /
 * seek 48 / 16 / transport 80 / 16 / up next 24. The queue rises as a sheet (△).
 *
 * Touch: tap the art to play / pause, swipe across it for the next / previous track, drag the
 * seek bar, tap any transport button. Buttons: ✕ play / pause, L / R previous / next,
 * ← / → move along the transport (or scrub, on the seek bar), □ shuffle, △ queue, ○ back. */
#include "mixtape.h"
#include "audio.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static struct { int zone, btn; bool queue; float qopen; AsList ql; float art_kick; } N;

void scr_now_enter(void) {
    N.zone = 0;
    N.btn = 2;
    N.queue = false;
}

static void press(int b) {
    switch (b) {
    case 0: pl_set_shuffle(!pl_shuffle()); as_toast_show(AS_TOAST_INFO, pl_shuffle() ? "Shuffle on" : "Shuffle off"); break;
    case 1: pl_prev(); break;
    case 2: pl_toggle(); break;
    case 3: pl_next(); break;
    case 4: {
        pl_cycle_repeat();
        static const char *const R[] = { "Repeat off", "Repeat all", "Repeat this song" };
        as_toast_show(AS_TOAST_INFO, R[pl_repeat()]);
        break;
    }
    }
}

static void open_queue(void) {
    N.queue = true;
    as_list_set(&N.ql, pl_count(), pl_index());
    N.ql.scroll = N.ql.scroll_target = 0;
    as_list_focus(&N.ql, pl_index(), 5);
    N.ql.scroll = N.ql.scroll_target;
    as_input_consume();
}

/* Queue sheet: rises from the bottom, 56 rows of title · artist; the playing one in accent. */
static void queue_sheet(void) {
    N.qopen = as_spring(as_id("now.q"), N.queue ? 1.f : 0.f, AS_SPRING_GLIDE);
    if (N.qopen < 0.01f) return;
    const float rh = AS_H_ROW_DETAIL;
    AsList *l = &N.ql;
    l->count = pl_count();
    if (N.queue) {
        if (as_pressed(AS_BACK) || as_pressed(AS_TRIANGLE)) { N.queue = false; as_input_consume(); }
    }
    as_scrim(N.qopen * 0.7f);
    if (N.queue && as_touch_block(as_id("now.q.scrim"), as_screen()) == AS_G_TAP) N.queue = false;
    AsRect r = as_rect(AS_U(8), AS_U(8), AS_SCREEN_W - AS_U(16), AS_SCREEN_H - AS_U(8) + AS_U(3));
    AsRect in = as_sheet(r, N.qopen, false);
    char sub[48];
    snprintf(sub, sizeof sub, "%d of %d", pl_index() + 1, pl_count());
    as_txt(AS_T_TITLE, "Queue", in.x, in.y, TH->text, AS_AL_LEFT);
    as_txt(AS_T_META, sub, as_right(in), in.y + AS_U(1), TH->text3, AS_AL_RIGHT);
    AsRect area = as_rect(in.x, in.y + as_txt_h(AS_T_TITLE) + AS_U(2), in.w, AS_SCREEN_H - AS_U(7) - (in.y + as_txt_h(AS_T_TITLE) + AS_U(2)));
    float vis = area.h / rh;
    if (N.queue && (as_nav(AS_UP) || as_nav(AS_DOWN))) as_list_nav(l, false, vis);
    l->scroll = as_touch_scroll(as_id("now.q.list"), area, false, &l->scroll_target, rh, AS_MAX(0.f, l->count - vis));
    as_clip_push(as_rect(area.x - AS_U(2), area.y - AS_HALF, area.w + AS_U(4), area.h + AS_HALF));
    int act = -1;
    int i0 = AS_MAX(0, (int)floorf(l->scroll)), i1 = AS_MIN(l->count - 1, (int)ceilf(l->scroll + vis));
    for (int pass = 0; pass < 2; pass++)
        for (int i = i0; i <= i1; i++) {
            bool f = N.queue && i == l->index;
            if ((pass == 1) != f) continue;
            char t[192], a[160];
            pl_info_at(i, t, sizeof t, a, sizeof a);
            bool cur = i == pl_index();
            mixtape_row_number(i + 1);
            AsRowSpec row = { cur ? (pl_playing() ? as_icon_volume : as_icon_pause) : mixtape_row_number_icon, t, a };
            row.selected = cur;
            AsGesture g = as_row(as_idx(as_id("now.q.row"), i), as_rect(area.x - AS_U(2), roundf(area.y + (i - l->scroll) * rh), area.w + AS_U(4), rh), &row, f);
            if (g == AS_G_TAP) { l->index = i; act = i; }
        }
    as_clip_pop();
    as_scrollbar(as_rect(area.x, area.y, area.w + AS_U(2), area.h), l->scroll, vis, (float)l->count);
    if (N.queue && as_pressed(AS_CONFIRM)) act = l->index;
    if (act >= 0 && N.queue) pl_jump(act);
    if (N.queue) {
        AsHint h[] = { { AS_UP, AS_DOWN, "Move" }, { AS_CONFIRM, 0, "Play" }, { AS_BACK, 0, "Close" } };
        as_hints(as_frame_hints(), h, 3);
        as_input_consume();
    }
}

void scr_now(void) {
    if (!pl_active() && pl_count() == 0) { pop(); return; }
    bool q = N.queue;
    if (!q) {
        if (as_pressed(AS_BACK)) { pop(); return; }
        if (as_pressed(AS_TRIANGLE)) open_queue();
        if (as_nav(AS_L)) pl_prev();
        if (as_nav(AS_R)) pl_next();
        if (as_pressed(AS_SQUARE)) press(0);
        if (N.zone == 0) {
            if (as_nav(AS_LEFT) && N.btn > 0) N.btn--;
            if (as_nav(AS_RIGHT) && N.btn < 4) N.btn++;
            if (as_nav(AS_UP)) N.zone = 1;
            if (as_pressed(AS_CONFIRM)) press(N.btn);
        } else {
            if (as_nav(AS_LEFT)) pl_seek(pl_pos() - 5);
            if (as_nav(AS_RIGHT)) pl_seek(pl_pos() + 5);
            if (as_nav(AS_DOWN)) N.zone = 0;
            if (as_pressed(AS_CONFIRM)) pl_toggle();
        }
    }
    const NowInfo *n = pl_now();
    AsArt art = { art_get('l', n->art_key), n->album, NULL, as_hexa(0, 0), as_icon_music };
    as_ambient(as_art_color(&art));
    as_backdrop();
    {   /* ○ goes back to wherever Now Playing was opened from (SELECT opens it from anywhere) */
        mc_back_bar(mixtape_back_label(), NULL);
    }
#ifndef AS_PSP_SCALE   /* touch only; on the PSP the hint bar's SELECT does it */
    {   /* screen off: the music keeps playing (same as SELECT) */
        AsRect bar = as_frame_top();
        if (!q && as_icon_button(as_id("now.lock"), as_right(bar) - AS_U(17), as_cy(bar), AS_U(5), as_icon_moon, false, false) == AS_G_TAP) mixtape_lock();
    }
#endif

    AsRect body = as_frame_body();
    AsRect ar = as_rect(body.x, body.y, AS_U(39), AS_U(39));
    /* the art breathes with playback: lifted while playing, resting when paused */
    float lift = as_spring(as_id("now.lift"), pl_playing() ? 1.f : 0.f, AS_SPRING_GLIDE);
    if (pl_take_changed()) as_spring_kick(as_id("now.kick"), 1.f, 0);
    float kick = as_spring(as_id("now.kick"), 0.f, AS_SPRING_SOFT);
    AsRect shown = as_offset(as_scale_c(ar, 0.94f + 0.06f * lift - 0.03f * kick), 0, roundf(-AS_HALF * lift));
    as_elevation_f(shown, AS_R_LG, 1.5f + 1.5f * lift);
    as_art(shown, AS_R_LG, &art);
    /* touch on the art: tap = play / pause, swipe = next / previous */
    if (!q) {
        AsGesture g = as_touch_item(as_id("now.art"), ar, 0);
        if (g == AS_G_TAP) pl_toggle();
        else if (g == AS_G_LONG_PRESS) open_queue();
        int sw = as_swipe_in(ar);   /* (begun on the art: a drag that misses the seek bar isn't one) */
        if (sw > 0) pl_next();
        else if (sw < 0) pl_prev();
    }

    float x = body.x + AS_U(39) + AS_U(6), w = as_right(body) - x;
    float y = body.y;
    as_txt_fit(AS_T_DISPLAY, n->title, x, y, w, TH->text, AS_AL_LEFT);
    y += as_txt_h(AS_T_DISPLAY);
    char by[400];
    snprintf(by, sizeof by, "%s  \xC2\xB7  %s", n->artist, n->album);
    as_txt_fit(AS_T_BODY, by, x, y, w, TH->text2, AS_AL_LEFT);
    y += as_txt_h(AS_T_BODY) + AS_U(4);
    float len = (float)pl_len(), pos = (float)pl_pos();
    /* scrubbing shows where the finger is and seeks once, on release */
    static bool scrubbing;
    static float scrub;
    float np = as_seek(as_id("now.seek"), as_rect(x, y, w, AS_U(3) + as_txt_h(AS_T_META)), scrubbing ? scrub : pos, len, !q && N.zone == 1);
    if (as_touch_drag(as_id("now.seek"), NULL, NULL)) { scrubbing = true; scrub = np; N.zone = 1; }
    else if (scrubbing) { scrubbing = false; pl_seek(scrub); }
    else if (fabsf(np - pos) > 0.5f && len > 0) { pl_seek(np); N.zone = 1; }
    y += AS_U(3) + as_txt_h(AS_T_META) + AS_U(2);
    AsTransport tp = { pl_playing(), pl_shuffle(), pl_repeat() != REPEAT_OFF, !q && N.zone == 0 ? N.btn : -1 };
    AsRect tr = as_rect(x, y, w, AS_U(10));
    int tb = as_transport(as_id("now.tp"), tr, &tp);
    if (tb >= 0 && !q) { N.zone = 0; N.btn = tb; press(tb); }
    if (pl_repeat() == REPEAT_ONE) {   /* "1" tucked against the repeat glyph */
        float rx = roundf(as_cx(tr)) + AS_U(24) + AS_U(2), ry = roundf(as_cy(tr)) - AS_U(2);
        as_txt_mid(AS_T_TINY, "1", as_rect(rx - AS_U(1), ry - AS_U(1), AS_U(2), AS_U(2)), TH->accent_text, AS_AL_CENTER);
    }
    y += AS_U(10) + AS_U(2);
    if (pl_count() > 1) {
        int ni = pl_index() + 1;
        char t[192], a[160], line[400];
        if (ni >= pl_count()) {
            if (pl_repeat() == REPEAT_ALL) ni = 0; else ni = -1;
        }
        if (ni >= 0) { pl_info_at(ni, t, sizeof t, a, sizeof a); snprintf(line, sizeof line, "Up next: %s", t); }
        else snprintf(line, sizeof line, "Last song in the queue");
        as_icon_queue(x + AS_U(1), y + as_txt_h(AS_T_META) * 0.5f, AS_U(2), TH->text3);
        as_txt_fit(AS_T_META, line, x + AS_U(3), y, w - AS_U(3), TH->text3, AS_AL_LEFT);
        if (!q && as_touch_item(as_id("now.upnext"), as_rect(x, y - AS_U(1), w, AS_U(5)), 0) == AS_G_TAP) open_queue();
    }

    if (!q) {
        AsHint h[] = { { AS_CONFIRM, 0, N.zone == 0 && N.btn != 2 ? "Select" : pl_playing() ? "Pause" : "Play" },
                       { AS_L, AS_R, "Previous / next" }, { AS_TRIANGLE, 0, "Queue" }, { AS_SELECT, 0, "Screen off" }, { AS_BACK, 0, "Back" } };
        as_hints(as_frame_hints(), h, 5);
    }
    queue_sheet();
}
