/* Gallery screens. Each one is composed only from Astro components, the shared screen frame
 * (as_frame_top / body / hints) and rect cuts. Every coordinate sits on the 8 px grid. */
#include "gallery.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define TH (as_theme())

static const char *const MAIN_TABS[] = { "Home", "Games", "Music", "Settings" };

/* Tabs + status. A tapped tab becomes the current one. */
static void top_bar(int *tab) {
    AsRect bar = as_frame_top();
    int t = as_tabs(as_id("tabs"), bar, MAIN_TABS, 4, *tab);
    if (t >= 0) *tab = t;
    as_status(as_right(bar), as_cy(bar));
}
static int g_static_tab[4] = { 0, 1, 2, 3 };   /* specimen screens pin their tab */

/* Screen title in the top bar, for specimen sheets. */
static void sheet_title(const char *title, const char *note) {
    AsRect bar = as_frame_top();
    as_txt_mid(AS_T_TITLE, title, bar, TH->text, AS_AL_LEFT);
    if (note) as_txt_mid(AS_T_META, note, bar, TH->text3, AS_AL_RIGHT);
}

/* ================================================================== 1. games (launcher)
 * hero    y 88..264   art 176 · 32 · title 48 / meta 24 / 8 / saved 20 ... buttons at the foot
 * section y 288..320
 * shelf   y 328..484  covers 104, 24 apart (art 104 · 8 · title 24 · meta 20) */
static struct { int zone, btn; AsList shelf; int tab; } G1;

static void g1_enter(void) {
    memset(&G1, 0, sizeof(G1));
    G1.zone = 1; G1.tab = 1;
    as_list_set(&G1.shelf, GAME_COUNT, 0);
}

static AsGesture g1_item(int i, AsRect r, bool focused, void *u) {
    (void)u;
    AsArt a = game_art(i);
    return as_cover(as_idx(as_id("g1.cover"), i), r, 1.f, &a, focused);
}
static void g1_activate(int btn) {
    char m[64];
    snprintf(m, sizeof(m), btn ? "Options for %s" : "Resuming %s", GAMES[G1.shelf.index].title);
    as_toast_show(AS_TOAST_INFO, m);
}

static void g1_frame(void) {
    as_tabs_nav(&G1.tab, 4, false);
    if (G1.zone == 1) {
        as_list_nav(&G1.shelf, true, 6.4f);
        if (as_nav(AS_UP)) G1.zone = 0;
    } else {
        if (as_nav(AS_LEFT)) G1.btn = 0;
        if (as_nav(AS_RIGHT)) G1.btn = 1;
        if (as_nav(AS_DOWN)) G1.zone = 1;
        if (as_pressed(AS_CONFIRM)) g1_activate(G1.btn);
    }
    if (as_pressed(AS_TRIANGLE)) g1_activate(1);
    int gi = G1.shelf.index;
    const Game *g = &GAMES[gi];
    AsArt art = game_art(gi);
    as_ambient(as_art_color(&art));

    as_backdrop();
    top_bar(&G1.tab);
    AsRect body = as_frame_body();

    AsRect hero = as_cut_top(&body, AS_U(22));
    AsRect ar = as_cut_left(&hero, AS_U(22));
    as_elevation(ar, AS_R_LG, AS_ELEV_3);
    as_art(ar, AS_R_LG, &art);
    as_cut_left(&hero, AS_U(4));
    float y = hero.y;
    as_txt(AS_T_DISPLAY, g->title, hero.x, y, TH->text, AS_AL_LEFT);
    y += as_txt_h(AS_T_DISPLAY);
    char meta[96];
    snprintf(meta, sizeof(meta), "%s  \xC2\xB7  %s", g->system, g->played);
    as_txt(AS_T_CALLOUT, meta, hero.x, y, TH->text2, AS_AL_LEFT);
    y += as_txt_h(AS_T_CALLOUT) + AS_U(1);
    as_icon_clock(hero.x + AS_U(1), y + as_txt_h(AS_T_META) * 0.5f, AS_U(2), TH->text3);
    char saved[64];
    snprintf(saved, sizeof(saved), "Resume point saved %s", g->last);
    as_txt(AS_T_META, saved, hero.x + AS_U(3), y, TH->text3, AS_AL_LEFT);
    AsButtonSpec play = { "Resume", NULL, AS_CONFIRM, AS_BTN_PRIMARY };
    AsButtonSpec opt = { "Options", NULL, AS_TRIANGLE, AS_BTN_SECONDARY };
    AsRect br = as_rect(hero.x, as_bottom(hero) - AS_H_BUTTON, as_button_w(&play), AS_H_BUTTON);
    if (as_button(as_id("g1.play"), br, &play, G1.zone == 0 && G1.btn == 0) == AS_G_TAP) { G1.zone = 0; G1.btn = 0; g1_activate(0); }
    br.x += br.w + AS_U(2); br.w = as_button_w(&opt);
    if (as_button(as_id("g1.opt"), br, &opt, G1.zone == 0 && G1.btn == 1) == AS_G_TAP) { G1.zone = 0; G1.btn = 1; g1_activate(1); }

    as_cut_top(&body, AS_U(3));
    char count[32];
    snprintf(count, sizeof(count), "%d of %d", gi + 1, GAME_COUNT);
    as_section(as_cut_top(&body, AS_U(4)), "Recently played", count);
    as_cut_top(&body, AS_U(1));
    /* touch: tap a cover to bring it into the hero, tap it again to play; long press = options */
    AsHit hit = as_shelf(as_id("g1.shelf"), body, &G1.shelf, AS_U(13), AS_U(3), G1.zone == 1, g1_item, NULL);
    if (hit.gesture == AS_G_TAP) {
        if (G1.zone == 1 && hit.index == G1.shelf.index) g1_activate(0);
        else { G1.zone = 1; as_list_focus(&G1.shelf, hit.index, 6.4f); }
    } else if (hit.gesture == AS_G_LONG_PRESS) { G1.zone = 1; as_list_focus(&G1.shelf, hit.index, 6.4f); g1_activate(1); }

    AsHint h[] = { { AS_L, AS_R, "Switch tab" }, { AS_CONFIRM, 0, "Play" }, { AS_TRIANGLE, 0, "Options" } };
    gallery_hints(h, 3);
}

/* ================================================================== 2. home (hub of tiles)
 * greeting y 88..148 · tiles y 176..376 (176 x 200, 24 apart) · page dots centred on y 424 */
static struct { AsList row; } G2;
static const struct { const char *name, *count; AsIcon icon; uint32_t tint; } HUB[] = {
    { "Games", "8 games", as_icon_gamepad, 0x6B4A8F },
    { "Music", "10 albums", as_icon_music, 0x2F6B70 },
    { "Video", "4 films", as_icon_film, 0x8C4D3D },
    { "Books", "12 books", as_icon_book, 0x8D6B2F },
    { "Photos", "236 photos", as_icon_image, 0x30518A },
    { "Files", "ux0:", as_icon_folder, 0x46526D },
};
static void g2_enter(void) {
    memset(&G2, 0, sizeof(G2));
    as_list_set(&G2.row, (int)AS_LEN(HUB), 1);
    G2.row.touch_selects = true;   /* a carousel: swiping it moves the current tile and the dots */
}
static AsGesture g2_item(int i, AsRect r, bool focused, void *u) {
    (void)u;
    AsArt a = { NULL, HUB[i].name, NULL, as_hex(HUB[i].tint), HUB[i].icon };
    return as_tile(as_idx(as_id("g2.tile"), i), r, &a, HUB[i].count, focused);
}
static void g2_open(void) { char m[48]; snprintf(m, sizeof(m), "Opening %s", HUB[G2.row.index].name); as_toast_show(AS_TOAST_INFO, m); }
static void g2_frame(void) {
    as_list_nav(&G2.row, true, 4.6f);
    if (as_pressed(AS_CONFIRM)) g2_open();
    as_ambient(as_hex(HUB[G2.row.index].tint));
    as_backdrop();
    top_bar(&g_static_tab[0]);
    AsRect body = as_frame_body();
    as_txt(AS_T_TITLE, "Good evening", body.x, body.y, TH->text, AS_AL_LEFT);
    as_txt(AS_T_CALLOUT, "Lantern Keep is where you left it, 2 hours ago.", body.x, body.y + as_txt_h(AS_T_TITLE), TH->text2, AS_AL_LEFT);
    AsHit hit = as_shelf(as_id("g2.row"), as_rect(body.x, AS_U(22), body.w, AS_U(25)), &G2.row, AS_U(22), AS_U(3), true, g2_item, NULL);
    if (hit.gesture == AS_G_TAP) { if (hit.index == G2.row.index) g2_open(); else as_list_focus(&G2.row, hit.index, 4.6f); }
    int dot = as_page_dots(AS_SCREEN_W * 0.5f, AS_U(53), (int)AS_LEN(HUB), G2.row.index);
    if (dot >= 0) as_list_focus(&G2.row, dot, 4.6f);
    AsHint h[] = { { AS_L, AS_R, "Switch tab" }, { AS_CONFIRM, 0, "Open" } };
    gallery_hints(h, 2);
}

