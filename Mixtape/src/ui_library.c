/* Browsing: the Home and Library tabs, the lists the Library menu opens, and the album, playlist
 * and artist pages.
 *
 * Tabs      top bar: Home / Library tabs + settings + status · mini player y 416..480 on a fade
 *           of the ground. Home: see ui_home.c. Library: a menu of 56 rows from y 88
 *           (Playlists, Artists, Albums, Songs, Folders), each with its count.
 * Lists     back bar "Library" + the list's name · playlists: 6 x 136 grid from y 96 · artists:
 *           72 rows with a 48 round avatar · albums: sort chips y 88..128, grid from y 152 (rows
 *           216) · songs: 72 rows from y 88.
 * Album     art 232 at (32, 88) · small Play / Shuffle at y 336 · column x 296: title 36 /
 *           meta 24 / tracks from y 168 (56 rows; 72 when tracks have different artists).
 *           A playlist page is the same, with its collage and the artist under each song.
 * Artist    name 36 / meta 24 at y 88 with Play all / Shuffle on the right · then a page that
 *           scrolls from y 168: "Songs" (56 rows, five of them until "Show all"), "Albums"
 *           (a shelf of 136 covers). */
#include "mixtape.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const TABS[] = { "Home", "Library" };
static const char *const SORTS[] = { "By artist", "Recently added" };
enum { MENU_NONE, MENU_ALBUM, MENU_TRACK, MENU_ARTIST, MENU_PLAYLIST };
static int g_menu_kind, g_menu_target;

#define CW AS_U(17)
#define GAP AS_U(2)
float mixtape_cover_h(void) { return CW + AS_U(1) + as_txt_h(AS_T_LABEL) + as_txt_h(AS_T_META) + AS_U(3); }
#define row_h mixtape_cover_h

/* ------------------------------------------------------------------ shared */
void mixtape_settings_button(void) {
#ifdef AS_PSP_SCALE
    return;   /* no touchscreen: START opens Settings (the hint bar says so) */
#endif
    AsRect bar = as_frame_top();
    float cx = as_right(bar) - AS_U(17), cy = as_cy(bar);
    if (as_icon_button(as_id("mixtape.gear"), cx, cy, AS_U(5), as_icon_gear, false, false) == AS_G_TAP) push(SCR_SETTINGS);
}

void mixtape_album_menu(int album) {
    const Album *a = &g_lib->albums[album];
    McMenuItem it[] = {
        { as_icon_play, "Play", NULL, false },
        { as_icon_shuffle, "Shuffle", NULL, false },
        { as_icon_queue, "Play next", NULL, false },
        { as_icon_plus, "Add to queue", NULL, false },
        { as_icon_user, "Go to artist", a->artist, false },
    };
    g_menu_kind = MENU_ALBUM;
    g_menu_target = album;
    mc_menu_open(&A.menu, a->title, it, a->artist_idx >= 0 ? 5 : 4);
}

static void artist_menu(int artist) {
    McMenuItem it[] = { { as_icon_play, "Play all", NULL, false }, { as_icon_shuffle, "Shuffle", NULL, false } };
    g_menu_kind = MENU_ARTIST;
    g_menu_target = artist;
    mc_menu_open(&A.menu, g_lib->artists[artist].name, it, 2);
}

static void playlist_menu(int playlist) {
    McMenuItem it[] = {
        { as_icon_play, "Play", NULL, false },
        { as_icon_shuffle, "Shuffle", NULL, false },
        { as_icon_queue, "Play next", NULL, false },
        { as_icon_plus, "Add to queue", NULL, false },
    };
    g_menu_kind = MENU_PLAYLIST;
    g_menu_target = playlist;
    mc_menu_open(&A.menu, g_lib->playlists[playlist].name, it, 4);
}

static void queue_tracks(const int *tracks, int n, bool next) {
    if (next) for (int i = n - 1; i >= 0; i--) pl_play_next(g_lib->tracks[tracks[i]].path);
    else for (int i = 0; i < n; i++) pl_add(g_lib->tracks[tracks[i]].path);
    as_toast_show(AS_TOAST_SUCCESS, next ? "Playing next" : "Added to the queue");
}

/* The menu is drawn by whichever screen is on top; results come back here. */
void mixtape_menu_frame(void) {
    int c = mc_menu_frame(&A.menu);
    if (c < 0) { if (c == -2) g_menu_kind = MENU_NONE; return; }
    int k = g_menu_kind, t = g_menu_target;
    g_menu_kind = MENU_NONE;
    if (k == MENU_TRACK) { mixtape_track_menu_result(c); return; }
    if (k == MENU_ALBUM) {
        const Album *a = &g_lib->albums[t];
        switch (c) {
        case 0: mixtape_play_album(t, 0, false); break;
        case 1: mixtape_play_album(t, 0, true); break;
        case 2: queue_tracks(a->tracks, a->ntracks, true); break;
        case 3: queue_tracks(a->tracks, a->ntracks, false); break;
        case 4: A.artist = a->artist_idx; push(SCR_ARTIST); break;
        }
    } else if (k == MENU_PLAYLIST) {
        const Playlist *p = &g_lib->playlists[t];
        if (c <= 1) mixtape_play_playlist(t, 0, c == 1);
        else queue_tracks(p->tracks, p->ntracks, c == 2);
    } else if (k == MENU_ARTIST) mixtape_play_artist(t, c == 1);
}

static void shuffle_all(void) {
    if (!g_lib->ntracks) return;
    const char **p = malloc(sizeof(char *) * (size_t)g_lib->ntracks);
    if (!p) return;
    for (int i = 0; i < g_lib->ntracks; i++) p[i] = g_lib->tracks[i].path;
    pl_play(p, g_lib->ntracks, -1, true);
    free(p);
    mixtape_open_player();
}

static AsArt album_art(int i, char size) {
    const Album *a = &g_lib->albums[i];
    AsArt art = { art_get(size, album_art_path(i)), a->title, a->artist, as_hexa(0, 0), as_icon_music };
    return art;
}

