/* Home tab: shelves of covers, scrolling down the page.
 *
 *   Jump back in     what you started lately (albums, playlists, artists), newest first
 *   Your playlists   mixed folders and .m3u files
 *   Recently added   albums, newest first
 *
 * Each shelf: section title (32) then 136 covers with captions; shelves are a block apart and the
 * page scrolls so the focused shelf sits at the top. A shelf with nothing in it is left out. */
#include "mixtape.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define CW AS_U(17)
#define GAP AS_U(2)
#define RECENT_MAX 24
#define HIST_N 12

enum { SH_JUMP, SH_PLAYLISTS, SH_RECENT, SH_COUNT };
static const char *const SH_TITLES[SH_COUNT] = { "Jump back in", "Your playlists", "Recently added" };

static struct {
    AsList shelf[SH_COUNT];
    int row;                  /* index into the shown shelves */
    float scroll, target;
} H;

static HistItem g_hist[HIST_N];
static int g_nhist;

static int shelf_count(int sh) {
    switch (sh) {
    case SH_JUMP: return g_nhist;
    case SH_PLAYLISTS: return g_lib->nplaylists;
    default: return AS_MIN(g_lib->nshown, RECENT_MAX);
    }
}

/* What item i of a shelf is: its art, and what opening / playing it does */
static AsArt item_art(int sh, int i, char *meta, size_t mn) {
    AsArt a = { 0 };
    a.mark = as_icon_music;
    int kind = sh == SH_PLAYLISTS ? HIST_PLAYLIST : HIST_ALBUM, idx = i;
    if (sh == SH_JUMP) { kind = g_hist[i].kind; idx = g_hist[i].index; }
    else if (sh == SH_RECENT) idx = g_lib->recent[i];
    if (kind == HIST_ALBUM) {
        const Album *al = &g_lib->albums[idx];
        a.image = art_get('s', album_art_path(idx));
        a.title = al->title;
        snprintf(meta, mn, "%s", al->artist);
    } else if (kind == HIST_PLAYLIST) {
        const Playlist *pl = &g_lib->playlists[idx];
        a.image = art_playlist('s', idx);
        a.title = pl->name;
        a.mark = as_icon_list;
        snprintf(meta, mn, "Playlist  \xC2\xB7  %s", mixtape_count(pl->ntracks, "song"));
    } else {
        const Artist *ar = &g_lib->artists[idx];
        a.image = art_get('s', album_art_path(ar->albums[0]));
        a.title = ar->name;
        a.mark = as_icon_user;
        snprintf(meta, mn, "Artist");
    }
    a.meta = meta;
    return a;
}

static void open_item(int sh, int i) {
    int kind = sh == SH_PLAYLISTS ? HIST_PLAYLIST : HIST_ALBUM, idx = i;
    if (sh == SH_JUMP) { kind = g_hist[i].kind; idx = g_hist[i].index; }
    else if (sh == SH_RECENT) idx = g_lib->recent[i];
    if (kind == HIST_ALBUM) { A.album = idx; push(SCR_ALBUM); }
    else if (kind == HIST_PLAYLIST) { A.playlist = idx; push(SCR_PLAYLIST); }
    else { A.artist = idx; push(SCR_ARTIST); }
}

static void item_options(int sh, int i) {
    int kind = sh == SH_PLAYLISTS ? HIST_PLAYLIST : HIST_ALBUM, idx = i;
    if (sh == SH_JUMP) { kind = g_hist[i].kind; idx = g_hist[i].index; }
    else if (sh == SH_RECENT) idx = g_lib->recent[i];
    if (kind == HIST_ALBUM) mixtape_album_menu(idx);
    else if (kind == HIST_PLAYLIST) mixtape_play_playlist(idx, 0, true);
    else mixtape_play_artist(idx, true);
}

static int g_draw_shelf;
static AsGesture shelf_item(int i, AsRect r, bool focused, void *u) {
    (void)u;
    char meta[200];
    AsArt a = item_art(g_draw_shelf, i, meta, sizeof meta);
    return as_cover(as_idx(as_idx(as_id("home.cover"), g_draw_shelf), i), r, 1.f, &a, focused);
}

