/* Pieces several screens share: the mini player, numbered rows, playing an album / artist, and
 * the options menu for a track. */
#include "mixtape.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ mini player */
float mixtape_mini_top(void) { return pl_active() ? AS_U(52) - AS_U(2) : as_frame_body().y + as_frame_body().h; }

bool g_mini_fade = true;

bool mixtape_mini(AsRect r, bool focused) {
    if (!pl_active()) return false;
    const NowInfo *n = pl_now();
    if (g_mini_fade) mc_floor_fade(r.y - AS_U(1));
    g_mini_fade = true;
    AsArt a = { art_get('m', n->art_key), n->title, n->artist, as_hexa(0, 0), as_icon_music };
    float len = (float)pl_len();
    float prog = len > 0 ? (float)(pl_pos() / len) : 0;
#ifdef AS_PSP_SCALE
    /* no touchscreen: L + R together opens Now Playing from anywhere (main.c), and the strip says so */
    AsGesture g = as_mini_player_glyph(as_id("mixtape.mini"), r, &a, pl_playing(), prog, focused, AS_L, AS_R);
#else
    AsGesture g = as_mini_player(as_id("mixtape.mini"), r, &a, pl_playing(), prog, focused);
#endif
    /* the play / pause end of the strip toggles; the rest opens Now Playing */
    if (g == AS_G_TAP) {
        float px = as_in()->front.x;
        if (px > as_right(r) - r.h - AS_U(1)) { pl_toggle(); return false; }
        return true;
    }
    return false;
}

/* ------------------------------------------------------------------ numbered rows */
static int g_num;
void mixtape_row_number(int n) { g_num = n; }
void mixtape_row_number_icon(float cx, float cy, float s, AsColor c) {
    (void)s;
    char b[8];
    if (g_num <= 0) snprintf(b, sizeof b, "\xE2\x80\x93");   /* en dash for unnumbered */
    else snprintf(b, sizeof b, "%d", g_num);
    as_txt_mid(AS_T_META, b, as_rect(cx - AS_U(2), cy - AS_U(2), AS_U(4), AS_U(4)), c, AS_AL_CENTER);
}

/* ------------------------------------------------------------------ playing collections */
/* Starting something new opens the full player; the mini player is for browsing. */
void mixtape_open_player(void) { if (top() != SCR_NOW && pl_active()) push(SCR_NOW); }

void mixtape_play_album(int album, int start, bool shuffle) {
    if (album < 0 || album >= g_lib->nalbums) return;
    const Album *a = &g_lib->albums[album];
    const char **p = malloc(sizeof(char *) * (size_t)a->ntracks);
    if (!p) return;
    for (int i = 0; i < a->ntracks; i++) p[i] = g_lib->tracks[a->tracks[i]].path;
    pl_play(p, a->ntracks, shuffle ? -1 : start, shuffle);
    free(p);
    mixtape_history_add(HIST_ALBUM, album);
    mixtape_open_player();
}

void mixtape_play_playlist(int playlist, int start, bool shuffle) {
    if (playlist < 0 || playlist >= g_lib->nplaylists) return;
    const Playlist *pl = &g_lib->playlists[playlist];
    const char **p = malloc(sizeof(char *) * (size_t)pl->ntracks);
    if (!p) return;
    for (int i = 0; i < pl->ntracks; i++) p[i] = g_lib->tracks[pl->tracks[i]].path;
    pl_play(p, pl->ntracks, shuffle ? -1 : start, shuffle);
    free(p);
    mixtape_history_add(HIST_PLAYLIST, playlist);
    mixtape_open_player();
}

int mixtape_artist_tracks(int artist, int *out, int cap) {
    if (artist < 0 || artist >= g_lib->nartists) return 0;
    const Artist *ar = &g_lib->artists[artist];
    int n = 0;
    for (int i = 0; i < ar->nalbums; i++) {
        const Album *a = &g_lib->albums[ar->albums[i]];
        for (int k = 0; k < a->ntracks && n < cap; k++) out[n++] = a->tracks[k];
    }
    return n;
}