static AsArt playlist_art(int i, char size) {
    const Playlist *p = &g_lib->playlists[i];
    AsArt art = { art_playlist(size, i), p->name, mixtape_count(p->ntracks, "song"), as_hexa(0, 0), as_icon_list };
    return art;
}

void mixtape_empty_or_scanning(AsRect body) {
    int found;
    if (lib_scanning(&found)) {
        float cy = as_cy(body);
        as_spinner(as_cx(body), cy - AS_U(4), AS_U(5), TH->accent);
        as_txt(AS_T_HEADING, "Reading your music\xE2\x80\xA6", as_cx(body), cy + AS_U(1), TH->text, AS_AL_CENTER);
        char m[64];
        snprintf(m, sizeof m, "%d song%s so far", found, found == 1 ? "" : "s");
        as_txt(AS_T_CALLOUT, m, as_cx(body), cy + AS_U(5), TH->text2, AS_AL_CENTER);
        return;
    }
    char line[MC_PATH + 160];
    if (lib_root_blocked()) {
        snprintf(line, sizeof line, "The Vita isn't letting Mixtape read %s. Put your music in another folder, such as ux0:data/music, and choose it in Settings \xE2\x86\x92 Library.", A.root);
        as_empty(body, as_icon_warning, "Mixtape can't read this folder", line, AS_SQUARE, "Rescan");
        return;
    }
    snprintf(line, sizeof line, "Copy music into %s on your Vita (or pick another folder in Settings), then rescan.", A.root);
    as_empty(body, as_icon_music, "No music yet", line, AS_SQUARE, "Rescan");
}

/* ------------------------------------------------------------------ cover grids */
/* index -> what the grid shows there (albums in the chosen order, or playlists) */
typedef AsArt (*GridArt)(int i);
static AsArt grid_album(int i) { return album_art(A.sort ? g_lib->recent[i] : i, 's'); }
static AsArt grid_playlist(int i) { return playlist_art(i, 's'); }

/* A 6-column grid of covers between y0 and y1. Returns the tapped index; *opts the long-pressed.
 * The covers of the rows just past the screen are asked for after the visible ones, so they're
 * usually ready by the time they scroll in. */
/* clip_top: where scrolled covers are cut off (room above the first row for the focus lift, and
 * clear of anything drawn above the grid) */
static int cover_grid(AsId id, AsGrid *g, float y0, float clip_top, float y1, bool focused, GridArt art, int *opts) {
    const float rh = row_h();
    float vis = (y1 - y0) / rh;
    int rows = (g->count + 5) / 6;
    g->scroll = as_touch_scroll(as_idx(id, 1), as_rect(0, y0, AS_SCREEN_W, y1 - y0), false, &g->scroll_target, rh, AS_MAX(0.f, rows - vis));
    int act = -1;
    as_clip_push(as_rect(0, clip_top, AS_SCREEN_W, y1 - clip_top));
    int r0 = AS_MAX(0, (int)floorf(g->scroll) - 1), r1 = AS_MIN(rows - 1, (int)ceilf(g->scroll + vis));
    for (int pass = 0; pass < 2; pass++)
        for (int i = r0 * 6; i < AS_MIN(g->count, (r1 + 1) * 6); i++) {
            bool f = focused && i == g->index;
            if ((pass == 1) != f) continue;
            int r = i / 6, c = i % 6;
            AsArt a = art(i);
            AsRect cr = as_rect(AS_MARGIN + c * (CW + GAP), roundf(y0 + (r - g->scroll) * rh), CW, rh);
            AsGesture ge = as_cover(as_idx(id, i), cr, 1.f, &a, f);
            if (ge == AS_G_TAP) { g->index = i; act = i; }
            else if (ge == AS_G_LONG_PRESS) { g->index = i; *opts = i; }
        }
    for (int i = (r1 + 1) * 6; i < AS_MIN(g->count, (r1 + 3) * 6); i++) art(i);   /* read ahead */
    as_clip_pop();
    as_scrollbar(as_rect(0, y0, AS_SCREEN_W - AS_U(2), y1 - y0), g->scroll, vis, (float)rows);
    return act;
}

/* ------------------------------------------------------------------ tabs */
static int lib_count(int i) {
    switch (i) {
    case LIST_PLAYLISTS: return g_lib->nplaylists;
    case LIST_ARTISTS: return g_lib->nartists;
    case LIST_ALBUMS: return g_lib->nshown;
    case LIST_SONGS: return g_lib->ntracks;
    default: return -1;
    }
}

static void open_list(int i) {
    A.list = i;
    push(i == LIST_FOLDERS ? SCR_FOLDERS : SCR_LIST);
}

/* The Library menu: one row per list, with how many it holds */
static void library_menu(AsRect body, float bottom, bool menu) {
    static const AsIcon ICONS[LIST_COUNT] = { as_icon_list, as_icon_user, as_icon_grid, as_icon_music, as_icon_folder };
    AsList *l = &A.libmenu;
    if (l->count != LIST_COUNT) as_list_set(l, LIST_COUNT, 0);
    const float rh = AS_H_ROW;
    if (!menu && A.zone == 1) {
        if (as_nav(AS_DOWN) && pl_active() && l->index == l->count - 1) { A.zone = 2; as_input_consume(); }
        else if (as_nav(AS_UP) || as_nav(AS_DOWN)) as_list_nav(l, false, (bottom - body.y) / rh);
        if (as_pressed(AS_CONFIRM)) { open_list(l->index); return; }
    }
    for (int i = 0; i < LIST_COUNT; i++) {
        char v[24] = "";
        int n = lib_count(i);
        if (n >= 0) snprintf(v, sizeof v, "%d", n);
        AsRowSpec row = { ICONS[i], LIST_NAMES[i], NULL, v[0] ? v : NULL, v[0] ? AS_ACC_VALUE : AS_ACC_CHEVRON };
        AsRect rr = as_rect(body.x - AS_U(2), body.y + i * rh, body.w + AS_U(4), rh);
        if (as_row(as_idx(as_id("lib.menu"), i), rr, &row, !menu && A.zone == 1 && i == l->index) == AS_G_TAP) {
            l->index = i; A.zone = 1; open_list(i); return;
        }
    }
}