/* ================================================================== 3. now playing
 * art 312 x 312 at (32, 88) · 48 · column: title 48 / by 24 / 32 / seek 44 / 16 / transport 80 / 16 / up next 20 */
static struct { AsTransport tp; float pos; int track; bool fav; int zone; } G3;
static void g3_enter(void) {
    memset(&G3, 0, sizeof(G3));
    G3.tp.playing = true; G3.tp.focus = 2; G3.tp.shuffle = true; G3.pos = 83;
}
static void g3_press(int b) {
    switch (b) {
    case 0: G3.tp.shuffle = !G3.tp.shuffle; break;
    case 1: G3.track = (G3.track + TRACK_COUNT - 1) % TRACK_COUNT; G3.pos = 0; break;
    case 2: G3.tp.playing = !G3.tp.playing; break;
    case 3: G3.track = (G3.track + 1) % TRACK_COUNT; G3.pos = 0; break;
    case 4: G3.tp.repeat = !G3.tp.repeat; break;
    }
}
static void g3_fav(void) { G3.fav = !G3.fav; as_toast_show(AS_TOAST_SUCCESS, G3.fav ? "Added to Favourites" : "Removed from Favourites"); }
static void g3_frame(void) {
    const Track *tr = &TRACKS[G3.track];
    if (G3.tp.playing) G3.pos += as_dt();
    if (G3.pos > tr->secs) { G3.pos = 0; G3.track = (G3.track + 1) % TRACK_COUNT; }
    if (G3.zone == 0) {
        if (as_nav(AS_LEFT) && G3.tp.focus > 0) G3.tp.focus--;
        if (as_nav(AS_RIGHT) && G3.tp.focus < 4) G3.tp.focus++;
        if (as_nav(AS_UP)) G3.zone = 1;
        if (as_pressed(AS_CONFIRM)) g3_press(G3.tp.focus);
    } else {
        if (as_nav(AS_LEFT)) G3.pos = AS_MAX(0.f, G3.pos - 5);
        if (as_nav(AS_RIGHT)) G3.pos = AS_MIN((float)tr->secs, G3.pos + 5);
        if (as_nav(AS_DOWN)) G3.zone = 0;
    }
    if (as_pressed(AS_SQUARE)) g3_fav();
    if (as_pressed(AS_BACK)) as_toast_show(AS_TOAST_INFO, "Back to Library");
    AsArt art = album_art(0);
    as_ambient(as_art_color(&art));
    as_backdrop();
    AsRect bar = as_frame_top();
    as_status(as_right(bar), as_cy(bar));
    as_glyph(AS_BACK, bar.x + AS_GLYPH * 0.5f, as_cy(bar), AS_GLYPH);
    as_txt_mid(AS_T_META, "Library", as_rect(bar.x + AS_GLYPH + AS_U(1), bar.y, AS_U(25), bar.h), TH->text2, AS_AL_LEFT);
    /* the back affordance is a touch target too: tapping it presses back */
    if (as_touch_item(as_id("g3.back"), as_rect(bar.x, bar.y, AS_U(12), bar.h), 0) == AS_G_TAP) as_input_inject(AS_BACK);

    AsRect body = as_frame_body();
    AsRect ar = as_cut_left(&body, AS_U(39));
    ar.h = AS_U(39);
    float lift = as_spring(as_id("g3.lift"), G3.tp.playing ? 1.f : 0.f, AS_SPRING_GLIDE);
    AsRect shown = as_offset(as_scale_c(ar, 0.94f + 0.06f * lift), 0, roundf(-AS_HALF * lift));
    as_elevation_f(shown, AS_R_LG, 1.5f + 1.5f * lift);
    as_art(shown, AS_R_LG, &art);

    as_cut_left(&body, AS_U(6));
    AsRect col = body;
    float y = col.y;
    as_txt_fit(AS_T_DISPLAY, tr->title, col.x, y, col.w - AS_U(5), TH->text, AS_AL_LEFT);
    float hx = as_right(col) - AS_U(2), hy = y + as_txt_h(AS_T_DISPLAY) * 0.5f;
    (G3.fav ? as_icon_heart_fill : as_icon_heart)(hx, hy, AS_U(3), G3.fav ? TH->accent_text : TH->text3);
    if (as_touch_item(as_id("g3.heart"), as_rect(hx - AS_U(3), hy - AS_U(3), AS_U(6), AS_U(6)), 0) == AS_G_TAP) g3_fav();
    y += as_txt_h(AS_T_DISPLAY);
    char by[96];
    snprintf(by, sizeof(by), "%s  \xC2\xB7  %s", ALBUMS[0].artist, ALBUMS[0].title);
    as_txt_fit(AS_T_BODY, by, col.x, y, col.w, TH->text2, AS_AL_LEFT);
    y += as_txt_h(AS_T_BODY) + AS_U(4);
    G3.pos = as_seek(as_id("g3.seek"), as_rect(col.x, y, col.w, AS_U(3) + as_txt_h(AS_T_META)), G3.pos, (float)tr->secs, G3.zone == 1);
    y += AS_U(3) + as_txt_h(AS_T_META) + AS_U(2);
    int tb = as_transport(as_id("g3.tp"), as_rect(col.x, y, col.w, AS_U(10)), &(AsTransport){ G3.tp.playing, G3.tp.shuffle, G3.tp.repeat, G3.zone == 0 ? G3.tp.focus : -1 });
    if (tb >= 0) { G3.zone = 0; G3.tp.focus = tb; g3_press(tb); }
    y += AS_U(10) + AS_U(2);
    char next[80];
    snprintf(next, sizeof(next), "Up next: %s", TRACKS[(G3.track + 1) % TRACK_COUNT].title);
    as_icon_queue(col.x + AS_U(1), y + as_txt_h(AS_T_META) * 0.5f, AS_U(2), TH->text3);
    as_txt(AS_T_META, next, col.x + AS_U(3), y, TH->text3, AS_AL_LEFT);
    AsHint h[] = { { AS_CONFIRM, 0, G3.tp.playing ? "Pause" : "Play" }, { AS_SQUARE, 0, "Favourite" }, { AS_TRIANGLE, 0, "Queue" } };
    gallery_hints(h, 3);
}

/* ================================================================== 4. album grid
 * chips y 88..128 · grid from y 152: 6 columns of 136, 16 apart; rows 212 · mini player y 416..480 */