void mixtape_play_artist(int artist, bool shuffle) {
    if (artist < 0 || artist >= g_lib->nartists) return;
    const Artist *ar = &g_lib->artists[artist];
    int cap = ar->ntracks ? ar->ntracks : 1;
    int *t = malloc(sizeof(int) * (size_t)cap);
    const char **p = malloc(sizeof(char *) * (size_t)cap);
    if (!p || !t) { free(p); free(t); return; }
    int n = mixtape_artist_tracks(artist, t, cap);
    for (int i = 0; i < n; i++) p[i] = g_lib->tracks[t[i]].path;
    pl_play(p, n, shuffle ? -1 : 0, shuffle);
    free(p);
    free(t);
    mixtape_history_add(HIST_ARTIST, artist);
    mixtape_open_player();
}

/* ------------------------------------------------------------------ track options */
static int g_menu_track = -1;
enum { M_PLAY_NEXT, M_ADD, M_ARTIST, M_ALBUM };
static int g_menu_map[4];

void mixtape_track_menu(int track, bool from_album) {
    if (track < 0 || track >= g_lib->ntracks) return;
    g_menu_track = track;
    McMenuItem it[4];
    int n = 0;
    it[n] = (McMenuItem){ as_icon_queue, "Play next", NULL, false }; g_menu_map[n++] = M_PLAY_NEXT;
    it[n] = (McMenuItem){ as_icon_plus, "Add to queue", NULL, false }; g_menu_map[n++] = M_ADD;
    if (!from_album) { it[n] = (McMenuItem){ as_icon_music, "Go to album", g_lib->tracks[track].album, false }; g_menu_map[n++] = M_ALBUM; }
    if (g_lib->albums[g_lib->tracks[track].alb].artist_idx >= 0) { it[n] = (McMenuItem){ as_icon_user, "Go to artist", g_lib->albums[g_lib->tracks[track].alb].artist, false }; g_menu_map[n++] = M_ARTIST; }
    mc_menu_open(&A.menu, g_lib->tracks[track].title, it, n);
}

int mixtape_track_menu_result(int choice) {
    if (choice < 0 || g_menu_track < 0 || g_menu_track >= g_lib->ntracks) return 0;
    const Track *t = &g_lib->tracks[g_menu_track];
    switch (g_menu_map[choice]) {
    case M_PLAY_NEXT: pl_play_next(t->path); as_toast_show(AS_TOAST_SUCCESS, "Playing next"); break;
    case M_ADD: pl_add(t->path); as_toast_show(AS_TOAST_SUCCESS, "Added to the queue"); break;
    case M_ALBUM: A.album = t->alb; push(SCR_ALBUM); break;
    case M_ARTIST: A.artist = g_lib->albums[t->alb].artist_idx; push(SCR_ARTIST); break;
    }
    g_menu_track = -1;
    return 1;
}

/* ------------------------------------------------------------------ labels */
const char *const LIST_NAMES[LIST_COUNT] = { "Playlists", "Artists", "Albums", "Songs", "Folders" };

const char *mixtape_back_label(void) {
    if (A.depth <= 0) return NULL;
    switch (A.stack[A.depth - 1]) {
    case SCR_BROWSE: return A.tab == TAB_HOME ? "Home" : "Library";
    case SCR_LIST: return LIST_NAMES[AS_CLAMP(A.list, 0, LIST_COUNT - 1)];
    case SCR_ALBUM: return "Album";
    case SCR_PLAYLIST: return "Playlist";
    case SCR_ARTIST: return A.artist >= 0 && A.artist < g_lib->nartists ? g_lib->artists[A.artist].name : "Artist";
    case SCR_FOLDERS: return "Folders";
    case SCR_NOW: return "Now Playing";
    case SCR_SETTINGS: return "Settings";
    default: return NULL;
    }
}