void scr_library(void) {
    bool menu = mc_menu_active(&A.menu);
    AsRect body = as_frame_body();
    bool mini = pl_active();
    float bottom = mini ? AS_U(52) : as_bottom(body);
    if (!menu) {
        if (as_tabs_nav(&A.tab, TAB_COUNT, false)) A.zone = 1;
        if (as_pressed(AS_START)) { push(SCR_SETTINGS); return; }
        if (as_pressed(AS_SQUARE)) { if (g_lib->ntracks) shuffle_all(); else mixtape_rescan(); }
    }
    if (!mini || A.zone == 0) A.zone = 1;
    if (!mini && A.zone == 2) A.zone = 1;

    as_ambient(A.tab == TAB_HOME ? mixtape_home_ambient() : as_hexa(0, 0));
    as_backdrop();
    AsRect bar = as_frame_top();
    int tt = as_tabs(as_id("mixtape.tabs"), bar, TABS, TAB_COUNT, A.tab);
    if (tt >= 0 && tt != A.tab) { A.tab = tt; A.zone = 1; }
    mixtape_settings_button();
    as_status(as_right(bar), as_cy(bar));

    Screen before = top();
    bool has = g_lib->ntracks > 0;
    if (A.tab == TAB_HOME) scr_home(body, bottom, menu);
    else library_menu(body, bottom, menu);
    if (top() != before) return;

    if (mini) {
        if (!menu && A.zone == 2) {
            if (as_nav(AS_UP)) A.zone = 1;
            if (as_pressed(AS_CONFIRM)) { push(SCR_NOW); return; }
        }
        if (mixtape_mini(as_rect(body.x, AS_U(52), body.w, AS_H_MINI), !menu && A.zone == 2)) { push(SCR_NOW); return; }
    }

    if (!menu) {
        AsHint h[5];
        int n = 0;
        h[n++] = (AsHint){ AS_L, AS_R, "Switch tab" };
        if (A.zone == 2) h[n++] = (AsHint){ AS_CONFIRM, 0, "Now Playing" };
        else if (A.tab == TAB_LIBRARY || has) h[n++] = (AsHint){ AS_CONFIRM, 0, "Open" };
        if (A.tab == TAB_HOME && has && A.zone == 1) h[n++] = (AsHint){ AS_TRIANGLE, 0, "Options" };
        h[n++] = (AsHint){ AS_SQUARE, 0, has ? "Shuffle all" : "Rescan" };
        h[n++] = (AsHint){ AS_START, 0, "Settings" };
        as_hints(as_frame_hints(), h, n);
    }
    mixtape_menu_frame();
}

/* ------------------------------------------------------------------ lists */
static int g_lzone;   /* 0 sort chips (albums), 1 the list, 2 mini player */

void scr_list_enter(void) { g_lzone = 1; }

/* artist rows: a round avatar in a 48 slot */
static AsArt g_avatar;
static void avatar_icon(float cx, float cy, float s, AsColor c) {
    (void)c;
    as_art(as_rect(roundf(cx - s * 0.5f), roundf(cy - s * 0.5f), s, s), s * 0.5f, &g_avatar);
}

/* A scrolling list of rows; returns the tapped row, *opts the long-pressed one */
typedef void (*RowFn)(int i, AsRowSpec *row, char *detail, size_t dn, char *value, size_t vn);
static int row_list(AsId id, AsList *l, AsRect area, float rh, bool focused, RowFn fn, int *opts) {
    float vis = area.h / rh;
    l->scroll = as_touch_scroll(id, area, false, &l->scroll_target, rh, AS_MAX(0.f, l->count - vis));
    as_clip_push(as_rect(0, area.y - AS_HALF, AS_SCREEN_W, area.h + AS_HALF));
    int act = -1;
    int i0 = AS_MAX(0, (int)floorf(l->scroll)), i1 = AS_MIN(l->count - 1, (int)ceilf(l->scroll + vis));
    for (int pass = 0; pass < 2; pass++)
        for (int i = i0; i <= i1; i++) {
            bool f = focused && i == l->index;
            if ((pass == 1) != f) continue;
            char detail[400] = "", value[32] = "";
            AsRowSpec row = { 0 };
            fn(i, &row, detail, sizeof detail, value, sizeof value);
            AsRect rr = as_rect(area.x - AS_U(2), roundf(area.y + (i - l->scroll) * rh), area.w + AS_U(4), rh);
            AsGesture ge = as_row(as_idx(id, i), rr, &row, f);
            if (ge == AS_G_TAP) { l->index = i; act = i; }
            else if (ge == AS_G_LONG_PRESS) { l->index = i; *opts = i; }
        }
    as_clip_pop();
    as_scrollbar(as_rect(area.x, area.y, area.w + AS_U(2), area.h), l->scroll, vis, (float)l->count);
    return act;
}

static void song_row(int i, AsRowSpec *row, char *detail, size_t dn, char *value, size_t vn) {
    const Track *t = &g_lib->tracks[g_lib->songs[i]];
    snprintf(detail, dn, "%s  \xC2\xB7  %s", t->artist, t->album);
    if (t->dur_ms > 0) as_format_time(value, vn, t->dur_ms / 1000.f);
    *row = (AsRowSpec){ as_icon_music, t->title, detail, value[0] ? value : NULL, value[0] ? AS_ACC_VALUE : AS_ACC_NONE };
    row->selected = pl_active() && !strcmp(pl_now()->path, t->path);
}

static void artist_row(int i, AsRowSpec *row, char *detail, size_t dn, char *value, size_t vn) {
    (void)value; (void)vn;
    const Artist *ar = &g_lib->artists[i];
    snprintf(detail, dn, "%s  \xC2\xB7  %s", mixtape_count(ar->nalbums, "album"), mixtape_count(ar->ntracks, "song"));
    *row = (AsRowSpec){ avatar_icon, ar->name, detail, NULL, AS_ACC_CHEVRON };
    row->icon_w = AS_U(6);
    g_avatar = (AsArt){ art_get('a', album_art_path(ar->albums[0])), ar->name, NULL, as_hexa(0, 0), NULL };
}