static struct { AsGrid grid; int chip; int zone; int tab; } G4;
static const char *const MUSIC_TABS[] = { "Albums", "Artists", "Songs", "Playlists" };
static const char *const CHIPS[] = { "All", "Recently added", "Favourites", "Downloaded" };
static void g4_enter(void) { memset(&G4, 0, sizeof(G4)); G4.grid.count = ALBUM_COUNT; G4.grid.cols = 6; G4.grid.index = 2; G4.zone = 1; G4.chip = 1; }
static void g4_frame(void) {
    as_tabs_nav(&G4.tab, 4, false);
    if (G4.zone == 0) {
        if (as_nav(AS_LEFT) && G4.chip > 0) G4.chip--;
        if (as_nav(AS_RIGHT) && G4.chip < 3) G4.chip++;
        if (as_nav(AS_DOWN)) G4.zone = 1;
    } else {
        if (as_nav(AS_UP) && as_grid_row(&G4.grid) == 0) { G4.zone = 0; as_input_consume(); }
        as_grid_nav(&G4.grid, 1.4f);
    }
    AsArt fa = album_art(G4.grid.index);
    as_ambient(as_art_color(&fa));
    as_backdrop();
    AsRect bar = as_frame_top();
    int tt = as_tabs(as_id("g4.tabs"), bar, MUSIC_TABS, 4, G4.tab);
    if (tt >= 0) G4.tab = tt;
    as_status(as_right(bar), as_cy(bar));
    AsRect body = as_frame_body();
    float x = body.x;
    for (int i = 0; i < 4; i++) {
        float w = as_chip_w(CHIPS[i]);
        if (as_chip(as_idx(as_id("g4.chip"), i), as_rect(x, body.y, w, AS_H_CHIP), CHIPS[i], i == G4.chip, G4.zone == 0 && G4.chip == i) == AS_G_TAP) { G4.chip = i; G4.zone = 0; }
        x += w + AS_U(1);
    }
    const float cw = AS_U(17), gap = AS_U(2), rh = cw + AS_U(1) + as_txt_h(AS_T_LABEL) + as_txt_h(AS_T_META) + AS_U(3);
    AsRect area = as_rect(body.x, body.y + AS_H_CHIP + AS_U(3), body.w, 0);
    AsRect mp = as_rect(body.x, AS_U(52), body.w, AS_H_MINI);
    /* touch: drag the grid vertically (rows snap into place); fling to coast */
    int rows = (ALBUM_COUNT + 5) / 6;
    G4.grid.scroll = as_touch_scroll(as_id("g4.drag"), as_rect(0, area.y, AS_SCREEN_W, mp.y - area.y), false, &G4.grid.scroll_target, rh, AS_MAX(0.f, rows - 1.4f));
    as_clip_push(as_rect(0, area.y - AS_U(2), AS_SCREEN_W, as_cy(mp) - area.y + AS_U(2)));
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < ALBUM_COUNT; i++) {
            bool f = G4.zone == 1 && i == G4.grid.index;
            if ((pass == 1) != f) continue;
            int r = i / 6, c = i % 6;
            AsArt a = album_art(i);
            AsGesture g = as_cover(as_idx(as_id("g4.cover"), i), as_rect(area.x + c * (cw + gap), roundf(area.y + (r - G4.grid.scroll) * rh), cw, rh), 1.f, &a, f);
            if (g == AS_G_TAP) {
                if (G4.zone == 1 && i == G4.grid.index) { char m[64]; snprintf(m, sizeof(m), "Opening %s", ALBUMS[i].title); as_toast_show(AS_TOAST_INFO, m); }
                else { G4.zone = 1; as_grid_focus(&G4.grid, i, 1.4f); }
            }
        }
    as_clip_pop();
    /* the mini player floats above the grid on a fade of the ground */
    as_fill_v(as_rect(0, mp.y - AS_U(6), AS_SCREEN_W, AS_U(6)), 0, as_alpha(TH->bg_bottom, 0), TH->bg_bottom);
    as_fill(as_rect(0, mp.y, AS_SCREEN_W, AS_SCREEN_H - mp.y), 0, TH->bg_bottom);
    AsArt now = album_art(0);
    now.title = TRACKS[0].title;
    now.meta = ALBUMS[0].artist;
    if (as_mini_player(as_id("g4.mini"), mp, &now, true, 0.38f, false) == AS_G_TAP) as_toast_show(AS_TOAST_INFO, "Opening Now Playing");
    AsHint h[] = { { AS_L, AS_R, "Switch tab" }, { AS_CONFIRM, 0, "Open" }, { AS_SQUARE, 0, "Play next" } };
    gallery_hints(h, 3);
}

/* ================================================================== 5. settings
 * categories x 32..272 (48 rows, icons on the page margin) · 32 · panel x 304..928:
 * title y 88..124 · group from y 136 · brightness card 16 below it */
static struct { int cat, row, zone; bool motion; int clock; float bright; } G5;
static const char *const CATS[] = { "Display", "Sound", "Controls", "Library", "Storage", "About" };
static const AsIcon CAT_ICONS[] = { as_icon_display, as_icon_volume, as_icon_gamepad, as_icon_folder, as_icon_download, as_icon_info };
static void g5_enter(void) { memset(&G5, 0, sizeof(G5)); G5.zone = 1; G5.bright = 0.7f; }
static void g5_change(int row, int d, bool activate) {
    switch (row) {
    case 0: as_theme_set((AsMode)((as_theme_mode() + AS_MODE_COUNT + d) % AS_MODE_COUNT), as_theme_accent()); break;
    case 1: as_theme_set(as_theme_mode(), (as_theme_accent() + as_accent_count() + d) % as_accent_count()); break;
    case 2: if (activate) { G5.motion = !G5.motion; as_motion_enable(!G5.motion); } break;
    case 3: G5.clock = !G5.clock; break;
    case 4: G5.bright = AS_CLAMP(G5.bright + d * 0.05f, 0.f, 1.f); break;
    }
}
static void g5_frame(void) {
    const int NR = 5;
    if (G5.zone == 0) {
        if (as_nav(AS_UP) && G5.cat > 0) G5.cat--;
        if (as_nav(AS_DOWN) && G5.cat < 5) G5.cat++;
        if (as_nav(AS_RIGHT) || as_pressed(AS_CONFIRM)) { G5.zone = 1; as_input_consume(); }
    } else {
        if (as_nav(AS_UP) && G5.row > 0) G5.row--;
        if (as_nav(AS_DOWN) && G5.row < NR - 1) G5.row++;
        if (as_pressed(AS_BACK)) G5.zone = 0;
        int d = as_nav(AS_LEFT) ? -1 : as_nav(AS_RIGHT) ? 1 : as_pressed(AS_CONFIRM) ? 1 : 0;
        if (d) g5_change(G5.row, d, as_pressed(AS_CONFIRM));
    }
    as_ambient(as_hexa(0, 0));
    as_backdrop();
    top_bar(&g_static_tab[3]);
    AsRect body = as_frame_body();
    AsRect side = as_cut_left(&body, AS_U(30));
    as_cut_left(&body, AS_U(4));
    for (int i = 0; i < 6; i++) {
        AsRowSpec r = { CAT_ICONS[i], CATS[i], NULL, NULL, AS_ACC_NONE, false, false, false, i == G5.cat };
        /* the row's 16 px padding hangs outside the margin so icons sit on the margin line */
        if (as_row(as_idx(as_id("g5.cat"), i), as_rect(side.x - AS_U(2), side.y + i * AS_H_ROW_DENSE, side.w + AS_U(2), AS_H_ROW_DENSE), &r, G5.zone == 0 && G5.cat == i) == AS_G_TAP) { G5.cat = i; G5.zone = 0; }
    }
    as_txt(AS_T_TITLE, CATS[G5.cat], body.x, body.y, TH->text, AS_AL_LEFT);
    AsRowSpec rows[] = {
        { as_icon_moon, "Theme", NULL, as_mode_name(as_theme_mode()), AS_ACC_CYCLE },
        { as_icon_sun, "Accent", NULL, as_accent_name(as_theme_accent()), AS_ACC_CYCLE },
        { as_icon_refresh, "Reduce motion", "Springs settle instantly", NULL, AS_ACC_TOGGLE, G5.motion },
        { as_icon_clock, "Clock", NULL, G5.clock ? "12-hour" : "24-hour", AS_ACC_CYCLE },
    };
    float gy = AS_U(17);
    AsHit hit;
    float gh = as_group(as_id("g5.group"), body.x, gy, body.w, rows, 4, G5.zone == 1 && G5.row < 4 ? G5.row : -1, &hit);
    if (hit.gesture == AS_G_TAP) { G5.zone = 1; G5.row = hit.index; g5_change(hit.index, 1, true); }   /* tap = confirm */
    AsRect sl = as_rect(body.x, gy + gh + AS_U(2), body.w, AS_U(8));
    as_card(sl);
    AsRect in = as_inset_xy(sl, AS_U(2), 0);
    AsRect ic = as_cut_left(&in, AS_GLYPH);
    as_icon_sun(as_cx(ic), as_cy(ic), AS_GLYPH, TH->text2);
    as_cut_left(&in, AS_U(2));
    as_txt_mid(AS_T_LABEL, "Brightness", as_cut_left(&in, AS_U(15)), TH->text, AS_AL_LEFT);
    float nb = as_slider(as_id("g5.bright"), as_inset_xy(in, AS_U(1), 0), G5.bright, G5.zone == 1 && G5.row == 4);
    if (nb != G5.bright) { G5.bright = nb; G5.zone = 1; G5.row = 4; }
    AsHint h[] = { { AS_LEFT, AS_RIGHT, "Change" }, { AS_CONFIRM, 0, "Select" }, { AS_BACK, 0, "Back" } };
    gallery_hints(h, 3);
}