void scr_home(AsRect body, float bottom, bool menu) {
    g_nhist = mixtape_history(g_hist, HIST_N);
    int shown[SH_COUNT], ns = 0;
    for (int sh = 0; sh < SH_COUNT; sh++) {
        int n = shelf_count(sh);
        if (H.shelf[sh].count != n) as_list_set(&H.shelf[sh], n, AS_MIN(H.shelf[sh].index, AS_MAX(0, n - 1)));
        if (n > 0) shown[ns++] = sh;
    }
    if (!ns) { mixtape_empty_or_scanning(as_rect(body.x, body.y, body.w, bottom - body.y)); return; }
    H.row = AS_CLAMP(H.row, 0, ns - 1);

    const float sec_h = AS_U(5), shelf_h = mixtape_cover_h() - AS_U(3), block = sec_h + shelf_h + AS_U(2);
    AsRect area = as_rect(0, body.y, AS_SCREEN_W, bottom - body.y);
    float max = AS_MAX(0.f, ns * block + AS_U(3) - area.h);   /* the last captions clear the mini player's fade */

    bool mini = pl_active();
    if (!menu && A.zone == 1) {
        AsList *l = &H.shelf[shown[H.row]];
        if (as_nav(AS_LEFT) || as_nav(AS_RIGHT)) as_list_nav(l, true, 5.6f);
        if (as_nav(AS_UP) && H.row > 0) H.row--;
        else if (as_nav(AS_DOWN)) {
            if (H.row < ns - 1) H.row++;
            else if (mini) { A.zone = 2; as_input_consume(); }
        }
        if (as_pressed(AS_CONFIRM)) { open_item(shown[H.row], l->index); return; }
        if (as_pressed(AS_TRIANGLE)) item_options(shown[H.row], l->index);
    }
    /* the focused shelf at the top, but only when the D-pad moved it (or focus came back from the
     * tabs or mini player): set every frame it pulled a touch scroll straight back */
    static int seen_row = -1; static bool seen_zone;
    bool here = !menu && A.zone == 1;
    if (here && (H.row != seen_row || !seen_zone)) H.target = AS_MIN(max, H.row * block);
    seen_row = H.row; seen_zone = here;
    H.scroll = as_touch_scroll(as_id("home.scroll"), area, false, &H.target, 1.f, max);

    as_clip_push(area);   /* each block starts with its title, so nothing lifts past the top */
    for (int r = 0; r < ns; r++) {
        int sh = shown[r];
        float y = roundf(area.y + r * block - H.scroll);
        if (y > as_bottom(area) || y + block < area.y - AS_U(3)) continue;
        as_section(as_rect(body.x, y, body.w, AS_U(4)), SH_TITLES[sh], NULL);
        g_draw_shelf = sh;
        AsHit hit = as_shelf(as_idx(as_id("home.shelf"), sh), as_rect(body.x, y + sec_h, body.w, shelf_h), &H.shelf[sh], CW, GAP,
                             !menu && A.zone == 1 && r == H.row, shelf_item, NULL);
        if (hit.gesture == AS_G_TAP) { A.zone = 1; H.row = r; H.shelf[sh].index = hit.index; as_clip_pop(); open_item(sh, hit.index); return; }
        if (hit.gesture == AS_G_LONG_PRESS) { A.zone = 1; H.row = seen_row = r; seen_zone = true; H.shelf[sh].index = hit.index; item_options(sh, hit.index); }
    }
    as_clip_pop();
    as_scrollbar(as_rect(0, area.y, AS_SCREEN_W - AS_U(2), area.h), H.scroll / block, area.h / block, (ns * block - AS_U(2)) / block);
}

/* The colour of what's focused, for the ambient glow */
AsColor mixtape_home_ambient(void) {
    for (int r = 0, k = 0; r < SH_COUNT; r++) {
        if (shelf_count(r) <= 0) continue;
        if (k++ == H.row) { char m[8]; AsArt a = item_art(r, AS_MIN(H.shelf[r].index, shelf_count(r) - 1), m, sizeof m); return as_art_color(&a); }
    }
    return as_hexa(0, 0);
}