void scr_list(void) {
    bool menu = mc_menu_active(&A.menu);
    AsRect body = as_frame_body();
    bool mini = pl_active();
    float bottom = mini ? AS_U(52) : as_bottom(body);
    int kind = A.list;
    if (!mini && g_lzone == 2) g_lzone = 1;
    if (kind != LIST_ALBUMS && g_lzone == 0) g_lzone = 1;
    if (!menu) {
        if (as_pressed(AS_BACK)) { pop(); return; }
        if (as_pressed(AS_START)) { push(SCR_SETTINGS); return; }
        if (g_lzone == 2) {
            if (as_nav(AS_UP)) g_lzone = 1;
            if (as_pressed(AS_CONFIRM)) { push(SCR_NOW); return; }
        }
    }
    A.albums.cols = A.playlists.cols = 6;
    A.albums.count = g_lib->nshown;
    A.playlists.count = g_lib->nplaylists;
    A.artists.count = g_lib->nartists;
    A.songs.count = g_lib->ntracks;

    AsColor amb = as_hexa(0, 0);
    if (kind == LIST_ALBUMS && g_lib->nshown) { AsArt a = grid_album(AS_MIN(A.albums.index, g_lib->nshown - 1)); amb = as_art_color(&a); }
    else if (kind == LIST_PLAYLISTS && g_lib->nplaylists) { AsArt a = grid_playlist(AS_MIN(A.playlists.index, g_lib->nplaylists - 1)); amb = as_art_color(&a); }
    as_ambient(amb);
    as_backdrop();
    mc_back_bar("Library", LIST_NAMES[kind]);
    mixtape_settings_button();

    bool foc = !menu && g_lzone == 1;
    int act = -1, opts = -1;
    AsRect all = as_rect(body.x, body.y, body.w, bottom - body.y);
    if (!g_lib->ntracks) mixtape_empty_or_scanning(all);
    else if (kind == LIST_PLAYLISTS) {
        if (!g_lib->nplaylists) {
            as_empty(all, as_icon_list, "No playlists yet",
                     "A folder of songs from different albums shows up here as a playlist, and so does an .m3u file in your music folder.", AS_NO_BTN, NULL);
        } else {
            float y0 = body.y + AS_U(1);
            AsGrid *g = &A.playlists;
            if (foc) {
                if (as_nav(AS_DOWN) && mini && as_grid_row(g) == (g->count - 1) / 6) { g_lzone = 2; as_input_consume(); }
                else if (as_nav(AS_UP) || as_nav(AS_DOWN) || as_nav(AS_LEFT) || as_nav(AS_RIGHT)) as_grid_nav(g, (bottom - y0) / row_h());
            }
            act = cover_grid(as_id("list.playlists"), g, y0, y0 - AS_U(3), bottom, foc, grid_playlist, &opts);
            if (foc && as_pressed(AS_CONFIRM)) act = g->index;
            if (foc && as_pressed(AS_TRIANGLE)) opts = g->index;
            if (act >= 0) { g_lzone = 1; A.playlist = act; push(SCR_PLAYLIST); return; }
            if (opts >= 0) { g_lzone = 1; playlist_menu(opts); }
        }
    } else if (kind == LIST_ARTISTS) {
        AsList *l = &A.artists;
        const float rh = AS_H_ROW_DETAIL;
        AsRect area = as_rect(body.x, body.y, body.w, bottom - body.y - AS_U(1));
        if (foc) {
            if (as_nav(AS_DOWN) && mini && l->index == l->count - 1) { g_lzone = 2; as_input_consume(); }
            else if (as_nav(AS_UP) || as_nav(AS_DOWN)) as_list_nav(l, false, area.h / rh);
        }
        act = row_list(as_id("list.artists"), l, area, rh, foc, artist_row, &opts);
        if (foc && as_pressed(AS_CONFIRM)) act = l->index;
        if (foc && as_pressed(AS_TRIANGLE)) opts = l->index;
        if (act >= 0) { g_lzone = 1; A.artist = act; push(SCR_ARTIST); return; }
        if (opts >= 0) { g_lzone = 1; artist_menu(opts); }
    } else if (kind == LIST_ALBUMS) {
        AsGrid *g = &A.albums;
        float x = body.x;
        for (int i = 0; i < 2; i++) {
            float w = as_chip_w(SORTS[i]);
            if (as_chip(as_idx(as_id("mixtape.sort"), i), as_rect(x, body.y, w, AS_H_CHIP), SORTS[i], A.sort == i, !menu && g_lzone == 0 && A.sort == i) == AS_G_TAP) {
                A.sort = i; g->index = 0; g->scroll_target = 0; art_prebuild();
            }
            x += w + AS_U(1);
        }
        /* covers are cut off 16 px below the chips, not against them, and the grid sits 16 px
         * under that so the focus lift still fits */
        const float clip_top = body.y + AS_H_CHIP + AS_U(2), y0 = clip_top + AS_U(2);
        if (!menu && g_lzone == 0) {
            if (as_nav(AS_LEFT) || as_nav(AS_RIGHT)) { A.sort ^= 1; g->index = 0; g->scroll_target = 0; art_prebuild(); }
            if (as_nav(AS_DOWN)) g_lzone = 1;
        } else if (foc) {
            if (as_nav(AS_UP) && as_grid_row(g) == 0) { g_lzone = 0; as_input_consume(); }
            else if (as_nav(AS_DOWN) && mini && as_grid_row(g) == (g->count - 1) / 6) { g_lzone = 2; as_input_consume(); }
            else if (as_nav(AS_UP) || as_nav(AS_DOWN) || as_nav(AS_LEFT) || as_nav(AS_RIGHT)) as_grid_nav(g, (bottom - y0) / row_h());
        }
        act = cover_grid(as_id("mixtape.albums"), g, y0, clip_top, bottom, foc, grid_album, &opts);
        if (foc && as_pressed(AS_CONFIRM)) act = g->index;
        if (foc && as_pressed(AS_TRIANGLE)) opts = g->index;
        if (act >= 0) { g_lzone = 1; A.album = A.sort ? g_lib->recent[act] : act; push(SCR_ALBUM); return; }
        if (opts >= 0) { g_lzone = 1; mixtape_album_menu(A.sort ? g_lib->recent[opts] : opts); }
    } else {
        AsList *l = &A.songs;
        const float rh = AS_H_ROW_DETAIL;
        AsRect area = as_rect(body.x, body.y, body.w, bottom - body.y - AS_U(1));
        if (foc) {
            if (as_nav(AS_DOWN) && mini && l->index == l->count - 1) { g_lzone = 2; as_input_consume(); }
            else if (as_nav(AS_UP) || as_nav(AS_DOWN)) as_list_nav(l, false, area.h / rh);
        }
        act = row_list(as_id("mixtape.song"), l, area, rh, foc, song_row, &opts);
        if (foc && as_pressed(AS_CONFIRM)) act = l->index;
        if (foc && as_pressed(AS_TRIANGLE)) opts = l->index;
        if (act >= 0) {   /* play the song list from here, in order */
            const char **p = malloc(sizeof(char *) * (size_t)l->count);
            if (p) {
                for (int i = 0; i < l->count; i++) p[i] = g_lib->tracks[g_lib->songs[i]].path;
                pl_play(p, l->count, act, false);
                free(p);
            }
            g_lzone = 1;
            mixtape_open_player();
            return;
        }
        if (opts >= 0) { g_lzone = 1; g_menu_kind = MENU_TRACK; mixtape_track_menu(g_lib->songs[opts], false); }
    }

    if (mini && mixtape_mini(as_rect(body.x, AS_U(52), body.w, AS_H_MINI), !menu && g_lzone == 2)) { push(SCR_NOW); return; }
    if (!menu) {
        AsHint h[5];
        int n = 0;
        bool any = lib_count(kind) > 0;
        if (g_lzone == 2) h[n++] = (AsHint){ AS_CONFIRM, 0, "Now Playing" };
        else if (g_lzone == 0) h[n++] = (AsHint){ AS_LEFT, AS_RIGHT, "Sort" };
        else if (any) h[n++] = (AsHint){ AS_CONFIRM, 0, kind == LIST_SONGS ? "Play" : "Open" };
        if (any && g_lzone == 1) h[n++] = (AsHint){ AS_TRIANGLE, 0, "Options" };
        h[n++] = (AsHint){ AS_BACK, 0, "Back" };
        h[n++] = (AsHint){ AS_START, 0, "Settings" };
        as_hints(as_frame_hints(), h, n);
    }
    mixtape_menu_frame();
}