/* ================================================================== 6. dialog over a screen */
static struct { AsDialog d; bool open; } G6;
static void g6_enter(void) {
    memset(&G6, 0, sizeof(G6));
    G6.open = true;
    G6.d = (AsDialog){ "Start Lantern Keep over?",
        "You'll begin from the title screen. Your resume point from yesterday is kept as a backup in slot 0.",
        "Cancel", "Start over", true, 0 };
    as_toast_show(AS_TOAST_SUCCESS, "Saved to slot 3");
}
static void g6_frame(void) {
    if (G6.open) {
        if (as_nav(AS_LEFT)) G6.d.focus = 0;
        if (as_nav(AS_RIGHT)) G6.d.focus = 1;
        if (as_pressed(AS_BACK)) G6.open = false;
        if (as_pressed(AS_CONFIRM)) { if (G6.d.focus) as_toast_show(AS_TOAST_INFO, "Starting over"); G6.open = false; }
    } else if (as_pressed(AS_CONFIRM)) { G6.open = true; G6.d.focus = 0; }
    as_input_consume();
    G1.zone = 0; G1.btn = 1;
    g1_frame();
    float open = as_spring(as_id("g6.open"), G6.open ? 1.f : 0.f, AS_SPRING_SOFT);
    int choice = as_dialog(as_id("g6.dialog"), &G6.d, open);
    if (choice == 1) as_toast_show(AS_TOAST_INFO, "Starting over");
    if (choice >= 0) G6.open = false;
    /* closed: tap anywhere on the screen behind to bring the dialog back (gallery only) */
    if (!G6.open && open < 0.05f && as_touch_block(as_id("g6.reopen"), as_frame_body()) == AS_G_TAP) { G6.open = true; G6.d.focus = 0; }
}
static void g6_enter_all(void) { g1_enter(); g6_enter(); }

/* ================================================================== 7. states
 * two cards, 432 wide, 32 apart, y 88..472 */
static void g7_enter(void) {}
static void g7_frame(void) {
    if (as_pressed(AS_CONFIRM)) as_toast_show(AS_TOAST_INFO, "Scanning again");   /* also reached by tapping the action */
    as_ambient(as_hexa(0, 0));
    as_backdrop();
    top_bar(&g_static_tab[2]);
    AsRect body = as_frame_body();
    body.h = AS_U(48);
    AsRect l = as_cut_left(&body, (body.w - AS_U(4)) * 0.5f);
    as_cut_left(&body, AS_U(4));
    as_card(l);
    as_empty(l, as_icon_music, "No music yet", "Copy albums into ux0:data/Astro/music, then scan to add them.", AS_CONFIRM, "Scan again");
    as_card(body);
    /* loading: spinner 32 · 24 · heading 28 · callout 24 · 24 · progress 8 · 16 · meta 20 */
    AsRect in = as_inset(body, AS_U(5));
    float total = AS_U(2) + AS_U(3) + as_txt_h(AS_T_HEADING) + as_txt_h(AS_T_CALLOUT) + AS_U(3) + AS_U(1) + AS_U(2) + as_txt_h(AS_T_META);
    float cx = roundf(as_cx(in)), y = roundf(as_cy(in) - total * 0.5f);
    as_spinner(cx, y + AS_U(1), AS_U(4), TH->accent);
    y += AS_U(2) + AS_U(3);
    as_txt(AS_T_HEADING, "Scanning your library", cx, y, TH->text, AS_AL_CENTER);
    y += as_txt_h(AS_T_HEADING);
    as_txt(AS_T_CALLOUT, "142 of 236 photos", cx, y, TH->text2, AS_AL_CENTER);
    y += as_txt_h(AS_T_CALLOUT) + AS_U(3);
    as_progress(as_id("g7.prog"), as_rect(in.x + AS_U(3), y, in.w - AS_U(6), AS_U(1)), 0.6f);
    y += AS_U(1) + AS_U(2);
    as_txt(AS_T_META, "You can keep browsing while this runs.", cx, y, TH->text3, AS_AL_CENTER);
    AsHint h[] = { { AS_CONFIRM, 0, "Scan again" }, { AS_BACK, 0, "Back" } };
    gallery_hints(h, 2);
}

/* ================================================================== 8. controls specimen
 * left: label column 96 · button columns 160 wide from x 128; rows 72 apart from y 104
 * right: column at x 640 */