const char *mixtape_count(int n, const char *one) {
    static char b[4][48];
    static int k;
    char *o = b[k++ & 3];
    snprintf(o, sizeof b[0], "%d %s%s", n, one, n == 1 ? "" : "s");
    return o;
}

/* ------------------------------------------------------------------ play history
 * history.txt: one line per thing you started, newest first: "a<TAB>path of the album's first
 * track", "p<TAB>playlist path" or "r<TAB>artist name". Indices change with every scan, these
 * don't. */
#define HIST_MAX 16
static char g_hist[HIST_MAX][MC_PATH + 4];
static int g_nhist = -1;

static void hist_load(void) {
    if (g_nhist >= 0) return;
    g_nhist = 0;
    char p[MC_PATH];
    mc_data_path(p, sizeof p, "history.txt");
    char *txt = mc_read_file(p, NULL, 64 * 1024);
    if (!txt) return;
    for (char *s = txt, *nl; s && *s && g_nhist < HIST_MAX; s = nl) {
        nl = strchr(s, '\n');
        if (nl) *nl++ = 0;
        if ((s[0] == 'a' || s[0] == 'p' || s[0] == 'r') && s[1] == '\t' && s[2]) snprintf(g_hist[g_nhist++], sizeof g_hist[0], "%s", s);
    }
    free(txt);
}

void mixtape_history_add(int kind, int index) {
    char line[MC_PATH + 4];
    if (kind == HIST_ALBUM && index >= 0 && index < g_lib->nalbums) snprintf(line, sizeof line, "a\t%s", g_lib->tracks[g_lib->albums[index].tracks[0]].path);
    else if (kind == HIST_PLAYLIST && index >= 0 && index < g_lib->nplaylists) snprintf(line, sizeof line, "p\t%s", g_lib->playlists[index].path);
    else if (kind == HIST_ARTIST && index >= 0 && index < g_lib->nartists) snprintf(line, sizeof line, "r\t%s", g_lib->artists[index].name);
    else return;
    hist_load();
    int at = g_nhist < HIST_MAX ? g_nhist : HIST_MAX - 1;   /* drops the oldest when full */
    for (int i = 0; i < g_nhist; i++) if (!strcmp(g_hist[i], line)) { at = i; break; }
    if (at == 0 && g_nhist && !strcmp(g_hist[0], line)) return;   /* already first */
    memmove(g_hist[1], g_hist[0], sizeof g_hist[0] * (size_t)at);
    snprintf(g_hist[0], sizeof g_hist[0], "%s", line);
    if (at == g_nhist) g_nhist++;
    char buf[HIST_MAX * (MC_PATH + 5)];
    size_t n = 0;
    for (int i = 0; i < g_nhist; i++) n += (size_t)snprintf(buf + n, sizeof buf - n, "%s\n", g_hist[i]);
    char p[MC_PATH];
    mc_data_path(p, sizeof p, "history.txt");
    mc_write_file(p, buf, n);
}

int mixtape_history(HistItem *out, int cap) {
    hist_load();
    int n = 0;
    for (int i = 0; i < g_nhist && n < cap; i++) {
        const char *key = g_hist[i] + 2;
        int idx = -1, kind = HIST_ALBUM;
        if (g_hist[i][0] == 'a') { int t = lib_find(key); if (t >= 0) idx = g_lib->tracks[t].alb; }
        else if (g_hist[i][0] == 'p') { kind = HIST_PLAYLIST; for (int k = 0; k < g_lib->nplaylists; k++) if (!strcmp(g_lib->playlists[k].path, key)) { idx = k; break; } }
        else { kind = HIST_ARTIST; for (int k = 0; k < g_lib->nartists; k++) if (!strcmp(g_lib->artists[k].name, key)) { idx = k; break; } }
        if (idx >= 0) out[n++] = (HistItem){ kind, idx };
    }
    return n;
}