/* ------------------------------------------------------------------ album / playlist page */
static struct { AsList list; int zone, btn; } AL;

typedef struct {
    const int *tracks;
    int n;
    const char *title;
    char meta[320];
    AsArt art;
    bool playlist, artists;   /* artists: each row names its artist */
} Page;

static bool page_get(Page *pg) {
    memset(pg, 0, sizeof *pg);
    pg->playlist = top() == SCR_PLAYLIST;
    char lead[200];
    if (pg->playlist) {
        if (A.playlist < 0 || A.playlist >= g_lib->nplaylists) return false;
        const Playlist *p = &g_lib->playlists[A.playlist];
        pg->tracks = p->tracks; pg->n = p->ntracks; pg->title = p->name;
        pg->art = playlist_art(A.playlist, 'd');
        pg->artists = true;
        snprintf(lead, sizeof lead, "Playlist");
    } else {
        if (A.album < 0 || A.album >= g_lib->nalbums) return false;
        const Album *a = &g_lib->albums[A.album];
        pg->tracks = a->tracks; pg->n = a->ntracks; pg->title = a->title;
        pg->art = album_art(A.album, 'd');
        pg->artists = !strcmp(a->artist, "Various artists");
        if (a->year) snprintf(lead, sizeof lead, "%s  \xC2\xB7  %d", a->artist, a->year);
        else snprintf(lead, sizeof lead, "%s", a->artist);
    }
    int total = 0;
    bool all = true;
    for (int i = 0; i < pg->n; i++) { int d = g_lib->tracks[pg->tracks[i]].dur_ms; if (d > 0) total += d; else all = false; }
    char mins[24] = "";
    if (all && total > 0) snprintf(mins, sizeof mins, "  \xC2\xB7  %d min", (total / 1000 + 30) / 60);
    snprintf(pg->meta, sizeof pg->meta, "%s  \xC2\xB7  %s%s", lead, mixtape_count(pg->n, "song"), mins);
    return true;
}

static void page_play(const Page *pg, int start, bool shuffle) {
    if (pg->playlist) mixtape_play_playlist(A.playlist, start, shuffle);
    else mixtape_play_album(A.album, start, shuffle);
}

static void page_enter(void) {
    memset(&AL, 0, sizeof AL);
    Page pg;
    if (!page_get(&pg)) return;
    as_list_set(&AL.list, pg.n, 0);
    /* land on the playing track if this is what's playing */
    if (pl_active())
        for (int i = 0; i < pg.n; i++)
            if (!strcmp(g_lib->tracks[pg.tracks[i]].path, pl_now()->path)) { AL.list.index = i; AL.zone = 1; as_list_focus(&AL.list, i, 4); AL.list.scroll = AL.list.scroll_target; break; }
}
void scr_album_enter(void) { page_enter(); }