static void g8_enter(void) {}
static void g8_frame(void) {
    as_ambient(as_hexa(0, 0));
    as_backdrop();
    sheet_title("Controls", "Focus rises into the light  \xC2\xB7  selection is an accent mark");
    const char *cols[] = { "Resting", "Focused", "Disabled" };
    const char *kinds[] = { "Primary", "Secondary", "Quiet", "Danger" };
    const char *labels[] = { "Resume", "Options", "Not now", "Delete" };
    AsButton glyphs[] = { AS_CONFIRM, AS_TRIANGLE, AS_NO_BTN, AS_NO_BTN };
    const float x0 = AS_U(16), cw = AS_U(20), y0 = AS_U(13);
    for (int c = 0; c < 3; c++) as_txt(AS_T_META, cols[c], x0 + c * cw, AS_U(9), TH->text3, AS_AL_LEFT);
    for (int k = 0; k < 4; k++) {
        float y = y0 + k * AS_U(9);
        as_txt_mid(AS_T_META, kinds[k], as_rect(AS_MARGIN, y, AS_U(12), AS_H_BUTTON), TH->text2, AS_AL_LEFT);
        for (int c = 0; c < 3; c++) {
            AsButtonSpec b = { labels[k], NULL, glyphs[k], (AsButtonKind)k, c == 2, false };
            as_button(as_idx(as_id("g8.btn"), k * 3 + c), as_rect(x0 + c * cw, y, as_button_w(&b), AS_H_BUTTON), &b, c == 1);
        }
    }
    const float rx = AS_U(80);
    as_txt(AS_T_META, "Toggles", rx, AS_U(9), TH->text3, AS_AL_LEFT);
    as_toggle(as_id("g8.t0"), rx + AS_TOGGLE_W, AS_U(15), false);
    as_toggle(as_id("g8.t1"), rx + AS_TOGGLE_W * 2 + AS_U(2), AS_U(15), true);
    as_txt(AS_T_META, "Badges", rx + AS_U(19), AS_U(9), TH->text3, AS_AL_LEFT);
    as_badge(rx + AS_U(19), AS_U(15), "NEW", true, AS_AL_LEFT);
    as_badge(rx + AS_U(26), AS_U(15), "12", false, AS_AL_LEFT);
    as_txt(AS_T_META, "Segmented", rx, AS_U(19), TH->text3, AS_AL_LEFT);
    static const char *const seg[] = { "Grid", "List", "Shelf" };
    as_segmented(as_id("g8.seg"), as_rect(rx, AS_U(22), AS_U(36), AS_H_CHIP), seg, 3, 1, false);
    as_txt(AS_T_META, "Chips", rx, AS_U(29), TH->text3, AS_AL_LEFT);
    float aw = as_chip_w("All");
    as_chip(as_id("g8.c0"), as_rect(rx, AS_U(32), aw, AS_H_CHIP), "All", true, false);
    as_chip(as_id("g8.c1"), as_rect(rx + aw + AS_U(1), AS_U(32), as_chip_w("Favourites"), AS_H_CHIP), "Favourites", false, true);
    as_txt(AS_T_META, "Slider  \xC2\xB7  progress  \xC2\xB7  loading", rx, AS_U(39), TH->text3, AS_AL_LEFT);
    as_slider(as_id("g8.sl"), as_rect(rx + AS_U(1), AS_U(42), AS_U(34), AS_U(3)), 0.64f, true);
    as_progress(as_id("g8.pr"), as_rect(rx + AS_U(1), AS_U(47), AS_U(24), AS_U(1)), 0.42f);
    as_spinner(rx + AS_U(31), AS_U(47) + AS_HALF, AS_U(4), TH->text2);
    /* bottom row */
    const float by = AS_U(50);
    as_txt(AS_T_META, "Icon buttons", AS_MARGIN, by, TH->text3, AS_AL_LEFT);
    as_icon_button(as_id("g8.i0"), AS_MARGIN + AS_U(5) * 0.5f, by + AS_U(7), AS_U(5), as_icon_shuffle, false, false);
    as_icon_button(as_id("g8.i1"), AS_MARGIN + AS_U(10), by + AS_U(7), AS_U(6), as_icon_heart, false, true);
    as_icon_button(as_id("g8.i2"), AS_MARGIN + AS_U(19), by + AS_U(7), AS_U(8), as_icon_play, true, false);
    as_txt(AS_T_META, "Button glyphs", AS_U(32), by, TH->text3, AS_AL_LEFT);
    AsButton gl[] = { AS_CROSS, AS_CIRCLE, AS_SQUARE, AS_TRIANGLE, AS_L, AS_R, AS_START, AS_UP };
    float gx = AS_U(32);
    for (size_t i = 0; i < AS_LEN(gl); i++) { float w = as_glyph_w(gl[i], AS_GLYPH); as_glyph(gl[i], gx + w * .5f, by + AS_U(7), AS_GLYPH); gx += w + AS_U(1); }
    as_txt(AS_T_META, "Mini player", rx, by, TH->text3, AS_AL_LEFT);
    as_mini_player(as_id("g8.mini"), as_rect(rx, by + AS_U(3), AS_U(36), AS_H_MINI), &(AsArt){ NULL, "Tidal Clock", "Marisol Vey", as_hex(0x2F5F86), as_icon_music }, false, 0.6f, false);
}

/* ================================================================== 9. foundations
 * swatches 104 x 48, 8 apart, from y 88 · type scale from y 216 · depth column at x 576 */
static void g9_enter(void) {}
static void swatch(float x, float y, const char *name, AsColor c) {
    const AsTheme *t = TH;
    AsRect r = as_rect(x, y, AS_U(13), AS_U(6));
    as_fill(r, AS_R_SM, c);
    if (as_contrast(c, t->bg_top) < 1.3f) as_stroke(r, AS_R_SM, 1, t->hairline);
    char hex[12];
    snprintf(hex, sizeof(hex), "#%02X%02X%02X", c.r, c.g, c.b);
    as_txt(AS_T_META, name, x, y + AS_U(7), t->text2, AS_AL_LEFT);
    as_txt(AS_T_META, hex, x, y + AS_U(7) + as_txt_h(AS_T_META), t->text3, AS_AL_LEFT);
}
static void g9_frame(void) {
    const AsTheme *t = TH;
    as_ambient(as_hexa(0, 0));
    as_backdrop();
    char title[48];
    snprintf(title, sizeof(title), "Foundations  \xC2\xB7  %s", as_mode_name(t->mode));
    sheet_title(title, "8 px grid  \xC2\xB7  4 px baseline");
    const float y0 = AS_U(11), dx = AS_U(14);
    float x = AS_MARGIN;
    swatch(x, y0, "Ground", t->bg_top); swatch(x + dx, y0, "Surface 1", t->surface1);
    swatch(x + dx * 2, y0, "Surface 3", t->surface3); swatch(x + dx * 3, y0, "Well", t->well);
    swatch(x + dx * 4, y0, "Text", t->text); swatch(x + dx * 5, y0, "Text 2", t->text2);
    swatch(x + dx * 6, y0, "Accent", t->accent); swatch(x + dx * 7, y0, "Danger", t->danger);
    static const struct { AsType t; const char *name, *sample; } TS[] = {
        { AS_T_DISPLAY, "Display 40/48", "Harbour Lights" },
        { AS_T_TITLE, "Title 28/36", "Lantern Keep" },
        { AS_T_HEADING, "Heading 20/28", "Recently played" },
        { AS_T_LABEL, "Label 18/24", "Resume  \xC2\xB7  Options" },
        { AS_T_BODY, "Body 18/24", "Your resume point is kept." },
        { AS_T_CALLOUT, "Callout 18/24", "Adventure  \xC2\xB7  14 h played" },
        { AS_T_META, "Meta 17/24", "Saved 2 hours ago  \xC2\xB7  21:40" },
    };
    float y = AS_U(27);
    for (size_t i = 0; i < AS_LEN(TS); i++) {
        const AsTypeSpec *a = as_type(TS[i].t), *m = as_type(AS_T_META);
        float base = y + roundf((a->lh - as_line_h(a->px, a->weight)) * 0.5f) + as_ascent(a->px, a->weight);
        float my = base - as_ascent(m->px, m->weight) - roundf((m->lh - as_line_h(m->px, m->weight)) * 0.5f);
        as_txt(AS_T_META, TS[i].name, AS_MARGIN, my, t->text3, AS_AL_LEFT);
        as_txt(TS[i].t, TS[i].sample, AS_U(20), y, t->text, AS_AL_LEFT);
        y += as_txt_h(TS[i].t) + AS_U(1);
    }
    const float ex = AS_U(72);
    as_txt(AS_T_META, "Raised  \xC2\xB7  lit from above", ex, AS_U(27), t->text3, AS_AL_LEFT);
    for (int e = 0; e < 3; e++) {
        AsRect r = as_rect(ex + e * AS_U(14), AS_U(30), AS_U(12), AS_U(10));
        as_surface(r, AS_R_LG, AS_RAISED, e * 0.5f);
        char n[8]; snprintf(n, sizeof(n), "%d", e + 1);
        as_txt_mid(AS_T_LABEL, n, r, t->text2, AS_AL_CENTER);
    }
    as_txt(AS_T_META, "Sunken well  \xC2\xB7  radii 4 / 8 / 12 / 16 / 24", ex, AS_U(44), t->text3, AS_AL_LEFT);
    as_surface(as_rect(ex, AS_U(47), AS_U(12), AS_U(10)), AS_R_LG, AS_SUNKEN, 0);
    static const int RAD[] = { AS_R_XS, AS_R_SM, AS_R_MD, AS_R_LG, AS_R_XL };
    for (int i = 0; i < 5; i++) {
        AsRect r = as_rect(ex + AS_U(14) + i * AS_U(6), AS_U(48), AS_U(5), AS_U(5));   /* 40 x 40, true radius */
        as_fill(r, (float)RAD[i], t->light ? t->well : t->surface3);
    }
}