void scr_album(void) {
    Page pg;
    if (!page_get(&pg)) { pop(); return; }
    bool menu = mc_menu_active(&A.menu);
    bool mini = pl_active();
    AsRect body = as_frame_body();
    float bottom = mini ? AS_U(52) : as_bottom(body);
    const float rh = pg.artists ? AS_H_ROW_DETAIL : AS_H_ROW;
    AsRect list = as_rect(AS_U(37), AS_U(21), AS_SCREEN_W - AS_U(37) - AS_MARGIN, bottom - AS_U(21) - AS_U(1));
    float vis = list.h / rh;

    if (!menu) {
        if (as_pressed(AS_BACK)) { pop(); return; }
        if (AL.zone == 0) {
            if (as_nav(AS_LEFT) && AL.btn > 0) AL.btn--;
            else if (as_nav(AS_RIGHT)) { if (AL.btn < 1) AL.btn++; else AL.zone = 1; }
            if (as_nav(AS_DOWN) && mini) AL.zone = 2;
            if (as_pressed(AS_CONFIRM)) page_play(&pg, 0, AL.btn == 1);
        } else if (AL.zone == 1) {
            if (as_nav(AS_LEFT)) AL.zone = 0;
            else if (as_nav(AS_DOWN) && mini && AL.list.index == AL.list.count - 1) AL.zone = 2;
            else if (as_nav(AS_UP) || as_nav(AS_DOWN)) as_list_nav(&AL.list, false, vis);
            if (as_pressed(AS_CONFIRM)) page_play(&pg, AL.list.index, false);
            if (as_pressed(AS_TRIANGLE)) { g_menu_kind = MENU_TRACK; mixtape_track_menu(pg.tracks[AL.list.index], !pg.playlist); }
        } else {
            if (as_nav(AS_UP)) AL.zone = 1;
            if (as_pressed(AS_CONFIRM)) { push(SCR_NOW); return; }
        }
        if (as_pressed(AS_SQUARE)) page_play(&pg, 0, true);
    }
    as_ambient(as_art_color(&pg.art));
    as_backdrop();
    mc_back_bar(mixtape_back_label(), NULL);

    /* left column: art + actions */
    AsRect ar = as_rect(AS_MARGIN, body.y, AS_U(29), AS_U(29));
    as_elevation(ar, AS_R_LG, AS_ELEV_2);
    as_art(ar, AS_R_LG, &pg.art);
    AsButtonSpec play = { "Play", as_icon_play, 0, AS_BTN_PRIMARY, false, true };
    AsButtonSpec shuf = { "Shuffle", as_icon_shuffle, 0, AS_BTN_SECONDARY, false, true };
    float pw = as_button_w(&play), sw = as_button_w(&shuf);
    float by = as_bottom(ar) + AS_U(2);
    if (as_button(as_id("al.play"), as_rect(ar.x, by, pw, AS_H_BUTTON_SM), &play, !menu && AL.zone == 0 && AL.btn == 0) == AS_G_TAP) { AL.zone = 0; AL.btn = 0; page_play(&pg, 0, false); }
    if (as_button(as_id("al.shuf"), as_rect(ar.x + pw + AS_U(1), by, sw, AS_H_BUTTON_SM), &shuf, !menu && AL.zone == 0 && AL.btn == 1) == AS_G_TAP) { AL.zone = 0; AL.btn = 1; page_play(&pg, 0, true); }

    /* right column: title, meta, tracks */
    as_txt_fit(AS_T_TITLE, pg.title, list.x, body.y, list.w, TH->text, AS_AL_LEFT);
    as_txt_fit(AS_T_BODY, pg.meta, list.x, body.y + as_txt_h(AS_T_TITLE), list.w, TH->text2, AS_AL_LEFT);

    AsList *l = &AL.list;
    l->scroll = as_touch_scroll(as_id("al.list"), list, false, &l->scroll_target, rh, AS_MAX(0.f, l->count - vis));
    as_clip_push(as_rect(list.x - AS_U(3), list.y - AS_HALF, list.w + AS_U(6), list.h + AS_HALF));
    const char *now = pl_active() ? pl_now()->path : "";
    int act = -1, opts = -1;
    int i0 = AS_MAX(0, (int)floorf(l->scroll)), i1 = AS_MIN(l->count - 1, (int)ceilf(l->scroll + vis));
    for (int pass = 0; pass < 2; pass++)
        for (int i = i0; i <= i1; i++) {
            bool f = !menu && AL.zone == 1 && i == l->index;
            if ((pass == 1) != f) continue;
            const Track *t = &g_lib->tracks[pg.tracks[i]];
            char dur[16] = "";
            if (t->dur_ms > 0) as_format_time(dur, sizeof dur, t->dur_ms / 1000.f);
            AsRowSpec row = { mixtape_row_number_icon, t->title, pg.artists ? t->artist : NULL, dur[0] ? dur : NULL, dur[0] ? AS_ACC_VALUE : AS_ACC_NONE };
            row.selected = !strcmp(now, t->path);
            if (row.selected) row.icon = pl_playing() ? as_icon_volume : as_icon_pause;
            mixtape_row_number(pg.playlist ? i + 1 : t->track ? t->track : i + 1);
            AsGesture g = as_row(as_idx(as_id("al.row"), i), as_rect(list.x - AS_U(2), roundf(list.y + (i - l->scroll) * rh), list.w + AS_U(4), rh), &row, f);
            if (g == AS_G_TAP) { l->index = i; AL.zone = 1; act = i; }
            else if (g == AS_G_LONG_PRESS) { l->index = i; AL.zone = 1; opts = i; }
        }
    as_clip_pop();
    as_scrollbar(as_rect(list.x, list.y, list.w + AS_U(2), list.h), l->scroll, vis, (float)l->count);
    if (act >= 0) page_play(&pg, act, false);
    if (opts >= 0) { g_menu_kind = MENU_TRACK; mixtape_track_menu(pg.tracks[opts], !pg.playlist); }

    if (mini && mixtape_mini(as_rect(body.x, AS_U(52), body.w, AS_H_MINI), !menu && AL.zone == 2)) { push(SCR_NOW); return; }
    if (!menu) {
        AsHint h[4];
        int n = 0;
        h[n++] = (AsHint){ AS_CONFIRM, 0, AL.zone == 2 ? "Now Playing" : "Play" };
        if (AL.zone == 1) h[n++] = (AsHint){ AS_TRIANGLE, 0, "Options" };
        h[n++] = (AsHint){ AS_SQUARE, 0, "Shuffle" };
        h[n++] = (AsHint){ AS_BACK, 0, "Back" };
        as_hints(as_frame_hints(), h, n);
    }
    mixtape_menu_frame();
}

/* ------------------------------------------------------------------ artist page */
#define AR_FEW 5   /* songs shown before "Show all" */
enum { AZ_BUTTONS, AZ_SONGS, AZ_MINI, AZ_ALBUMS };
static struct {
    AsList shelf;
    int zone, btn, song;   /* song: focused row (the last one may be "Show all") */
    bool all;
    float scroll, target;
    int *tracks, ntracks;
} AR;

void scr_artist_enter(void) {
    free(AR.tracks);
    memset(&AR, 0, sizeof AR);
    AR.zone = AZ_SONGS;
    if (A.artist < 0 || A.artist >= g_lib->nartists) return;
    const Artist *ar = &g_lib->artists[A.artist];
    as_list_set(&AR.shelf, ar->nalbums, 0);
    AR.tracks = malloc(sizeof(int) * (size_t)(ar->ntracks ? ar->ntracks : 1));
    if (AR.tracks) AR.ntracks = mixtape_artist_tracks(A.artist, AR.tracks, ar->ntracks);
}

static AsGesture shelf_item(int i, AsRect r, bool focused, void *u) {
    (void)u;
    int al = g_lib->artists[A.artist].albums[i];
    AsArt a = album_art(al, 's');
    char yr[16];
    if (g_lib->albums[al].year) { snprintf(yr, sizeof yr, "%d", g_lib->albums[al].year); a.meta = yr; }
    else a.meta = mixtape_count(g_lib->albums[al].ntracks, "song");
    return as_cover(as_idx(as_id("ar.cover"), i), r, 1.f, &a, focused);
}

static void play_artist_from(int k) {
    const char **p = malloc(sizeof(char *) * (size_t)(AR.ntracks ? AR.ntracks : 1));
    if (!p) return;
    for (int i = 0; i < AR.ntracks; i++) p[i] = g_lib->tracks[AR.tracks[i]].path;
    pl_play(p, AR.ntracks, k, false);
    free(p);
    mixtape_history_add(HIST_ARTIST, A.artist);
    mixtape_open_player();
}