/* ================================================================== 10. icons
 * 10 x 5 cells of 80 x 72, 8 apart, from (32, 88) */
static void g10_enter(void) {}
static void g10_frame(void) {
    const AsTheme *t = TH;
    as_ambient(as_hexa(0, 0));
    as_backdrop();
    sheet_title("Icons", "Mage Icons  \xC2\xB7  stroke, filled for on-states and transport");
    static const struct { AsIcon f; const char *n; } IC[] = {
        { as_icon_play, "play" }, { as_icon_pause, "pause" }, { as_icon_prev, "prev" }, { as_icon_next, "next" },
        { as_icon_shuffle, "shuffle" }, { as_icon_repeat, "repeat" }, { as_icon_volume, "volume" }, { as_icon_queue, "queue" },
        { as_icon_music, "music" }, { as_icon_film, "film" }, { as_icon_book, "book" }, { as_icon_image, "image" },
        { as_icon_gamepad, "gamepad" }, { as_icon_heart, "heart" }, { as_icon_heart_fill, "heart on" }, { as_icon_star, "star" },
        { as_icon_star_fill, "star on" }, { as_icon_check, "check" }, { as_icon_close, "close" }, { as_icon_plus, "plus" },
        { as_icon_info, "info" }, { as_icon_warning, "warning" }, { as_icon_clock, "clock" }, { as_icon_home, "home" },
        { as_icon_grid, "grid" }, { as_icon_list, "list" }, { as_icon_search, "search" }, { as_icon_gear, "gear" },
        { as_icon_folder, "folder" }, { as_icon_download, "download" }, { as_icon_trash, "trash" }, { as_icon_refresh, "refresh" },
        { as_icon_more, "more" }, { as_icon_moon, "moon" }, { as_icon_sun, "sun" }, { as_icon_wifi, "wifi" },
        { as_icon_user, "user" }, { as_icon_display, "display" }, { as_icon_chevron_right, "chevron" }, { as_icon_chevron_down, "chevron" },
    };
    const int cols = 10;
    const float cw = AS_U(10), ch = AS_U(9), gap = AS_U(1);
    for (size_t i = 0; i < AS_LEN(IC); i++) {
        AsRect cell = as_rect(AS_MARGIN + (i % cols) * (cw + gap), AS_U(11) + (i / cols) * (ch + gap), cw, ch);
        as_surface(cell, AS_R_MD, AS_FLAT, 0);
        IC[i].f(as_cx(cell), cell.y + AS_U(3), AS_U(3), t->text);   /* 24 px icon, 12 px from the top */
        as_txt(AS_T_META, IC[i].n, as_cx(cell), cell.y + AS_U(5), t->text3, AS_AL_CENTER);
    }
}

/* ================================================================== 11. in-game quick menu
 * The game keeps running underneath, paused, washed by the ground at 88%.
 * top bar: title + session meta · actions x 32..336 (6 rows of 56) · 32 · slots x 368..928:
 * section y 88..120 · 3 x 2 slots of 176 (art 176 x 96 · 8 · label 24 · meta 20), 16 / 24 apart */
static struct { int zone, row, mode; AsGrid slots; bool filled[6]; } G11;
static const char *const SLOT_PLACE[] = { "Bell Tower", "Mill Road", "The Undercroft", "North Gate", NULL, NULL };
static const char *const SLOT_WHEN[] = { "Autosave  \xC2\xB7  21:32", "Slot 1  \xC2\xB7  20:58", "Slot 2  \xC2\xB7  Yesterday", "Slot 3  \xC2\xB7  Monday", "Slot 4", "Slot 5" };
enum { QM_RESUME, QM_SAVE, QM_LOAD, QM_RESET, QM_SETTINGS, QM_QUIT, QM_ROWS };
static void g11_enter(void) {
    memset(&G11, 0, sizeof(G11));
    G11.zone = 1; G11.row = QM_LOAD; G11.mode = QM_LOAD;
    G11.slots.count = 6; G11.slots.cols = 3; G11.slots.index = 1;
    for (int i = 0; i < 4; i++) G11.filled[i] = true;
}
static void g11_row(int row) {
    G11.row = row;
    switch (row) {
    case QM_RESUME: as_toast_show(AS_TOAST_INFO, "Resuming Lantern Keep"); break;
    case QM_SAVE: case QM_LOAD:
        G11.mode = row; G11.zone = 1;
        /* saving lands on the first free slot, loading on the newest save */
        G11.slots.index = row == QM_SAVE ? 4 : 0;
        for (int i = 1; row == QM_SAVE && i < 6; i++) if (!G11.filled[i]) { G11.slots.index = i; break; }
        break;
    case QM_RESET: as_toast_show(AS_TOAST_INFO, "Reset asks first (see the dialog screen)"); break;
    case QM_SETTINGS: as_toast_show(AS_TOAST_INFO, "Opening Lantern Keep settings"); break;
    case QM_QUIT: as_toast_show(AS_TOAST_INFO, "Back to the library"); break;
    }
}
static void g11_slot(int i) {
    char m[64];
    if (G11.mode == QM_SAVE) {
        if (i == 0) { as_toast_show(AS_TOAST_ERROR, "The autosave slot is read-only"); return; }
        G11.filled[i] = true;
        snprintf(m, sizeof(m), "Saved to slot %d", i);
        as_toast_show(AS_TOAST_SUCCESS, m);
    } else if (G11.filled[i]) {
        snprintf(m, sizeof(m), "Loaded %s", SLOT_PLACE[i] ? SLOT_PLACE[i] : "save");
        as_toast_show(AS_TOAST_SUCCESS, m);
    } else as_toast_show(AS_TOAST_INFO, "This slot is empty");
}
/* An empty slot is a sunken well with a plus: something can go here. */
static AsGesture empty_slot(AsId id, AsRect r, float art_h, const char *label, bool focused) {
    const AsTheme *t = TH;
    AsGesture g = as_touch_item(id, r, 0);
    float f = as_focus_anim(id, focused);
    AsRect art = as_rect(r.x, r.y, r.w, art_h);
    as_surface(art, AS_R_MD, AS_SUNKEN, 0);
    as_icon_plus(as_cx(art), as_cy(art), AS_GLYPH, as_mix(t->text3, t->text, f));
    as_focus_ring(art, AS_R_MD, f);
    as_txt(AS_T_LABEL, "Empty", r.x, as_bottom(art) + AS_U(1), as_mix(t->text3, t->text2, f), AS_AL_LEFT);
    as_txt(AS_T_META, label, r.x, as_bottom(art) + AS_U(1) + as_txt_h(AS_T_LABEL), t->text3, AS_AL_LEFT);
    return g;
}
static void g11_frame(void) {
    if (G11.zone == 0) {
        if (as_nav(AS_UP) && G11.row > 0) G11.row--;
        if (as_nav(AS_DOWN) && G11.row < QM_ROWS - 1) G11.row++;
        if (as_nav(AS_RIGHT)) { G11.zone = 1; as_input_consume(); }
        if (as_pressed(AS_CONFIRM)) g11_row(G11.row);
        if (as_pressed(AS_BACK)) g11_row(QM_RESUME);      /* circle resumes the game: the menu is a pause */
    } else {
        if (as_nav(AS_LEFT) && G11.slots.index % 3 == 0) { G11.zone = 0; G11.row = G11.mode; as_input_consume(); }
        as_grid_nav(&G11.slots, 2.f);
        if (as_pressed(AS_CONFIRM)) g11_slot(G11.slots.index);
        if (as_pressed(AS_BACK)) { G11.zone = 0; G11.row = G11.mode; }
    }
    /* the paused game, then the ground washed over it so the menu reads in any mode */
    AsArt game = game_art(0);
    as_ambient(as_art_color(&game));
    game.title = NULL; game.mark = NULL;   /* a game frame, not a sleeve: no monogram or emblem */
    as_art(as_screen(), 0, &game);
    as_fill(as_screen(), 0, as_alpha(TH->bg_top, 0.88f));

    AsRect bar = as_frame_top();
    as_txt_mid(AS_T_TITLE, GAMES[0].title, bar, TH->text, AS_AL_LEFT);
    float tw = ceilf(as_txt_w(AS_T_TITLE, GAMES[0].title));
    as_txt_mid(AS_T_META, "Paused  \xC2\xB7  1 h 42 min this session", as_rect(bar.x + tw + AS_U(2), bar.y, AS_U(40), bar.h), TH->text3, AS_AL_LEFT);
    as_status(as_right(bar), as_cy(bar));

    AsRect body = as_frame_body();
    AsRect side = as_cut_left(&body, AS_U(38));
    as_cut_left(&body, AS_U(4));
    AsRowSpec rows[QM_ROWS] = {
        { as_icon_play, "Resume" },
        { as_icon_download, "Save state", NULL, NULL, AS_ACC_CHEVRON },
        { as_icon_clock, "Load state", NULL, NULL, AS_ACC_CHEVRON },
        { as_icon_refresh, "Reset game" },
        { as_icon_gear, "Game settings", NULL, NULL, AS_ACC_CHEVRON },
        { as_icon_home, "Quit to library" },
    };
    rows[G11.mode].selected = true;   /* the mode the slots are in */
    AsHit hit;
    as_group(as_id("g11.menu"), side.x, side.y, side.w, rows, QM_ROWS, G11.zone == 0 ? G11.row : -1, &hit);
    if (hit.gesture == AS_G_TAP) { G11.zone = 0; g11_row(hit.index); }

    as_section(as_cut_top(&body, AS_U(4)), G11.mode == QM_SAVE ? "Save to a slot" : "Load a save", "5 slots + autosave");
    as_cut_top(&body, AS_U(1));
    const float sw = AS_U(22), ah = AS_U(12), sh = ah + AS_U(1) + as_txt_h(AS_T_LABEL) + as_txt_h(AS_T_META);
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < 6; i++) {
            bool f = G11.zone == 1 && i == G11.slots.index;
            if ((pass == 1) != f) continue;   /* focused slot last, so its lift and ring sit on top */
            AsRect r = as_rect(body.x + (i % 3) * (sw + AS_U(2)), body.y + (i / 3) * (sh + AS_U(3)), sw, sh);
            AsId id = as_idx(as_id("g11.slot"), i);
            AsGesture g;
            if (G11.filled[i]) {
                AsArt a = { NULL, SLOT_PLACE[i] ? SLOT_PLACE[i] : "New save", SLOT_WHEN[i], as_hexa(0, 0), NULL };
                g = as_cover(id, r, sw / ah, &a, f);
                if (i == 0) as_badge(r.x + AS_U(1), r.y + AS_U(1) + AS_H_BADGE * 0.5f, "AUTO", false, AS_AL_LEFT);
            } else g = empty_slot(id, r, ah, SLOT_WHEN[i], f);
            if (g == AS_G_TAP) {
                if (G11.zone == 1 && i == G11.slots.index) g11_slot(i);
                else { G11.zone = 1; G11.slots.index = i; }
            }
        }

    if (G11.zone == 0) {
        AsHint h[] = { { AS_CONFIRM, 0, "Select" }, { AS_BACK, 0, "Resume game" } };
        gallery_hints(h, 2);
    } else {
        AsHint h[] = { { AS_CONFIRM, 0, G11.mode == QM_SAVE ? "Save here" : "Load" }, { AS_BACK, 0, "Back" } };
        gallery_hints(h, 2);
    }
}

/* ================================================================== 12. video player (paused)
 * Video is content, so its chrome always sits in Ink, whatever the system mode.
 * top bar: back + title · section y 160..192 · chapters y 200..340 (160 wide: art 88 · 8 · 24 · 20)
 * seek y 352..396 · transport y 416..480 (centres 96 apart) · hints */
typedef struct Chapter { const char *name; int start; } Chapter;
static const Chapter CHAPTERS[] = {
    { "Cold Open", 0 }, { "The Ferry", 412 }, { "Salt House", 1180 }, { "Harbour", 1904 },
    { "Night Shift", 2630 }, { "Lighthouse", 3305 }, { "The Letter", 3980 }, { "Fog Bank", 4610 },
    { "Low Water", 5140 }, { "Return", 5720 }, { "Morning", 6260 }, { "Credits", 6590 },
};
#define FILM_LEN 6760.f
static struct { float pos; bool playing; int zone, btn; AsList ch; float idle; bool chrome; } G12;
static int g12_chapter(void) { int c = 0; for (int i = 0; i < (int)AS_LEN(CHAPTERS); i++) if (G12.pos >= CHAPTERS[i].start) c = i; return c; }
static void g12_enter(void) {
    memset(&G12, 0, sizeof(G12));
    G12.pos = 2071; G12.zone = 2; G12.btn = 2; G12.chrome = true;
    as_list_set(&G12.ch, (int)AS_LEN(CHAPTERS), 3);
}
static void g12_seek_chapter(int c) { G12.pos = (float)CHAPTERS[AS_CLAMP(c, 0, (int)AS_LEN(CHAPTERS) - 1)].start; }
static void g12_press(int b) {
    switch (b) {
    case 0: as_toast_show(AS_TOAST_INFO, "Volume 60%"); break;
    case 1: g12_seek_chapter(G12.pos - CHAPTERS[g12_chapter()].start > 3 ? g12_chapter() : g12_chapter() - 1); break;
    case 2: G12.playing = !G12.playing; G12.idle = 0; break;
    case 3: g12_seek_chapter(g12_chapter() + 1); break;
    case 4: as_toast_show(AS_TOAST_INFO, "Subtitles: English  \xC2\xB7  Audio: Original"); break;
    }
}
static AsGesture g12_item(int i, AsRect r, bool focused, void *u) {
    (void)u;
    char t[16];
    as_format_time(t, sizeof(t), (float)CHAPTERS[i].start);
    AsArt a = { NULL, CHAPTERS[i].name, t, as_hexa(0, 0), NULL };
    AsGesture g = as_cover(as_idx(as_id("g12.ch"), i), r, r.w / AS_U(11), &a, focused);
    if (i == g12_chapter()) as_badge(r.x + AS_U(1), r.y + AS_U(1) + AS_H_BADGE * 0.5f, "NOW", true, AS_AL_LEFT);
    return g;
}
static void g12_frame(void) {
    AsMode saved = as_theme_mode();
    as_theme_set(AS_MODE_INK, as_theme_accent());
    if (G12.playing) G12.pos = AS_MIN(FILM_LEN, G12.pos + as_dt());
    /* while playing, the chrome steps aside after 3 s; any button or touch brings it back */
    bool any = as_nav(AS_UP) || as_nav(AS_DOWN) || as_nav(AS_LEFT) || as_nav(AS_RIGHT) || as_pressed(AS_CONFIRM) || as_pressed(AS_BACK);
    G12.idle = any ? 0 : G12.idle + as_dt();
    bool was = G12.chrome;
    G12.chrome = !G12.playing || G12.idle < 3.f;
    if (!was && any) as_input_consume();   /* the waking press only wakes */
    if (G12.chrome) {
        if (G12.zone == 0) {
            if (as_nav(AS_LEFT) && G12.btn > 0) G12.btn--;
            if (as_nav(AS_RIGHT) && G12.btn < 4) G12.btn++;
            if (as_nav(AS_UP)) G12.zone = 1;
            if (as_pressed(AS_CONFIRM)) g12_press(G12.btn);
        } else if (G12.zone == 1) {
            if (as_nav(AS_LEFT)) G12.pos = AS_MAX(0.f, G12.pos - 10);
            if (as_nav(AS_RIGHT)) G12.pos = AS_MIN(FILM_LEN, G12.pos + 10);
            if (as_nav(AS_UP) && !G12.playing) G12.zone = 2;
            if (as_nav(AS_DOWN)) G12.zone = 0;
            if (as_pressed(AS_CONFIRM)) g12_press(2);
        } else {
            as_list_nav(&G12.ch, true, 5.6f);
            if (as_nav(AS_DOWN)) G12.zone = 1;
            if (as_pressed(AS_CONFIRM)) { g12_seek_chapter(G12.ch.index); G12.playing = true; G12.zone = 0; G12.btn = 2; G12.idle = 0; }
        }
        if (as_pressed(AS_SQUARE)) g12_press(2);
        if (as_pressed(AS_TRIANGLE)) g12_press(4);
    } else if (G12.zone == 2) G12.zone = 0;
    if (G12.playing && G12.zone == 2) G12.zone = 0;   /* chapters only show while paused */
    if (as_pressed(AS_BACK) && G12.chrome) as_toast_show(AS_TOAST_INFO, "Back to Films");

    /* the frame: sample footage stands in as a dusky harbour (sky, water, a low sun) */
    const AsTheme *t = TH;
    AsRect scr = as_screen();
    as_fill_v(as_rect(0, 0, AS_SCREEN_W, AS_U(22)), 0, as_hex(0x26304A), as_hex(0x8A5A5E));
    as_fill_v(as_rect(0, AS_U(22), AS_SCREEN_W, AS_SCREEN_H - AS_U(22)), 0, as_hex(0x3B3F5C), as_hex(0x10131F));
    as_circle(AS_U(98), AS_U(17), AS_U(3), as_hexa(0xF6D2AE, 0.85f));

    /* every touch on the bare picture toggles the chrome (registered first, so controls win) */
    if (as_touch_block(as_id("g12.frame"), scr) == AS_G_TAP) { if (G12.chrome && G12.playing) G12.idle = 99; else G12.idle = 0; }

    float show = as_spring(as_id("g12.show"), G12.chrome ? 1.f : 0.f, AS_SPRING_SOFT);
    float paused = as_spring(as_id("g12.paused"), G12.playing ? 0.f : 1.f, AS_SPRING_SOFT);
    if (show > 0.01f) {
        as_alpha_push(show);
        /* shades top and bottom carry the chrome; the picture stays clear in the middle */
        as_fill_v(as_rect(0, 0, AS_SCREEN_W, AS_U(16)), 0, as_hexa(0x000000, 0.72f), as_hexa(0x000000, 0));
        float sh = AS_U(30) + AS_U(22) * paused;
        as_fill_v(as_rect(0, AS_SCREEN_H - sh, AS_SCREEN_W, sh), 0, as_hexa(0x000000, 0), as_hexa(0x000000, 0.88f));

        AsRect bar = as_frame_top();
        as_glyph(AS_BACK, bar.x + AS_GLYPH * 0.5f, as_cy(bar), AS_GLYPH);
        AsRect tl = as_rect(bar.x + AS_GLYPH + AS_U(2), bar.y, AS_U(60), bar.h);
        as_txt_mid(AS_T_HEADING, "The Long Quiet", tl, t->text, AS_AL_LEFT);
        float tw = ceilf(as_txt_w(AS_T_HEADING, "The Long Quiet"));
        char ch[48];
        snprintf(ch, sizeof(ch), "Chapter %d  \xC2\xB7  %s", g12_chapter() + 1, CHAPTERS[g12_chapter()].name);
        as_txt_mid(AS_T_META, ch, as_rect(tl.x + tw + AS_U(2), bar.y, AS_U(40), bar.h), t->text2, AS_AL_LEFT);
        as_status(as_right(bar), as_cy(bar));
        if (as_touch_item(as_id("g12.back"), as_rect(bar.x, bar.y, AS_U(6), bar.h), 0) == AS_G_TAP) as_input_inject(AS_BACK);

        if (paused > 0.01f) {
            as_alpha_push(paused);
            AsRect sec = as_rect(AS_MARGIN, AS_U(20) + roundf(AS_U(2) * (1 - paused)), AS_SCREEN_W - AS_MARGIN * 2, AS_U(4));
            char n[24];
            snprintf(n, sizeof(n), "%d chapters", (int)AS_LEN(CHAPTERS));
            as_section(sec, "Chapters", n);
            AsHit hit = as_shelf(as_id("g12.shelf"), as_rect(AS_MARGIN, as_bottom(sec) + AS_U(1), sec.w, AS_U(11) + AS_U(1) + as_txt_h(AS_T_LABEL) + as_txt_h(AS_T_META)),
                                 &G12.ch, AS_U(20), AS_U(2), G12.zone == 2, g12_item, NULL);
            if (hit.gesture == AS_G_TAP) {
                if (G12.zone == 2 && hit.index == G12.ch.index) { g12_seek_chapter(hit.index); G12.playing = true; G12.zone = 0; G12.btn = 2; G12.idle = 0; }
                else { G12.zone = 2; as_list_focus(&G12.ch, hit.index, 5.6f); }
            }
            as_alpha_pop();
        }

        float np = as_seek(as_id("g12.seek"), as_rect(AS_MARGIN, AS_U(44), AS_SCREEN_W - AS_MARGIN * 2, AS_U(3) + as_txt_h(AS_T_META)), G12.pos, FILM_LEN, G12.zone == 1);
        if (np != G12.pos) { G12.pos = np; G12.zone = 1; G12.idle = 0; }

        const float cy = AS_U(56), cx = AS_SCREEN_W * 0.5f;
        struct { float x, d; AsIcon ic; } B[5] = {
            { AS_MARGIN + AS_U(3), AS_U(6), as_icon_volume }, { cx - AS_U(12), AS_U(6), as_icon_prev },
            { cx, AS_U(8), G12.playing ? as_icon_pause : as_icon_play }, { cx + AS_U(12), AS_U(6), as_icon_next },
            { AS_SCREEN_W - AS_MARGIN - AS_U(3), AS_U(6), as_icon_more },
        };
        for (int i = 0; i < 5; i++)
            if (as_icon_button(as_idx(as_id("g12.btn"), i), B[i].x, cy, B[i].d, B[i].ic, i == 2, G12.zone == 0 && G12.btn == i) == AS_G_TAP) {
                G12.zone = 0; G12.btn = i; G12.idle = 0; g12_press(i);
            }

        AsHint hp[] = { { AS_UP, AS_DOWN, "Move" }, { AS_CONFIRM, 0, G12.zone == 2 ? "Play chapter" : "Select" }, { AS_TRIANGLE, 0, "Subtitles" }, { AS_BACK, 0, "Back" } };
        gallery_hints(hp, 4);
        as_alpha_pop();
    }
    as_theme_set(saved, as_theme_accent());
}

const Scene SCENES[] = {
    { "games", g1_enter, g1_frame },
    { "home", g2_enter, g2_frame },
    { "now_playing", g3_enter, g3_frame },
    { "albums", g4_enter, g4_frame },
    { "settings", g5_enter, g5_frame },
    { "dialog", g6_enter_all, g6_frame },
    { "states", g7_enter, g7_frame },
    { "controls", g8_enter, g8_frame },
    { "foundations", g9_enter, g9_frame },
    { "icons", g10_enter, g10_frame },
    { "quick_menu", g11_enter, g11_frame },
    { "video", g12_enter, g12_frame },
};
const int SCENE_COUNT = (int)AS_LEN(SCENES);