void scr_artist(void) {
    if (A.artist < 0 || A.artist >= g_lib->nartists || !AR.tracks) { pop(); return; }
    const Artist *ar = &g_lib->artists[A.artist];
    if (AR.ntracks != ar->ntracks) scr_artist_enter();   /* the library changed under us */
    bool menu = mc_menu_active(&A.menu);
    bool mini = pl_active();
    AsRect body = as_frame_body();
    float bottom = mini ? AS_U(52) : as_bottom(body);

    /* the scrolling part: Songs, then Albums */
    bool more = AR.ntracks > AR_FEW;
    int shown = AR.all || !more ? AR.ntracks : AR_FEW;
    int nrows = shown + (more && !AR.all ? 1 : 0);
    const float rh = AS_H_ROW, sec = AS_U(5), shelf_h = row_h() - AS_U(3);
    const float albums_y = sec + nrows * rh + AS_U(3);
    AsRect area = as_rect(0, AS_U(21), AS_SCREEN_W, bottom - AS_U(21));
    float content = albums_y + sec + shelf_h + AS_U(3);   /* the captions clear the mini player's fade */
    float max = AS_MAX(0.f, content - area.h);

    if (!menu) {
        if (as_pressed(AS_BACK)) { pop(); return; }
        if (AR.zone == AZ_BUTTONS) {
            if (as_nav(AS_LEFT) && AR.btn > 0) AR.btn--;
            if (as_nav(AS_RIGHT) && AR.btn < 1) AR.btn++;
            if (as_nav(AS_DOWN)) AR.zone = AZ_SONGS;
            if (as_pressed(AS_CONFIRM)) mixtape_play_artist(A.artist, AR.btn == 1);
        } else if (AR.zone == AZ_SONGS) {
            if (as_nav(AS_UP)) { if (AR.song > 0) AR.song--; else AR.zone = AZ_BUTTONS; }
            else if (as_nav(AS_DOWN)) { if (AR.song < nrows - 1) AR.song++; else AR.zone = AZ_ALBUMS; }
            if (as_pressed(AS_CONFIRM)) {
                if (AR.song >= shown) AR.all = true;
                else play_artist_from(AR.song);
            }
            if (as_pressed(AS_TRIANGLE) && AR.song < shown) { g_menu_kind = MENU_TRACK; mixtape_track_menu(AR.tracks[AR.song], false); }
        } else if (AR.zone == AZ_ALBUMS) {
            if (as_nav(AS_LEFT) || as_nav(AS_RIGHT)) as_list_nav(&AR.shelf, true, 5.6f);
            if (as_nav(AS_UP)) { AR.zone = AZ_SONGS; AR.song = nrows - 1; }
            if (as_nav(AS_DOWN) && mini) AR.zone = AZ_MINI;
            if (as_pressed(AS_CONFIRM)) { A.album = ar->albums[AR.shelf.index]; push(SCR_ALBUM); return; }
            if (as_pressed(AS_TRIANGLE)) mixtape_album_menu(ar->albums[AR.shelf.index]);
        } else {
            if (as_nav(AS_UP)) AR.zone = AZ_ALBUMS;
            if (as_pressed(AS_CONFIRM)) { push(SCR_NOW); return; }
        }
        if (as_pressed(AS_SQUARE)) mixtape_play_artist(A.artist, true);
    }
    AR.song = AS_CLAMP(AR.song, 0, AS_MAX(0, nrows - 1));
    /* keep the focus on screen, when the D-pad moved it: every frame it pulled a touch scroll back */
    if (!menu && (as_nav(AS_UP) || as_nav(AS_DOWN) || as_nav(AS_LEFT) || as_nav(AS_RIGHT))) {
        if (AR.zone == AZ_BUTTONS) AR.target = 0;
        else if (AR.zone == AZ_SONGS) {
            float ry = sec + AR.song * rh;
            if (ry - AR.target < sec) AR.target = AR.song ? ry - rh : 0;
            if (ry + rh - AR.target > area.h) AR.target = ry + rh - area.h;
        } else AR.target = max;
        AR.target = AS_CLAMP(AR.target, 0, max);
    }
    AR.scroll = as_touch_scroll(as_id("ar.scroll"), area, false, &AR.target, 1.f, max);

    AsArt focus_art = album_art(ar->albums[AS_MIN(AR.shelf.index, ar->nalbums - 1)], 's');
    as_ambient(as_art_color(&focus_art));
    as_backdrop();
    mc_back_bar(mixtape_back_label(), NULL);

    AsButtonSpec play = { "Play all", as_icon_play, 0, AS_BTN_PRIMARY, false, true };
    AsButtonSpec shuf = { "Shuffle", as_icon_shuffle, 0, AS_BTN_SECONDARY, false, true };
    float pw = as_button_w(&play), sw = as_button_w(&shuf);
    float bx = as_right(body) - sw - AS_U(1) - pw, by = body.y + AS_U(1);
    as_txt_fit(AS_T_TITLE, ar->name, body.x, body.y, bx - body.x - AS_U(3), TH->text, AS_AL_LEFT);
    char meta[96];
    snprintf(meta, sizeof meta, "%s  \xC2\xB7  %s", mixtape_count(ar->nalbums, "album"), mixtape_count(ar->ntracks, "song"));
    as_txt(AS_T_BODY, meta, body.x, body.y + as_txt_h(AS_T_TITLE), TH->text2, AS_AL_LEFT);
    if (as_button(as_id("ar.play"), as_rect(bx, by, pw, AS_H_BUTTON_SM), &play, !menu && AR.zone == AZ_BUTTONS && AR.btn == 0) == AS_G_TAP) mixtape_play_artist(A.artist, false);
    if (as_button(as_id("ar.shuf"), as_rect(bx + pw + AS_U(1), by, sw, AS_H_BUTTON_SM), &shuf, !menu && AR.zone == AZ_BUTTONS && AR.btn == 1) == AS_G_TAP) mixtape_play_artist(A.artist, true);

    as_clip_push(as_rect(0, area.y - AS_HALF, AS_SCREEN_W, area.h + AS_HALF));
    float y = area.y - roundf(AR.scroll);
    as_section(as_rect(body.x, y, body.w, AS_U(4)), "Songs", NULL);
    const char *now = pl_active() ? pl_now()->path : "";
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < nrows; i++) {
            bool f = !menu && AR.zone == AZ_SONGS && i == AR.song;
            if ((pass == 1) != f) continue;
            AsRect rr = as_rect(body.x - AS_U(2), y + sec + i * rh, body.w + AS_U(4), rh);
            if (as_bottom(rr) < area.y || rr.y > as_bottom(area)) continue;
            AsGesture g;
            if (i >= shown) {
                char lbl[48];
                snprintf(lbl, sizeof lbl, "Show all %d songs", AR.ntracks);
                AsRowSpec row = { as_icon_list, lbl, NULL, NULL, AS_ACC_CHEVRON };
                g = as_row(as_id("ar.all"), rr, &row, f);
                if (g == AS_G_TAP) { AR.zone = AZ_SONGS; AR.song = i; AR.all = true; }
                continue;
            }
            const Track *t = &g_lib->tracks[AR.tracks[i]];
            char dur[16] = "";
            if (t->dur_ms > 0) as_format_time(dur, sizeof dur, t->dur_ms / 1000.f);
            AsRowSpec row = { as_icon_music, t->title, NULL, dur[0] ? dur : NULL, dur[0] ? AS_ACC_VALUE : AS_ACC_NONE };
            row.selected = !strcmp(now, t->path);
            if (row.selected) row.icon = pl_playing() ? as_icon_volume : as_icon_pause;
            g = as_row(as_idx(as_id("ar.song"), i), rr, &row, f);
            if (g == AS_G_TAP) { AR.zone = AZ_SONGS; AR.song = i; play_artist_from(i); }
            else if (g == AS_G_LONG_PRESS) { AR.zone = AZ_SONGS; AR.song = i; g_menu_kind = MENU_TRACK; mixtape_track_menu(AR.tracks[i], false); }
        }
    as_section(as_rect(body.x, y + albums_y, body.w, AS_U(4)), "Albums", NULL);
    AsHit hit = as_shelf(as_id("ar.shelf"), as_rect(body.x, y + albums_y + sec, body.w, shelf_h), &AR.shelf, CW, GAP,
                         !menu && AR.zone == AZ_ALBUMS, shelf_item, NULL);
    as_clip_pop();
    as_scrollbar(as_rect(0, area.y, AS_SCREEN_W - AS_U(2), area.h), AR.scroll / rh, area.h / rh, content / rh);
    if (hit.gesture == AS_G_TAP) { AR.zone = AZ_ALBUMS; A.album = ar->albums[hit.index]; push(SCR_ALBUM); return; }
    if (hit.gesture == AS_G_LONG_PRESS) { AR.zone = AZ_ALBUMS; AR.shelf.index = hit.index; mixtape_album_menu(ar->albums[hit.index]); }

    if (mini && mixtape_mini(as_rect(body.x, AS_U(52), body.w, AS_H_MINI), !menu && AR.zone == AZ_MINI)) { push(SCR_NOW); return; }
    if (!menu) {
        const char *ok = AR.zone == AZ_ALBUMS ? "Open" : AR.zone == AZ_MINI ? "Now Playing" : AR.zone == AZ_SONGS && AR.song >= shown ? "Show all" : "Play";
        AsHint h[] = { { AS_CONFIRM, 0, ok }, { AS_TRIANGLE, 0, "Options" }, { AS_SQUARE, 0, "Shuffle" }, { AS_BACK, 0, "Back" } };
        as_hints(as_frame_hints(), h, 4);
    }
    mixtape_menu_frame();
}
