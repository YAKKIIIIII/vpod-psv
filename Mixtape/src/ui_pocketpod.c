/* PocketPod theme for the Mixtape player.
 *
 * This file only adds UI.  Library scanning, metadata, cover decoding, audio
 * output, background play, seek and volume all stay in Mixtape's tested code.
 * Drawing uses Astro (SDL2/GXM) rather than direct libvita2d calls, so the
 * earlier raw-vertex / missing-glyph failure paths are not used here.
 */
#include "mixtape.h"
#include "audio.h"
#include "netease.h"
#include "known_lyrics.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL.h>

#define PP_VIEW_MAX 2048
#define PP_INK      as_hex(0x202632)
#define PP_INK2     as_hex(0x394656)
#define PP_MUTED    as_hex(0x6F7B8B)
#define PP_BLUE     as_hex(0x268CE4)
#define PP_BLUE_D   as_hex(0x1D75C8)
#define PP_LIGHT    as_hex(0xE8F2FC)
#define PP_WHITE    as_hex(0xFFFFFF)

enum { PP_HOME, PP_NETEASE, PP_LOCAL, PP_ARTISTS, PP_FOLDERS, PP_FLOW, PP_CLOUD, PP_COOKIE_HELP };
static int pp_mode = PP_HOME, pp_back_mode = PP_HOME;
static int pp_home_sel, pp_local_sel, pp_sel, pp_scroll, pp_flow_sel;
static int pp_tracks[PP_VIEW_MAX], pp_ntracks;
static char pp_view_title[192];
static int pp_idle;
static float pp_next_change;
/* RG34XX-style online root: 0 created, 1 subscribed, 2 recent; cat -1 closed. */
static int pp_cloud_root, pp_cloud_cat = -1, pp_child_sel, pp_child_scroll, pp_cloud_saved_child;
static bool pp_flow_online, pp_cloud_pending_flow;
static float pp_flow_pos_seen = -1.f;
static AsImage *pp_wallpaper;
static bool pp_wallpaper_tried;

typedef struct { char dir[MC_PATH], name[160]; int count; } PPDir;
static PPDir pp_dirs[256];
static int pp_ndirs;

static int pp_dir_cmp(const void *a, const void *b)
{
    return strcmp(((const PPDir *)a)->name, ((const PPDir *)b)->name);
}

static int pp_flow_count(void) { return pp_flow_online ? ns_view_count() : pp_ntracks; }
static const char *pp_flow_title_at(int i)
{
    if (!pp_flow_online) return (i >= 0 && i < pp_ntracks) ? g_lib->tracks[pp_tracks[i]].title : "";
    const NsTrack *t = ns_view_at(i); return t ? t->name : "";
}
static const char *pp_flow_artist_at(int i)
{
    if (!pp_flow_online) return (i >= 0 && i < pp_ntracks) ? g_lib->tracks[pp_tracks[i]].artist : "";
    const NsTrack *t = ns_view_at(i); return t ? t->artist : "";
}
static const char *pp_flow_album_at(int i)
{
    if (!pp_flow_online) return (i >= 0 && i < pp_ntracks) ? g_lib->tracks[pp_tracks[i]].album : "";
    const NsTrack *t = ns_view_at(i); return t ? t->album : "";
}
static const char *pp_flow_cover_path(int i)
{
    if (!pp_flow_online) return (i >= 0 && i < pp_ntracks) ? g_lib->tracks[pp_tracks[i]].path : "";
    static char bufs[4][512]; static int turn;
    char *b = bufs[turn++ & 3]; const NsTrack *t = ns_view_at(i);
    if (!t) return "";
    snprintf(b, 512, "ux0:/data/Vpod/cache/%lld_s.jpg", t->id);
    return b;
}
static int pp_flow_cover_ready(int i)
{
    if (!pp_flow_online) return 1;
    FILE *f = fopen(pp_flow_cover_path(i), "rb"); if (!f) return 0;
    fclose(f); return 1;
}
static int pp_flow_art_get(int i)
{
    if (!pp_flow_cover_ready(i)) return 0;
    (void)art_get('l', pp_flow_cover_path(i)); return 1;
}
static const AsImage *pp_now_art(const NowInfo *n)
{
    if (!n) return NULL;
    if (!strncmp(n->path, "ux0:/data/Vpod/cache/", 21)) {
        /* Never ask the disk art cache about the MP3 before its JPEG arrives:
         * that would persist a "no art" marker.  Wait for the downloaded
         * cover itself, then load it by its own stable key. */
        char cp[512]; snprintf(cp, sizeof cp, "%s", n->art_key);
        char *dot = strrchr(cp, '.'), *slash = strrchr(cp, '/');
        if (!dot || (slash && dot < slash)) return NULL;
        snprintf(dot, (size_t)(cp + sizeof cp - dot), "_s.jpg");
        FILE *f = fopen(cp, "rb"); if (!f) return NULL; fclose(f);
        return art_get('l', cp);
    }
    return art_get('l', n->art_key);
}
/* The queue can be restored at launch before any online view is opened.  If
 * metadata arrives later (disk sidecar or recent-played registration), refresh
 * Mixtape's NowInfo in the main thread so home's cover pane and Now Playing
 * stop showing the numeric cache filename. */
static void pp_refresh_online_nowinfo(const NowInfo *n)
{
    if (!n) return;
    char t[192], a[192], al[128];
    if (ns_online_metadata(n->path, t, sizeof t, a, sizeof a, al, sizeof al)) {
        if (strcmp(t, n->title) || strcmp(a, n->artist) || strcmp(al, n->album)) pl_refresh_info();
    } else {
        /* Restored queue entries whose metadata was not in recent history or
         * a .meta sidecar: fetch song detail in the background once. */
        ns_online_metadata_warm(n->path);
    }
}
static void pp_enter_online_flow(int start)
{
    pp_flow_online = true; pp_flow_sel = start; pp_back_mode = PP_NETEASE;
    as_spring_set(as_id("pp.flow"), (float)start);
    pp_flow_pos_seen = (float)start;
    pp_mode = PP_FLOW;
}
static bool pp_poll_online_queue(void)
{
    char path[512]; bool first = false, started = false; int idx = 0; int loops = 0;
    while (loops++ < 8 && ns_queue_take_path(path, sizeof path, &first, &idx)) {
        if (first) {
            const char *one[1] = { path };
            pl_play(one, 1, 0, false);
            mixtape_open_player();
            started = true;
        } else {
            /* pl_play_next inserts at g_pos+1 every time (which would
             * reverse repeated arrivals); pl_add appends to the queue end
             * in the sequential download order we consumed. */
            pl_add(path);
        }
    }
    return started;
}

static void pp_build_dirs(void)
{
    pp_ndirs = 0;
    if (!g_lib) return;
    for (int i = 0; i < g_lib->ntracks; i++) {
        const char *path = g_lib->tracks[i].path;
        const char *slash = strrchr(path, '/');
        int dlen = slash ? (int)(slash - path) : 0, k;
        if (dlen <= 0 || dlen >= MC_PATH) continue;
        for (k = 0; k < pp_ndirs; k++)
            if (!strncmp(pp_dirs[k].dir, path, (size_t)dlen) && pp_dirs[k].dir[dlen] == 0) break;
        if (k == pp_ndirs) {
            if (pp_ndirs >= (int)AS_LEN(pp_dirs)) continue;
            memcpy(pp_dirs[k].dir, path, (size_t)dlen); pp_dirs[k].dir[dlen] = 0;
            snprintf(pp_dirs[k].name, sizeof pp_dirs[k].name, "%s", slash + 1);
            if (!pp_dirs[k].name[0]) snprintf(pp_dirs[k].name, sizeof pp_dirs[k].name, "Music");
            pp_dirs[k].count = 0; pp_ndirs++;
        }
        pp_dirs[k].count++;
    }
    qsort(pp_dirs, (size_t)pp_ndirs, sizeof pp_dirs[0], pp_dir_cmp);
}

static void pp_enter_flow(int back)
{
    if (pp_ntracks <= 0) { as_toast_show(AS_TOAST_INFO, "没有可播放的歌曲"); return; }
    pp_flow_online = false;
    pp_flow_sel = 0; pp_back_mode = back; pp_mode = PP_FLOW;
    as_spring_set(as_id("pp.flow"), 0.f);
    pp_flow_pos_seen = 0.f;
}

static void pp_view_all(void)
{
    pp_ntracks = 0;
    for (int i = 0; i < g_lib->ntracks && pp_ntracks < PP_VIEW_MAX; i++) pp_tracks[pp_ntracks++] = g_lib->songs[i];
    snprintf(pp_view_title, sizeof pp_view_title, "全部歌曲"); pp_enter_flow(PP_LOCAL);
}

static void pp_view_recent(void)
{
    pp_ntracks = 0;
    for (int a = 0; a < g_lib->nshown && pp_ntracks < PP_VIEW_MAX; a++) {
        const Album *al = &g_lib->albums[g_lib->recent[a]];
        for (int k = 0; k < al->ntracks && pp_ntracks < PP_VIEW_MAX; k++) pp_tracks[pp_ntracks++] = al->tracks[k];
    }
    snprintf(pp_view_title, sizeof pp_view_title, "最近添加"); pp_enter_flow(PP_LOCAL);
}

static void pp_view_artist(int idx)
{
    if (idx < 0 || idx >= g_lib->nartists) return;
    pp_ntracks = mixtape_artist_tracks(idx, pp_tracks, PP_VIEW_MAX);
    snprintf(pp_view_title, sizeof pp_view_title, "%s", g_lib->artists[idx].name);
    pp_enter_flow(PP_ARTISTS);
}

static void pp_view_folder(int idx)
{
    if (idx < 0 || idx >= pp_ndirs) return;
    int dlen = (int)strlen(pp_dirs[idx].dir);
    pp_ntracks = 0;
    for (int i = 0; i < g_lib->ntracks && pp_ntracks < PP_VIEW_MAX; i++) {
        const char *p = g_lib->tracks[i].path;
        if (!strncmp(p, pp_dirs[idx].dir, (size_t)dlen) && p[dlen] == '/') pp_tracks[pp_ntracks++] = i;
    }
    snprintf(pp_view_title, sizeof pp_view_title, "%s", pp_dirs[idx].name);
    pp_enter_flow(PP_FOLDERS);
}

static void pp_bg(void)
{
    /* Vpod's pastel mesh wallpaper (the same art as the LiveArea background).
     * Keep the old light gradient as a fallback for desktop captures where
     * the Mixtape asset root is not mounted. */
    if (!pp_wallpaper_tried) {
        pp_wallpaper_tried = true;
        pp_wallpaper = as_image_load(as_asset("assets/ui/vpod_wallpaper.png"), 960);
    }
    if (pp_wallpaper) {
        as_image(pp_wallpaper, as_screen(), 1.f);
        as_fill_v(as_rect(0, 0, 960, 160), 0, as_hexa(0xFFFFFF, 0.50f), as_hexa(0xFFFFFF, 0.f));
    } else {
        as_fill_v(as_screen(), 0, as_hex(0xFCFDFE), as_hex(0xE2EDF8));
        as_fill_v(as_rect(0, 0, 960, 160), 0, as_hexa(0xFFFFFF, 0.72f), as_hexa(0xFFFFFF, 0.f));
    }
}

static void pp_bg_now(void)
{
    /* Requested Now Playing ground: light neutral grey, not the menu's white. */
    as_fill_v(as_screen(), 0, as_hex(0xEFF1F4), as_hex(0xCBD1D9));
    as_fill_v(as_rect(0, 44, 960, 175), 0, as_hexa(0xFFFFFF, 0.36f), as_hexa(0xFFFFFF, 0.f));
}

static void pp_header_ex(const char *title, bool grey)
{
    /* Apple's classic status bar: clock on the left, screen title in the
     * middle and battery level on the right, above a thin bottom border. */
    as_fill_v(as_rect(0, 0, 960, 44), 0, grey ? as_hex(0xF2F4F6) : as_hex(0xFBFCFE),
              grey ? as_hex(0xCFD5DC) : as_hex(0xD3E0EE));
    as_fill(as_rect(0, 1, 960, 1), 0, as_hex(0xFFFFFF));
    as_fill(as_rect(0, 43, 960, 1), 0, grey ? as_hex(0x8D97A2) : as_hex(0x92A4B6));
    int hour = 0, minute = 0; char tm[16];
    as_local_time(&hour, &minute); snprintf(tm, sizeof tm, "%02d:%02d", hour, minute);
    as_text(tm, 24, 9, 24, AS_W_SEMIBOLD, grey ? as_hex(0x353B42) : as_hex(0x263649), AS_AL_LEFT);
    if (title) as_text(title, 480, 6, 30, AS_W_SEMIBOLD, grey ? as_hex(0x1B1E22) : as_hex(0x10151A), AS_AL_CENTER);
    {
        bool chg = false; int pct = as_battery_percent(&chg);
        if (pct >= 0) {
            char ps[16]; snprintf(ps, sizeof ps, "%d%%", pct);
            as_text(ps, 885, 11, 19, AS_W_MEDIUM, as_hex(0x424950), AS_AL_RIGHT);
            as_stroke(as_rect(895, 12, 36, 19), 4, 2.4f, as_hex(0x444B52));
            as_fill(as_rect(932, 18, 4, 8), 1.5f, as_hex(0x444B52));
            int fw = (int)roundf(30.f * AS_CLAMP(pct, 0, 100) / 100.f);
            if (fw > 1) as_fill(as_rect(898, 15, (float)fw, 13), 2, pct <= 15 ? as_hex(0xB83A45) : as_hex(0x2E8248));
        }
    }
}

static void pp_header(const char *left, const char *mid, const char *right)
{
    (void)left; (void)right;
    pp_header_ex(mid, false);
}

static int pp_cloud_count(int cat);
static float pp_cloud_drop_top(int cat);
static int pp_cloud_drop_visible(int cat);
static void pp_draw_cloud_art(void);
static void pp_refresh_online_nowinfo(const NowInfo *n);

static void pp_draw_local_art(void)
{
    const NowInfo *now = pl_active() ? pl_now() : NULL;
    bool active = pl_active(), local_playing = false;
    int track = -1;
    if (g_lib->ntracks > 0) {
        int cur = active ? lib_find(now ? now->path : "") : -1;
        if (cur >= 0) { track = cur; local_playing = true; }
        else {
            if (as_time() >= pp_next_change) { pp_idle = (pp_idle + 1) % g_lib->ntracks; pp_next_change = as_time() + 4.f; }
            track = pp_idle % g_lib->ntracks;
        }
    }
    /* reference: faint glass pane on the right, a thin vertical bevel */
    as_fill(as_rect(507, 44, 453, 500), 0, as_hexa(0x162431, 0.032f));
    as_fill(as_rect(504, 44, 1, 500), 0, as_hexa(0x91A5B8, 0.90f));
    if (track >= 0) {
        const Track *t = &g_lib->tracks[track];
        AsArt art = { 0 };
        art.image = art_get('l', t->path); art.title = t->title; art.meta = t->artist; art.mark = as_icon_music;
        char sub[128];
        as_elevation_f(as_rect(581, 50, 304, 304), 24, 1.5f);
        as_fill(as_rect(581, 50, 304, 304), 24, as_hex(0xF7FAFD));
        as_art(as_rect(597, 66, 272, 272), 18, &art);
        as_text_fit(t->title, 733, 389, 356, 30, AS_W_SEMIBOLD, PP_INK, AS_AL_CENTER);
        as_text_fit(t->artist, 733, 419, 356, 22, AS_W_MEDIUM, PP_MUTED, AS_AL_CENTER);
        if (local_playing) snprintf(sub, sizeof sub, pl_playing() ? "正在播放" : "已暂停");
        else snprintf(sub, sizeof sub, "动态专辑封面");
        as_text(sub, 733, 446, 19, AS_W_MEDIUM, local_playing ? PP_BLUE_D : PP_MUTED, AS_AL_CENTER);
    } else {
        AsArt art = { 0 }; art.title = "Vpod"; art.mark = as_icon_music;
        as_elevation_f(as_rect(581, 50, 304, 304), 24, 1.5f);
        as_fill(as_rect(581, 50, 304, 304), 24, as_hex(0xF7FAFD));
        as_art(as_rect(597, 66, 272, 272), 18, &art);
        as_text("还没有找到本地音乐", 733, 389, 28, AS_W_SEMIBOLD, PP_INK, AS_AL_CENTER);
        as_text("把 FLAC / MP3 / WAV 放进", 733, 421, 21, AS_W_MEDIUM, PP_MUTED, AS_AL_CENTER);
        as_text("ux0:/data/music/", 733, 449, 23, AS_W_SEMIBOLD, PP_BLUE_D, AS_AL_CENTER);
        as_text("在设置中重建曲库或重启 Vpod", 733, 478, 18, AS_W_MEDIUM, PP_MUTED, AS_AL_CENTER);
    }
}

/* Root iPod menu: just the two libraries.  Their submenus are separate home
 * pages so the long-standing row geometry and right-hand artwork pane stay
 * exactly as they were. */
static void pp_draw_home(void)
{
    static const char *const names[2] = { "网易云音乐", "本地音乐" };
    int st = ns_status();
    pp_refresh_online_nowinfo(pl_active() ? pl_now() : NULL);
    pp_bg();
    pp_header(NULL, "Vpod", NULL);
    if (pp_home_sel < 0 || pp_home_sel > 1) pp_home_sel = 0;
    for (int i = 0; i < 2; i++) {
        float y = 72.f + i * 61.2f; bool sel = i == pp_home_sel; char meta[64];
        if (sel) {
            as_fill_v(as_rect(8, y - 5.7f, 491, 51), 8, as_hex(0x5AA2FA), as_hex(0x1D60C6));
            as_fill(as_rect(12, y - 3.8f, 483, 1), 0, as_hexa(0xFFFFFF, 0.32f));
        }
        as_text(names[i], 40, y, 31, AS_W_SEMIBOLD, sel ? PP_WHITE : as_hex(0x16181B), AS_AL_LEFT);
        if (i == 0) {
            if (st == 2) snprintf(meta, sizeof meta, "已连接");
            else if (st == 1) snprintf(meta, sizeof meta, "连接中…");
            else if (st == 3) snprintf(meta, sizeof meta, "未连接");
            else snprintf(meta, sizeof meta, "在线音乐");
        } else snprintf(meta, sizeof meta, "%d 首歌曲", g_lib->ntracks);
        as_text(meta, 456, y + 13, 16, AS_W_MEDIUM, sel ? as_hex(0xDEEDFF) : as_hex(0x5A636D), AS_AL_RIGHT);
        {
            float ch[] = { 470.7f, y + 13.5f, 481.3f, y + 24.9f, 470.7f, y + 36.3f };
            as_polyline(ch, 3, 2.5f, sel ? PP_WHITE : as_hex(0x2A2E33), false);
        }
    }
    if (pp_home_sel == 0) pp_draw_cloud_art(); else pp_draw_local_art();
    as_text("↑↓ 选择   ○ 打开   START 设置   × 退出", 252, 514, 18, AS_W_MEDIUM, as_hex(0x4C525A), AS_AL_CENTER);
}

static void pp_draw_local_menu(void)
{
    static const char *const names[4] = { "全部歌曲", "按作者", "按文件夹", "最近添加" };
    pp_refresh_online_nowinfo(pl_active() ? pl_now() : NULL);
    pp_bg();
    pp_header_ex("本地音乐", false);
    if (pp_local_sel < 0 || pp_local_sel > 3) pp_local_sel = 0;
    for (int i = 0; i < 4; i++) {
        float y = 72.f + i * 61.2f; bool sel = i == pp_local_sel; char meta[64];
        if (sel) {
            as_fill_v(as_rect(8, y - 5.7f, 491, 51), 8, as_hex(0x5AA2FA), as_hex(0x1D60C6));
            as_fill(as_rect(12, y - 3.8f, 483, 1), 0, as_hexa(0xFFFFFF, 0.32f));
        }
        as_text(names[i], 40, y, 31, AS_W_SEMIBOLD, sel ? PP_WHITE : as_hex(0x16181B), AS_AL_LEFT);
        if (i == 0) snprintf(meta, sizeof meta, "%d 首歌曲", g_lib->ntracks);
        else if (i == 1) snprintf(meta, sizeof meta, "%d 位作者", g_lib->nartists);
        else if (i == 2) snprintf(meta, sizeof meta, "%d 个文件夹", pp_ndirs);
        else snprintf(meta, sizeof meta, "%d 张专辑", g_lib->nshown);
        as_text(meta, 456, y + 13, 16, AS_W_MEDIUM, sel ? as_hex(0xDEEDFF) : as_hex(0x5A636D), AS_AL_RIGHT);
        {
            float ch[] = { 470.7f, y + 13.5f, 481.3f, y + 24.9f, 470.7f, y + 36.3f };
            as_polyline(ch, 3, 2.5f, sel ? PP_WHITE : as_hex(0x2A2E33), false);
        }
    }
    pp_draw_local_art();
    as_text("↑↓ 选择   ○ 打开   □ 重新扫描   × 返回", 252, 514, 18, AS_W_MEDIUM, as_hex(0x4C525A), AS_AL_CENTER);
}

static void pp_draw_cookie_button(void)
{
    as_fill(as_rect(593, 470, 280, 32), 16, as_hex(0xEAF3FD));
    as_stroke(as_rect(593, 470, 280, 32), 16, 1.5f, as_hex(0xBFD9F5));
    as_text("Cookie 设置说明", 733, 476, 18, AS_W_SEMIBOLD, PP_BLUE_D, AS_AL_CENTER);
}

static void pp_draw_netease_menu(void)
{
    int st = ns_status();
    pp_refresh_online_nowinfo(pl_active() ? pl_now() : NULL);
    pp_bg();
    pp_header_ex("网易云音乐", false);
    if (st != 2) {
        if (st == 3) {
            as_text("网易云音乐未连接", 40, 70, 30, AS_W_SEMIBOLD, as_hex(0xB83A45), AS_AL_LEFT);
            as_text_wrap(ns_message(), 40, 111, 448, 19, AS_W_MEDIUM, as_hex(0x4D5866), 1.28f, AS_AL_LEFT, 2);
            as_elevation_f(as_rect(24, 166, 468, 308), 20, 1.2f);
            as_fill(as_rect(24, 166, 468, 308), 20, PP_WHITE);
            as_text("使用自己的网易云 Cookie", 46, 180, 22, AS_W_SEMIBOLD, as_hex(0x153B66), AS_AL_LEFT);
            as_text_fit("1  浏览器打开 music.163.com 并登录。", 46, 214, 424, 18, AS_W_MEDIUM, PP_INK, AS_AL_LEFT);
            as_text_fit("2  按 F12 → Network（网络），刷新后点任意请求。", 46, 241, 424, 18, AS_W_MEDIUM, PP_INK, AS_AL_LEFT);
            as_text_fit("    复制请求头里的 Cookie（需含 MUSIC_U）。", 46, 265, 424, 18, AS_W_MEDIUM, PP_INK, AS_AL_LEFT);
            as_text_fit("3  记事本粘贴，保存为 UTF-8 的 cookie.txt。", 46, 293, 424, 18, AS_W_MEDIUM, PP_INK, AS_AL_LEFT);
            as_text_fit("4  VitaShell 把 cookie.txt 放到：", 46, 321, 424, 18, AS_W_MEDIUM, PP_INK, AS_AL_LEFT);
            as_fill(as_rect(44, 346, 428, 34), 10, as_hex(0xEAF3FD));
            as_text_fit(NS_COOKIE_PATH, 54, 351, 408, 20, AS_W_SEMIBOLD, PP_BLUE_D, AS_AL_LEFT);
            as_text_fit("5  回到这里，按 ○ 重新检查 Cookie。", 46, 388, 424, 18, AS_W_MEDIUM, PP_INK, AS_AL_LEFT);
            as_text_fit("按 □ 查看完整步骤", 46, 416, 424, 18, AS_W_SEMIBOLD, PP_BLUE_D, AS_AL_LEFT);
            as_text_fit("Cookie 是登录凭证，不要发给别人。", 46, 440, 424, 17, AS_W_MEDIUM, as_hex(0x6F7B8B), AS_AL_LEFT);
        } else {
            as_text(st == 4 || st == 5 ? "正在读取歌单…" : "正在连接网易云…", 40, 84, 30, AS_W_SEMIBOLD, as_hex(0x305C97), AS_AL_LEFT);
            as_text_wrap(ns_message(), 40, 126, 448, 21, AS_W_MEDIUM, as_hex(0x4D5866), 1.3f, AS_AL_LEFT, 2);
            if (st == 1) as_text("首次 TLS 握手和读取歌单需要几秒", 40, 172, 19, AS_W_MEDIUM, PP_MUTED, AS_AL_LEFT);
        }
        pp_draw_cloud_art();
        pp_draw_cookie_button();
        if (st == 3)
            as_text("○ 重试    □ 设置说明    × 返回", 252, 514, 18, AS_W_MEDIUM, as_hex(0x4C525A), AS_AL_CENTER);
        else
            as_text("请稍候…    × 返回", 252, 514, 18, AS_W_MEDIUM, as_hex(0x4C525A), AS_AL_CENTER);
        return;
    }
    static const char *const cats[3] = { "我创建的", "我收藏的", "最近播放" };
    int ccount[3] = { ns_created_count(), ns_subscribed_count(), ns_recent_count() };
    if (pp_cloud_root < 0 || pp_cloud_root > 2) pp_cloud_root = 0;
    int last = pp_cloud_cat >= 0 ? pp_cloud_cat : 2;
    for (int i = 0; i <= last; i++) {
        float y = 72.f + i * 61.2f; bool sel = i == pp_cloud_root;
        char sub[64];
        if (sel) {
            as_fill_v(as_rect(8, y - 5.7f, 491, 51), 8, as_hex(0x5AA2FA), as_hex(0x1D60C6));
            as_fill(as_rect(12, y - 3.8f, 483, 1), 0, as_hexa(0xFFFFFF, 0.32f));
        }
        as_text(cats[i], 40, y, 31, AS_W_SEMIBOLD, sel ? PP_WHITE : as_hex(0x16181B), AS_AL_LEFT);
        if (i == 2) snprintf(sub, sizeof sub, "%d 首歌曲", ccount[i]); else snprintf(sub, sizeof sub, "%d 个歌单", ccount[i]);
        as_text(sub, 456, y + 13, 16, AS_W_MEDIUM, sel ? as_hex(0xDEEDFF) : as_hex(0x5A636D), AS_AL_RIGHT);
        {
            float ch[] = { 470.7f, y + 13.5f, 481.3f, y + 24.9f, 470.7f, y + 36.3f };
            as_polyline(ch, 3, 2.5f, sel ? PP_WHITE : as_hex(0x2A2E33), false);
        }
    }
    if (pp_cloud_cat >= 0) {
        int cat = pp_cloud_cat, nc = pp_cloud_count(cat);
        float top = pp_cloud_drop_top(cat); int vis = pp_cloud_drop_visible(cat);
        float max_h = 492.f - top;
        if (pp_child_sel < 0) pp_child_sel = 0;
        if (pp_child_sel >= nc) pp_child_sel = nc > 0 ? nc - 1 : 0;
        if (pp_child_sel < pp_child_scroll) pp_child_scroll = pp_child_sel;
        if (pp_child_sel >= pp_child_scroll + vis) pp_child_scroll = pp_child_sel - vis + 1;
        if (pp_child_scroll > nc - vis) pp_child_scroll = nc - vis;
        if (pp_child_scroll < 0) pp_child_scroll = 0;
        as_clip_push(as_rect(0, top, 508, max_h));
        if (nc <= 0) as_text("这里还没有内容", 244, top + 22, 22, AS_W_MEDIUM, as_hex(0x4A5562), AS_AL_CENTER);
        for (int row = 0; row < vis; row++) {
            int i = pp_child_scroll + row; if (i >= nc) break;
            float y = top + row * 34.f; bool sel = i == pp_child_sel; char meta[160];
            if (sel) {
                as_fill_v(as_rect(10.7f, y - 2.3f, 938.7f, 32.9f), 8, as_hex(0x5AA2FA), as_hex(0x1D60C6));
                as_fill(as_rect(14, y - 0.8f, 932, 1), 0, as_hexa(0xFFFFFF, 0.30f));
            } else if (i < nc - 1) as_fill(as_rect(40, y + 31.5f, 450, 1), 0, as_hexa(0xC3C9CF, 0.95f));
            const char *name = ""; int count = 0;
            if (cat == 2) {
                const NsTrack *t = ns_recent_at(i);
                if (t) { name = t->name; snprintf(meta, sizeof meta, "%s", t->artist); }
            } else {
                int pi = cat == 0 ? ns_created_index(i) : ns_subscribed_index(i);
                const NsPlaylist *p = ns_playlist_at(pi);
                if (p) { name = p->name; count = p->track_count; }
                snprintf(meta, sizeof meta, "%d 首", count);
            }
            as_text_fit(name, 40, y + 4, cat == 2 ? 280 : 320, 21, AS_W_SEMIBOLD, sel ? PP_WHITE : as_hex(0x15171A), AS_AL_LEFT);
            as_text_fit(meta, 486, y + 6, cat == 2 ? 130 : 80, 17, AS_W_MEDIUM, sel ? as_hex(0xE4F0FF) : as_hex(0x5D646D), AS_AL_RIGHT);
        }
        as_clip_pop();
        if (nc > vis) as_scrollbar(as_rect(493, top, 4, vis * 34.f), (float)pp_child_scroll, (float)vis, (float)nc);
    }
    pp_draw_cloud_art();
    pp_draw_cookie_button();
    if (pp_cloud_cat >= 0)
        as_text("↑↓ 选择   L/R 翻页   ○ 打开   × 收起", 252, 514, 18, AS_W_MEDIUM, as_hex(0x4C525A), AS_AL_CENTER);
    else
        as_text("↑↓ 选择   ○ 展开   □ 说明   × 返回", 252, 514, 18, AS_W_MEDIUM, as_hex(0x4C525A), AS_AL_CENTER);
}

static void pp_draw_cookie_help(void)
{
    pp_bg();
    pp_header_ex("Cookie 设置说明", false);
    as_elevation_f(as_rect(34, 56, 892, 438), 24, 1.5f);
    as_fill(as_rect(34, 56, 892, 438), 24, PP_WHITE);
    const float X = 62.f;
    as_text("网易云音乐 Cookie 设置", X, 70, 30, AS_W_SEMIBOLD, as_hex(0x10151A), AS_AL_LEFT);
    as_text_fit("Cookie 相当于登录凭证：只使用自己账号的，不要发给别人或公开上传。", X, 112, 836, 19, AS_W_MEDIUM, as_hex(0x566371), AS_AL_LEFT);
    as_text_fit("1  电脑浏览器打开 music.163.com 并登录，按 F12 打开开发者工具。", X, 146, 836, 21, AS_W_MEDIUM, PP_INK, AS_AL_LEFT);
    as_text_fit("2  切到 Network（网络）并刷新，点任意请求，在 Request Headers", X, 178, 836, 21, AS_W_MEDIUM, PP_INK, AS_AL_LEFT);
    as_text_fit("    中复制整段 Cookie（需要包含 MUSIC_U）。", X, 205, 836, 21, AS_W_MEDIUM, PP_INK, AS_AL_LEFT);
    as_text_fit("3  新建记事本，粘贴 Cookie，另存为 UTF-8 的 cookie.txt。", X, 238, 836, 21, AS_W_MEDIUM, PP_INK, AS_AL_LEFT);
    as_text_fit("    只粘贴 MUSIC_U=... 这一段也可以。", X, 265, 836, 21, AS_W_MEDIUM, PP_INK, AS_AL_LEFT);
    as_text_fit("4  用 VitaShell 把 cookie.txt 放到内存卡：", X, 298, 836, 21, AS_W_MEDIUM, PP_INK, AS_AL_LEFT);
    as_fill(as_rect(44, 330, 560, 42), 12, as_hex(0xEAF3FD));
    as_text(NS_COOKIE_PATH, 60, 337, 27, AS_W_SEMIBOLD, PP_BLUE_D, AS_AL_LEFT);
    as_text_fit("5  回到「网易云音乐」菜单，按 ○ 重新检查 Cookie。", X, 381, 836, 21, AS_W_MEDIUM, PP_INK, AS_AL_LEFT);
    as_text_fit("提示：Cookie 是登录凭证，不要发给别人或公开上传；「清理缓存」不会删除它。", X, 418, 836, 18, AS_W_MEDIUM, as_hex(0x566371), AS_AL_LEFT);
    as_text_fit("发布共享版不内置任何人的 Cookie，请每位用户创建自己的 cookie.txt。", X, 446, 836, 18, AS_W_MEDIUM, as_hex(0x566371), AS_AL_LEFT);
    as_text("× 返回    ○ 重新检查 Cookie", 480, 514, 18, AS_W_MEDIUM, as_hex(0x4C525A), AS_AL_CENTER);
}

static void pp_draw_list(int folder)
{
    int n = folder ? pp_ndirs : g_lib->nartists;
    const int visible = 11, row_h = 38;
    char title[64], count[64];
    if (pp_sel < 0) pp_sel = n ? (pp_sel % n + n) % n : 0;
    if (n && pp_sel >= n) pp_sel %= n;
    if (pp_sel < pp_scroll) pp_scroll = pp_sel;
    if (pp_sel >= pp_scroll + visible) pp_scroll = pp_sel - visible + 1;
    if (pp_scroll > n - visible) pp_scroll = n - visible;
    if (pp_scroll < 0) pp_scroll = 0;
    pp_bg();
    snprintf(title, sizeof title, folder ? "按文件夹" : "按作者");
    snprintf(count, sizeof count, "%d 个分类", n);
    pp_header(NULL, title, NULL);
    for (int row = 0; row < visible; row++) {
        int i = pp_scroll + row; if (i >= n) break;
        float y = 64.f + row * row_h; bool sel = i == pp_sel; char meta[64];
        if (sel) {
            /* reference playlist rows: blue_small 704 x 29 at (8, y-2) */
            as_fill_v(as_rect(10.7f, y - 2.3f, 938.7f, 32.9f), 8, as_hex(0x5AA2FA), as_hex(0x1D60C6));
            as_fill(as_rect(14, y - 0.8f, 932, 1), 0, as_hexa(0xFFFFFF, 0.30f));
        } else if (i < n - 1) {
            as_fill(as_rect(40, y + 34, 885, 1), 0, as_hexa(0xC3C9CF, 0.95f));
        }
        const char *name = folder ? pp_dirs[i].name : g_lib->artists[i].name;
        int c = folder ? pp_dirs[i].count : g_lib->artists[i].ntracks;
        snprintf(meta, sizeof meta, "%d 首", c);
        as_text_fit(name, 40, y, 790, 23, AS_W_SEMIBOLD, sel ? PP_WHITE : as_hex(0x15171A), AS_AL_LEFT);
        as_text(meta, 907, y + 3, 18, AS_W_MEDIUM, sel ? as_hex(0xE4F0FF) : as_hex(0x5D646D), AS_AL_RIGHT);
    }
    if (n > 0) as_scrollbar(as_rect(950, 64, 4, 418), (float)pp_scroll, (float)visible, (float)n);
    as_text("↑↓ 选择    L/R 翻页    ○ 打开 Cover Flow    × 返回", 480, 514, 18, AS_W_MEDIUM, as_hex(0x4C525A), AS_AL_CENTER);
}

/* NetEase account screen.  Stage 1: native HTTPS sign-in and playlist list. */
static int pp_cloud_count(int cat)
{
    return cat == 0 ? ns_created_count() : cat == 1 ? ns_subscribed_count() : ns_recent_count();
}

static float pp_cloud_drop_top(int cat)
{
    return 72.f + cat * 61.2f + 54.5f;
}

static int pp_cloud_drop_visible(int cat)
{
    int v = (int)((492.f - pp_cloud_drop_top(cat)) / 34.f);
    return v < 1 ? 1 : v;
}

static int pp_entry_art_idx = -1, pp_entry_art_prev = -1;
static float pp_entry_art_t0;
static bool pp_numeric_title(const char *s)
{
    if (!s || !*s) return false; int n = 0;
    for (; *s; s++, n++) if (!isdigit((unsigned char)*s)) return false;
    return n >= 5;
}
static int pp_recent_cover_ready(int i)
{
    const NsTrack *t = ns_recent_at(i); if (!t) return 0;
    char p[512]; snprintf(p, sizeof p, "ux0:/data/Vpod/cache/%lld_s.jpg", t->id);
    FILE *f = fopen(p, "rb"); if (!f) return 0; fclose(f); return 1;
}

/* RG34XX "动态专辑封面" on the right pane: current track while playing,
 * otherwise a 4-second recent-album slideshow with a 0.8s crossfade. */
static void pp_draw_cloud_art(void)
{
    const float X = 581, Y = 50, W = 304, H = 304, AX = 597, AY = 66, AW = 272;
    float now = as_time();
    bool playing_now = pl_active();
    const NowInfo *nowinfo = playing_now ? pl_now() : NULL;
    const char *title = "网易云音乐", *artist = "正在加载动态封面…", *label = "动态专辑封面";
    const AsImage *img = NULL;
    float alpha = 1.f;
    if (playing_now && nowinfo) {
        img = pp_now_art(nowinfo);
        title = nowinfo->title; artist = nowinfo->artist;
        label = pl_playing() ? "正在播放" : "已暂停";
        if (pp_numeric_title(title)) { title = "正在读取歌曲信息…"; artist = ""; }
    } else {
        /* Several recently played songs can belong to the same album.  The
         * slideshow is about albums, so one cover URL appears only once. */
        int cand[16], nc = 0, nr = ns_recent_count(); if (nr > 64) nr = 64;
        for (int i = 0; i < nr && nc < 16; i++) {
            const NsTrack *t = ns_recent_at(i); if (!t || !t->cover_url[0]) continue;
            bool dup = false;
            for (int k = 0; k < nc; k++) { const NsTrack *p = ns_recent_at(cand[k]); if (p && !strcmp(t->cover_url, p->cover_url)) { dup = true; break; } }
            if (!dup) cand[nc++] = i;
        }
        int cur = -1; for (int k = 0; k < nc; k++) if (cand[k] == pp_entry_art_idx) { cur = k; break; }
        if (nc > 0) {
            bool any = false; for (int k = 0; k < nc; k++) if (pp_recent_cover_ready(cand[k])) { any = true; break; }
            if (any) {
                if (cur < 0 || !pp_recent_cover_ready(pp_entry_art_idx)) {
                    for (int k = 0; k < nc; k++) if (pp_recent_cover_ready(cand[k])) { cur = k; pp_entry_art_idx = cand[k]; pp_entry_art_prev = -1; pp_entry_art_t0 = now; break; }
                }
                if (cur >= 0 && now - pp_entry_art_t0 >= 4.f) {
                    int next = -1;
                    for (int k = 1; k < nc; k++) { int q = (cur + k) % nc; if (pp_recent_cover_ready(cand[q])) { next = q; break; } }
                    if (next < 0) next = cur;
                    if (cand[next] != pp_entry_art_idx) { pp_entry_art_prev = pp_entry_art_idx; pp_entry_art_idx = cand[next]; pp_entry_art_t0 = now; }
                    else pp_entry_art_t0 = now;
                }
                float p = (now - pp_entry_art_t0) / 0.8f; if (p > 1.f) p = 1.f; p = p * p * (3.f - 2.f * p);
                const NsTrack *t = ns_recent_at(pp_entry_art_idx);
                if (t) {
                    char path[512]; snprintf(path, sizeof path, "ux0:/data/Vpod/cache/%lld_s.jpg", t->id);
                    img = art_get('l', path); title = t->name; artist = t->artist; alpha = p;
                }
            }
        }
    }
    as_fill(as_rect(507, 44, 453, 500), 0, as_hexa(0x162431, 0.032f));
    as_fill(as_rect(504, 44, 1, 500), 0, as_hexa(0x91A5B8, 0.90f));
    as_elevation_f(as_rect(X, Y, W, H), 24, 1.5f);
    as_fill(as_rect(X, Y, W, H), 24, as_hex(0xF7FAFD));
    if (playing_now && alpha >= 1.f) {
        AsArt a = { 0 }; a.image = img; a.title = title; a.meta = artist; a.mark = as_icon_music;
        as_art(as_rect(AX, AY, AW, AW), 18, &a);
    } else if (img) {
        if (pp_entry_art_prev >= 0 && pp_entry_art_prev < ns_recent_count() && pp_entry_art_prev != pp_entry_art_idx) {
            const NsTrack *pt = ns_recent_at(pp_entry_art_prev);
            if (pt) {
                char pp[512]; snprintf(pp, sizeof pp, "ux0:/data/Vpod/cache/%lld_s.jpg", pt->id);
                const AsImage *pi = art_get('l', pp);
                if (pi) {
                    AsArt pa = { 0 }; pa.image = pi; pa.title = pt->name; pa.meta = pt->artist; pa.mark = as_icon_music;
                    as_art(as_rect(AX, AY, AW, AW), 18, &pa);
                }
            }
        }
        if (alpha > 0.f) {
            as_alpha_push(alpha);
            AsArt a = { 0 }; a.image = img; a.title = title; a.meta = artist; a.mark = as_icon_music;
            as_art(as_rect(AX, AY, AW, AW), 18, &a);
            as_alpha_pop();
        }
    } else {
        AsArt a = { 0 }; a.image = NULL; a.title = title; a.meta = artist; a.mark = as_icon_music;
        as_art(as_rect(AX, AY, AW, AW), 18, &a);
    }
    as_text_fit(title, 733, 389, 356, 30, AS_W_SEMIBOLD, PP_INK, AS_AL_CENTER);
    as_text_fit(artist, 733, 419, 356, 22, AS_W_MEDIUM, PP_MUTED, AS_AL_CENTER);
    as_text(label, 733, 446, 19, AS_W_MEDIUM, playing_now ? PP_BLUE_D : PP_MUTED, AS_AL_CENTER);
}

static void pp_draw_cloud(void)
{
    int st = ns_status(), n = ns_playlist_count();
    pp_bg();
    pp_header_ex(st == 5 ? "歌单曲目" : "网易云音乐", false);
    if (st == 5) {
        int tn = ns_track_count();
        char sum[260];
        int pst = ns_play_state();
        if (pst == 1) {
            as_text_fit(ns_play_message(), 480, 54, 880, 21, AS_W_SEMIBOLD, as_hex(0x2564B4), AS_AL_CENTER);
        } else if (pst == 3) {
            snprintf(sum, sizeof sum, "%s    ·    按 ○ 重试", ns_play_message());
            as_text_fit(sum, 480, 54, 880, 21, AS_W_SEMIBOLD, as_hex(0xA8323D), AS_AL_CENTER);
        } else {
            snprintf(sum, sizeof sum, "%s    ·    %d 首", ns_opened_playlist_name(), tn);
            as_text_fit(sum, 480, 54, 880, 20, AS_W_SEMIBOLD, as_hex(0x354E6B), AS_AL_CENTER);
        }
        const int visible = 8, row_h = 49, top = 87;
        if (tn > 0) {
            if (pp_sel < 0) pp_sel = 0; if (pp_sel >= tn) pp_sel = tn - 1;
            if (pp_sel < pp_scroll) pp_scroll = pp_sel;
            if (pp_sel >= pp_scroll + visible) pp_scroll = pp_sel - visible + 1;
            if (pp_scroll > tn - visible) pp_scroll = tn - visible; if (pp_scroll < 0) pp_scroll = 0;
            for (int row = 0; row < visible; row++) {
                int i = pp_scroll + row; if (i >= tn) break;
                const NsTrack *t = ns_track_at(i);
                float y = (float)top + row * row_h; bool sel = i == pp_sel;
                if (sel) {
                    as_fill_v(as_rect(10.7f, y, 938.7f, 44), 8, as_hex(0x5AA2FA), as_hex(0x1D60C6));
                    as_fill(as_rect(14, y + 1, 932, 1), 0, as_hexa(0xFFFFFF, 0.30f));
                } else if (i < tn - 1) as_fill(as_rect(40, y + 47, 885, 1), 0, as_hexa(0xC3C9CF, 0.95f));
                as_text_fit(t ? t->name : "", 40, y + 1, 850, 22, AS_W_SEMIBOLD, sel ? PP_WHITE : as_hex(0x15171A), AS_AL_LEFT);
                as_text_fit(t ? t->artist : "", 40, y + 23, 850, 16, AS_W_MEDIUM, sel ? as_hex(0xDDEBFF) : as_hex(0x64707D), AS_AL_LEFT);
            }
            if (tn > visible) as_scrollbar(as_rect(950, (float)top, 4, visible * (float)row_h), (float)pp_scroll, (float)visible, (float)tn);
        } else {
            as_text(ns_message(), 480, 240, 25, AS_W_SEMIBOLD, as_hex(0x515C69), AS_AL_CENTER);
        }
        as_text("↑↓ 选择    L/R 翻页    × 返回歌单    ○ 下载到缓存并播放", 480, 514, 18, AS_W_MEDIUM, as_hex(0x4C525A), AS_AL_CENTER);
        return;
    }
    if (st != 2) {
        AsColor ink = st == 3 ? as_hex(0xB83A45) : as_hex(0x305C97);
        as_text(st == 3 ? "连接失败" : "正在连接网易云…", 480, 205, 32, AS_W_SEMIBOLD, ink, AS_AL_CENTER);
        as_text(ns_message(), 480, 263, 23, AS_W_MEDIUM, as_hex(0x4D5866), AS_AL_CENTER);
        as_text(st == 3 ? "○ 重试    × 返回" : "首次 TLS 握手和读取歌单需要几秒    × 返回", 480, 514, 18, AS_W_MEDIUM, as_hex(0x4C525A), AS_AL_CENTER);
        return;
    }
    /* Old RG34XX root: three categories, Accordion submenu inside the
     * left pane. Parent stays highlighted while its child list is open. */
    (void)n;
    static const char *const cats[3] = { "我创建的", "我收藏的", "最近播放" };
    int ccount[3] = { ns_created_count(), ns_subscribed_count(), ns_recent_count() };
    int last = pp_cloud_cat >= 0 ? pp_cloud_cat : 2;
    for (int i = 0; i <= last; i++) {
        float y = 72.f + i * 61.2f; bool sel = i == pp_cloud_root;
        char sub[48];
        if (sel) {
            as_fill_v(as_rect(8, y - 5.7f, 491, 51), 8, as_hex(0x5AA2FA), as_hex(0x1D60C6));
            as_fill(as_rect(12, y - 3.8f, 483, 1), 0, as_hexa(0xFFFFFF, 0.32f));
        }
        as_text(cats[i], 40, y, 31, AS_W_SEMIBOLD, sel ? PP_WHITE : as_hex(0x16181B), AS_AL_LEFT);
        if (i == 2) snprintf(sub, sizeof sub, "%d 首歌曲", ccount[i]); else snprintf(sub, sizeof sub, "%d 个歌单", ccount[i]);
        as_text(sub, 456, y + 13, 16, AS_W_MEDIUM, sel ? as_hex(0xDEEDFF) : as_hex(0x5A636D), AS_AL_RIGHT);
        {
            float ch[] = { 470.7f, y + 13.5f, 481.3f, y + 24.9f, 470.7f, y + 36.3f };
            as_polyline(ch, 3, 2.5f, sel ? PP_WHITE : as_hex(0x2A2E33), false);
        }
    }
    if (pp_cloud_cat >= 0) {
        int cat = pp_cloud_cat, nc = ccount[cat];
        float top = pp_cloud_drop_top(cat);
        int vis = pp_cloud_drop_visible(cat);
        float max_h = 492.f - top;
        if (pp_child_sel < 0) pp_child_sel = 0;
        if (pp_child_sel >= nc) pp_child_sel = nc > 0 ? nc - 1 : 0;
        if (pp_child_sel < pp_child_scroll) pp_child_scroll = pp_child_sel;
        if (pp_child_sel >= pp_child_scroll + vis) pp_child_scroll = pp_child_sel - vis + 1;
        if (pp_child_scroll > nc - vis) pp_child_scroll = nc - vis;
        if (pp_child_scroll < 0) pp_child_scroll = 0;
        as_clip_push(as_rect(0, top, 508, max_h));
        if (nc <= 0) as_text("这里还没有内容", 244, top + 22, 22, AS_W_MEDIUM, as_hex(0x4A5562), AS_AL_CENTER);
        for (int row = 0; row < vis; row++) {
            int i = pp_child_scroll + row; if (i >= nc) break;
            float y = top + row * 34.f; bool sel = i == pp_child_sel; char meta[160];
            if (sel) {
                as_fill_v(as_rect(10.7f, y - 2.3f, 938.7f, 32.9f), 8, as_hex(0x5AA2FA), as_hex(0x1D60C6));
                as_fill(as_rect(14, y - 0.8f, 932, 1), 0, as_hexa(0xFFFFFF, 0.30f));
            } else if (i < nc - 1) as_fill(as_rect(40, y + 31.5f, 450, 1), 0, as_hexa(0xC3C9CF, 0.95f));
            const char *name = ""; int count = 0;
            if (cat == 2) {
                const NsTrack *t = ns_recent_at(i);
                if (t) { name = t->name; snprintf(meta, sizeof meta, "%s", t->artist); }
            } else {
                int pi = cat == 0 ? ns_created_index(i) : ns_subscribed_index(i);
                const NsPlaylist *p = ns_playlist_at(pi);
                if (p) { name = p->name; count = p->track_count; }
                snprintf(meta, sizeof meta, "%d 首", count);
            }
            as_text_fit(name, 40, y + 4, cat == 2 ? 280 : 320, 21, AS_W_SEMIBOLD, sel ? PP_WHITE : as_hex(0x15171A), AS_AL_LEFT);
            as_text_fit(meta, 486, y + 6, cat == 2 ? 130 : 80, 17, AS_W_MEDIUM, sel ? as_hex(0xE4F0FF) : as_hex(0x5D646D), AS_AL_RIGHT);
        }
        as_clip_pop();
        if (nc > vis) as_scrollbar(as_rect(493, top, 4, vis * 34.f), (float)pp_child_scroll, (float)vis, (float)nc);
    }
    pp_draw_cloud_art();
    if (pp_cloud_cat >= 0)
        as_text("↑↓ 选择    L/R 翻页    ○ 打开    × 收起", 480, 514, 18, AS_W_MEDIUM, as_hex(0x4C525A), AS_AL_CENTER);
    else
        as_text("↑↓ / L R 选择    ○ 展开    × 返回", 480, 514, 18, AS_W_MEDIUM, as_hex(0x4C525A), AS_AL_CENTER);
}

/* ------------------------------------------------------------------ */
/* RG34XX Cover Flow: original four-corner perspective templates       */
/* ------------------------------------------------------------------ */
#define PP_STAGE_W 960
#define PP_STAGE_H 544
#define PP_STAGE_LOW_W 256
#define PP_STAGE_LOW_H 145
#define PP_STAGE_ONLINE_REST_W 640
#define PP_STAGE_ONLINE_REST_H 363
#define PP_STAGE_BUFS 4
static const float PP_CF[5][4][2] = {
    {{235,42},{485,42},{485,292},{235,292}},
    {{155,58},{345,92},{345,236},{155,270}},
    {{75,76},{225,110},{225,230},{75,268}},
    {{-35,96},{75,126},{75,234},{-35,264}},
    {{-165,112},{-65,142},{-65,236},{-165,262}}
};
static const int PP_CF_ALPHA[5] = {255,232,195,155,0};
static const int PP_CF_MIRROR[4] = {1,0,3,2};
static uint8_t *pp_stage_px;
static AsImage *pp_stage_img[2][PP_STAGE_BUFS];   /* 0: half-res while sliding, 1: full-res at rest */
static int pp_stage_next[2], pp_stage_last[2] = {-1, -1};
static uint32_t pp_stage_sig[2];
static bool pp_stage_have_sig[2];
static int pp_stage_w = PP_STAGE_W, pp_stage_h = PP_STAGE_H;
static AsImage *pp_stage_display;

typedef struct { float q[4][2]; int alpha; } PPCard;

static bool pp_cf_quad(float d, PPCard *c)
{
    float ad = fabsf(d); int k = (int)ad; float f = ad - (float)k;
    if (ad >= 3.999f || k < 0 || k > 3) return false;
    for (int i = 0; i < 4; i++) {
        float ox, x, y;
        if (d > 0) {
            ox = PP_CF[k][PP_CF_MIRROR[i]][0] * (1.f - f) + PP_CF[k + 1][PP_CF_MIRROR[i]][0] * f;
            y = PP_CF[k][PP_CF_MIRROR[i]][1] * (1.f - f) + PP_CF[k + 1][PP_CF_MIRROR[i]][1] * f;
            ox = 720.f - ox;
        } else {
            ox = PP_CF[k][i][0] * (1.f - f) + PP_CF[k + 1][i][0] * f;
            y = PP_CF[k][i][1] * (1.f - f) + PP_CF[k + 1][i][1] * f;
        }
        x = 480.f + (ox - 360.f) * 1.13333f;
        y = 272.f + (y - 240.f) * 1.13333f;
        c->q[i][0] = x; c->q[i][1] = y;
    }
    c->alpha = (int)(PP_CF_ALPHA[k] * (1.f - f) + PP_CF_ALPHA[k + 1] * f + 0.5f);
    return c->alpha > 1;
}

/* Homography: unit square (TL,TR,BR,BL) -> screen quad; return its inverse. */
static bool pp_cf_inverse(const PPCard *c, double m[9])
{
    const float (*q)[2] = c->q;
    double dx1 = q[1][0] - q[2][0], dx2 = q[3][0] - q[2][0];
    double dx3 = q[0][0] - q[1][0] + q[2][0] - q[3][0];
    double dy1 = q[1][1] - q[2][1], dy2 = q[3][1] - q[2][1];
    double dy3 = q[0][1] - q[1][1] + q[2][1] - q[3][1];
    double den = dx1 * dy2 - dx2 * dy1;
    if (fabs(den) < 1e-9) return false;
    double g = (dx3 * dy2 - dx2 * dy3) / den;
    double h = (dx1 * dy3 - dx3 * dy1) / den;
    double a = q[1][0] - q[0][0] + g * q[1][0];
    double b = q[3][0] - q[0][0] + h * q[3][0];
    double d = q[1][1] - q[0][1] + g * q[1][1];
    double e = q[3][1] - q[0][1] + h * q[3][1];
    double A = a, B = b, C = q[0][0], D = d, E = e, F = q[0][1], G = g, H = h;
    double det = A * (E - F * H) - B * (D - F * G) + C * (D * H - E * G);
    if (fabs(det) < 1e-9) return false;
    m[0] = (E - F * H) / det;  m[1] = (C * H - B) / det;   m[2] = (B * F - C * E) / det;
    m[3] = (F * G - D) / det;  m[4] = (A - C * G) / det;   m[5] = (C * D - A * F) / det;
    m[6] = (D * H - E * G) / det; m[7] = (B * G - A * H) / det; m[8] = (A * E - B * D) / det;
    return true;
}

static inline float pp_clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }

static void pp_cf_pixel(uint8_t *dst, const uint8_t *src, int sw, int sh, float u, float v, float opacity, bool flip)
{
    float fx = pp_clampf(u, 0.f, 1.f) * (sw - 1);
    float fy = (flip ? 1.f - v : pp_clampf(v, 0.f, 1.f)) * (sh - 1);
    int x0 = (int)fx, y0 = (int)fy;
    int x1 = x0 + 1 < sw ? x0 + 1 : sw - 1, y1 = y0 + 1 < sh ? y0 + 1 : sh - 1;
    float wx = fx - x0, wy = fy - y0;
    const uint8_t *p00 = src + (y0 * sw + x0) * 4, *p01 = src + (y0 * sw + x1) * 4;
    const uint8_t *p10 = src + (y1 * sw + x0) * 4, *p11 = src + (y1 * sw + x1) * 4;
    float s[4];
    for (int k = 0; k < 4; k++)
        s[k] = (p00[k] * (1.f - wx) + p01[k] * wx) * (1.f - wy) + (p10[k] * (1.f - wx) + p11[k] * wx) * wy;
    float a = s[3] * opacity / 255.f;
    if (a <= 0.001f) return;
    for (int k = 0; k < 3; k++) dst[k] = (uint8_t)(s[k] * a + dst[k] * (1.f - a) + 0.5f);
}

static void pp_cf_render_quad(const PPCard *card, const uint8_t *src, int sw, int sh, bool reflection, float main_alpha)
{
    PPCard c = *card, basecard = *card;
    float sx = (float)pp_stage_w / PP_STAGE_W, sy = (float)pp_stage_h / PP_STAGE_H;
    for (int i = 0; i < 4; i++) {
        basecard.q[i][0] = card->q[i][0] * sx;
        basecard.q[i][1] = card->q[i][1] * sy;
    }
    if (reflection) {
        float rq[4][2];
        rq[0][0] = basecard.q[3][0]; rq[0][1] = basecard.q[3][1] + 4.f * sy;
        rq[1][0] = basecard.q[2][0]; rq[1][1] = basecard.q[2][1] + 4.f * sy;
        rq[2][0] = basecard.q[1][0]; rq[2][1] = 2.f * basecard.q[2][1] - basecard.q[1][1] + 4.f * sy;
        rq[3][0] = basecard.q[0][0]; rq[3][1] = 2.f * basecard.q[3][1] - basecard.q[0][1] + 4.f * sy;
        memcpy(c.q, rq, sizeof rq);
    } else c = basecard;
    double inv[9];
    if (!pp_cf_inverse(&c, inv)) return;
    float fi[9]; for (int k = 0; k < 9; k++) fi[k] = (float)inv[k];
    float minx = c.q[0][0], maxx = minx, miny = c.q[0][1], maxy = miny;
    for (int i = 1; i < 4; i++) {
        if (c.q[i][0] < minx) minx = c.q[i][0]; if (c.q[i][0] > maxx) maxx = c.q[i][0];
        if (c.q[i][1] < miny) miny = c.q[i][1]; if (c.q[i][1] > maxy) maxy = c.q[i][1];
    }
    int x0 = (int)floorf(minx), x1 = (int)ceilf(maxx);
    int y0 = (int)floorf(miny), y1 = (int)ceilf(maxy);
    if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0;
    if (x1 >= pp_stage_w) x1 = pp_stage_w - 1; if (y1 >= pp_stage_h) y1 = pp_stage_h - 1;
    float base = (float)c.alpha / 255.f;
    for (int y = y0; y <= y1; y++) {
        uint8_t *row = pp_stage_px + y * pp_stage_w * 4;
        for (int x = x0; x <= x1; x++) {
            float px = x + 0.5f, py = y + 0.5f;
            float w = fi[6] * px + fi[7] * py + fi[8];
            if (w > -1e-10 && w < 1e-10) continue;
            float u = (fi[0] * px + fi[1] * py + fi[2]) / w;
            float v = (fi[3] * px + fi[4] * py + fi[5]) / w;
            if (u < -0.002f || u > 1.002f || v < -0.002f || v > 1.002f) continue;
            if (reflection) pp_cf_pixel(row + x * 4, src, sw, sh, u, v, base * main_alpha * 0.30f * (1.f - pp_clampf(v, 0.f, 1.f)), true);
            else pp_cf_pixel(row + x * 4, src, sw, sh, u, v, base, false);
        }
    }
}

static uint32_t pp_stage_mix(uint32_t h, uint32_t v) { h ^= v; h *= 16777619u; return h; }

/* Hash every input that changes what the stage texture should look like. */
static uint32_t pp_stage_signature(float pos, int quality, int *visible, PPCard *cards, int *nc)
{
    int center = (int)roundf(pos), n = 0;
    uint32_t h = 2166136261u;
    for (int rad = 3; rad >= 0; rad--)
        for (int side = -1; side <= 1; side += 2) {
            if (rad == 0 && side == 1) break;
            int j = center + side * rad;
            if (j < 0 || j >= pp_flow_count()) continue;
            float d = (float)j - pos;
            if (fabsf(d) >= 3.999f) continue;
            const AsImage *img = pp_flow_art_get(j) ? art_get('l', pp_flow_cover_path(j)) : NULL;
            h = pp_stage_mix(h, pp_flow_online ? (uint32_t)ns_view_at(j)->id : (uint32_t)pp_tracks[j]);
            h = pp_stage_mix(h, (uint32_t)(uintptr_t)img);
            if (nc) {
                if (pp_cf_quad(d, &cards[n])) { visible[n] = j; n++; }
            }
        }
    if (nc) *nc = n;
    h = pp_stage_mix(h, (uint32_t)(int)roundf(pos * (quality ? 64.f : 512.f)));
    h = pp_stage_mix(h, pp_flow_online ? 0x51u : 0x50u);
    return h;
}

static bool pp_stage_build(float pos, bool moving)
{
    int quality = moving ? 0 : 1;
    /* Online cover montage is the heaviest case (7 covers + reflections), so
     * it settles at 640x363 instead of full 960x544; motion uses a 256x145
     * draft while keeping reflections on.  Offline keeps 960x544 at rest. */
    pp_stage_w = moving ? PP_STAGE_LOW_W : (pp_flow_online ? PP_STAGE_ONLINE_REST_W : PP_STAGE_W);
    pp_stage_h = moving ? PP_STAGE_LOW_H : (pp_flow_online ? PP_STAGE_ONLINE_REST_H : PP_STAGE_H);
    int visible[8], n = 0; PPCard cards[8];
    uint32_t sig = pp_stage_signature(pos, quality, visible, cards, &n);
    if (pp_stage_have_sig[quality] && sig == pp_stage_sig[quality] && pp_stage_last[quality] >= 0) {
        pp_stage_display = pp_stage_img[quality][pp_stage_last[quality]];
        return true;
    }
    if (!pp_stage_px) {
        pp_stage_px = malloc(PP_STAGE_W * PP_STAGE_H * 4);
        if (!pp_stage_px) return false;
    }
    for (int y = 0; y < pp_stage_h; y++) {
        float t = (float)y / (pp_stage_h - 1);
        /* Cover Flow on a near-white, light-grey glossy floor (per reference). */
        int r = (int)(248 + (211 - 248) * t + .5f), g = (int)(250 + (220 - 250) * t + .5f), b = (int)(253 + (231 - 253) * t + .5f);
        uint8_t *row = pp_stage_px + y * pp_stage_w * 4;
        for (int x = 0; x < pp_stage_w; x++) {
            row[x * 4] = (uint8_t)r; row[x * 4 + 1] = (uint8_t)g; row[x * 4 + 2] = (uint8_t)b; row[x * 4 + 3] = 255;
        }
    }
    /* All reflections first, then all covers from back to front. */
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < n; i++) {
            const char *artp = pp_flow_cover_path(visible[i]);
            int sw = 0, sh = 0;
            (void)art_get('l', artp);
            const uint8_t *raw = art_rgba('l', artp, &sw, &sh);
            if (!raw || sw < 2 || sh < 2) continue;
            float ad = fabsf((float)visible[i] - pos);
            if (pass == 0) { if (ad < 1.35f) pp_cf_render_quad(&cards[i], raw, sw, sh, true, 1.f); }
            else pp_cf_render_quad(&cards[i], raw, sw, sh, false, 1.f);
        }
    int slot = pp_stage_next[quality];
    if (!pp_stage_img[quality][slot]) pp_stage_img[quality][slot] = as_image_rgba(pp_stage_px, pp_stage_w, pp_stage_h);
    else if (!as_image_update(pp_stage_img[quality][slot], pp_stage_px, pp_stage_w, pp_stage_h)) {
        as_image_free(pp_stage_img[quality][slot]); pp_stage_img[quality][slot] = as_image_rgba(pp_stage_px, pp_stage_w, pp_stage_h);
    }
    if (!pp_stage_img[quality][slot]) return false;
    pp_stage_display = pp_stage_img[quality][slot];
    pp_stage_last[quality] = slot; pp_stage_next[quality] = (slot + 1) % PP_STAGE_BUFS;
    pp_stage_sig[quality] = sig; pp_stage_have_sig[quality] = true;
    return true;
}

static void pp_draw_flow(void)
{
    float pos = as_spring(as_id("pp.flow"), (float)pp_flow_sel, AS_SPRING_GLIDE);
    pp_flow_pos_seen = pos;
    char cnt[64], sub[256];
    int center = (int)roundf(pos);
    bool moving = fabsf(pos - (float)pp_flow_sel) > 0.0015f;
    if (pp_stage_build(pos, moving)) {
        /* True RG34XX flow: covers are software-warped through the original
         * four-corner perspective templates, with flipped/faded reflections.
         * To keep movement fluid on the Vita, the software stage renders at
         * half resolution while sliding (4x fewer pixels/upload bytes), then
         * renders one full-resolution frame when it settles. */
        as_image(pp_stage_display, as_screen(), 1.f);
        pp_header_ex("Cover Flow", true);
        int shown = (int)roundf(pos); if (shown < 0) shown = 0; if (shown >= pp_flow_count()) shown = pp_flow_count() - 1;
        if (shown >= 0) {
            as_text_fit(pp_flow_title_at(shown), 480, 389, 560, 32, AS_W_SEMIBOLD, as_hex(0x15171A), AS_AL_CENTER);
            snprintf(sub, sizeof sub, "%s   ·   %s", pp_flow_artist_at(shown), pp_flow_album_at(shown));
            as_text_fit(sub, 480, 429, 560, 22, AS_W_MEDIUM, as_hex(0x414B56), AS_AL_CENTER);
            snprintf(cnt, sizeof cnt, "%d / %d", shown + 1, pp_flow_count());
            as_text(cnt, 480, 458, 19, AS_W_MEDIUM, as_hex(0x687480), AS_AL_CENTER);
        }
        if (pp_flow_online && ns_queue_busy()) {
            as_text_fit(ns_queue_message(), 480, 482, 600, 17, AS_W_MEDIUM, as_hex(0x536579), AS_AL_CENTER);
        } else if (pp_flow_online && !ns_queue_busy() && ns_queue_message()[0]) {
            as_text_fit(ns_queue_message(), 480, 482, 600, 17, AS_W_MEDIUM, as_hex(0x536579), AS_AL_CENTER);
        }
        as_text("← → / L R  切换封面    ○ 播放    × 返回", 480, 514, 18, AS_W_MEDIUM, as_hex(0x4C525A), AS_AL_CENTER);
        return;
    }
    as_fill_v(as_screen(), 0, as_hex(0x092039), as_hex(0x020710));
    as_text("< 返回", 28, 16, 23, AS_W_MEDIUM, as_hex(0xA9D2F2), AS_AL_LEFT);
    as_text("Cover Flow", 480, 14, 26, AS_W_SEMIBOLD, as_hex(0xC5D6E6), AS_AL_CENTER);
    as_text_fit(pp_view_title, 930, 18, 280, 21, AS_W_MEDIUM, as_hex(0x8CB0CF), AS_AL_RIGHT);
    as_glow(480, 202, 245, 215, as_hexa(0x2A80CE, 0.10f));
    /* fan from the outside in, interpolating smoothly with the spring */
    for (int rad = 2; rad >= 0; rad--) {
        for (int side = -1; side <= 1; side += 2) {
            if (rad == 0 && side == 1) break;
            int j = center + side * rad;
            if (j < 0 || j >= pp_ntracks) continue;
            float d = (float)j - pos, ad = fabsf(d);
            if (ad > 2.65f) continue;
            float size = 286.f - ad * 58.f, alpha = 1.f - ad * 0.27f;
            if (alpha < 0.08f) continue;
            const Track *t = &g_lib->tracks[pp_tracks[j]];
            AsArt art = { 0 };
            art.image = art_get('l', t->path); art.title = t->title; art.meta = t->artist; art.mark = as_icon_music;
            float ax = roundf(480.f + d * 184.f - size * 0.5f), ay = roundf(54.f + ad * 25.f);
            /* A soft reflection under each cover, built from its average colour.
             * Astro's portable GXM layer cannot flip a texture, so this is a
             * fading colour pool instead of a mirrored bitmap. */
            AsColor avg = as_art_color(&art);
            as_alpha_push(alpha);
            as_fill_v(as_rect(ax + 10, ay + size + 5, size - 20, 64), AS_R_LG, as_alpha(avg, 0.36f), as_alpha(avg, 0.f));
            as_art(as_rect(ax, ay, size, size), AS_R_XL, &art);
            as_alpha_pop();
        }
    }
    if (pp_flow_sel >= 0 && pp_flow_sel < pp_ntracks) {
        const Track *t = &g_lib->tracks[pp_tracks[pp_flow_sel]];
        as_fill(as_rect(230, 382, 500, 105), 20, as_hexa(0x061423, 0.78f));
        as_text_fit(t->title, 480, 389, 460, 32, AS_W_SEMIBOLD, as_hex(0xF1F7FC), AS_AL_CENTER);
        snprintf(sub, sizeof sub, "%s   ·   %s", t->artist, t->album);
        as_text_fit(sub, 480, 429, 460, 22, AS_W_MEDIUM, as_hex(0xC7DDED), AS_AL_CENTER);
        snprintf(cnt, sizeof cnt, "%d / %d", pp_flow_sel + 1, pp_ntracks);
        as_text(cnt, 480, 456, 19, AS_W_MEDIUM, as_hex(0x94B5D0), AS_AL_CENTER);
    }
    as_text("← → / L R  切换封面    ○ 播放    × 返回", 480, 512, 18, AS_W_MEDIUM, as_hex(0x88A9C4), AS_AL_CENTER);
}

void pp_browse(void)
{
    pp_build_dirs();
    if ((pp_mode == PP_HOME || pp_mode == PP_NETEASE) && ns_status() == 0) ns_login_async();
    if (pp_poll_online_queue()) return;
    if (pp_cloud_pending_flow) {
        if (ns_status() == 5) {
            pp_cloud_pending_flow = false;
            if (ns_view_open(0, 0) > 0) { ns_back_to_playlists(); pp_enter_online_flow(0); }
            as_input_consume(); return;
        } else if (ns_status() == 3) pp_cloud_pending_flow = false;
    }
    if (pp_mode == PP_CLOUD && ns_status() == 2) { pp_mode = PP_NETEASE; pp_sel = pp_scroll = 0; }
    if (pp_mode == PP_CLOUD) {
        char ready[512];
        if (ns_take_play_ready(ready, sizeof ready)) {
            const char *paths[1] = { ready };
            pl_play(paths, 1, 0, false);
            mixtape_open_player();
            return;
        }
    }
    if (!pp_scroll && pp_mode == PP_HOME) pp_next_change = pp_next_change < 1.f ? 4.f : pp_next_change;
    if (as_pressed(AS_START)) { push(SCR_SETTINGS); return; }

    if (pp_mode == PP_HOME) {
        int tap_row = -1;
        for (int i = 0; i < 2; i++) {
            float y = 72.f + i * 61.2f;
            if (as_touch_item(as_idx(as_id("pp.home.row"), i), as_rect(8, y - 5.7f, 491, 51), 0) == AS_G_TAP) tap_row = i;
        }
        if (as_touch_item(as_id("pp.home.pane"), as_rect(504, 44, 456, 500), 0) == AS_G_TAP && pl_active()) {
            mixtape_open_player(); return;
        }
        if (as_pressed(AS_BACK) || as_pressed(AS_TRIANGLE)) A.quit = true;
        else if (as_pressed(AS_SQUARE)) mixtape_rescan();
        else {
            if (as_nav(AS_UP)) pp_home_sel = (pp_home_sel + 1) % 2;
            if (as_nav(AS_DOWN)) pp_home_sel = (pp_home_sel + 1) % 2;
            if (as_pressed(AS_CONFIRM) || tap_row >= 0) {
                int act = tap_row >= 0 ? tap_row : pp_home_sel;
                pp_home_sel = act;
                if (act == 0) {
                    pp_mode = PP_NETEASE;
                    if (ns_status() == 0) ns_login_async();
                } else pp_mode = PP_LOCAL;
            }
        }
    } else if (pp_mode == PP_NETEASE) {
        int st = ns_status();
        int tap_row = -1, tap_child = -1;
        if (st == 2) {
            int last_row = pp_cloud_cat >= 0 ? pp_cloud_cat : 2;
            for (int i = 0; i <= last_row; i++) {
                float y = 72.f + i * 61.2f;
                if (as_touch_item(as_idx(as_id("pp.net.row"), i), as_rect(8, y - 5.7f, 491, 51), 0) == AS_G_TAP) tap_row = i;
            }
            if (pp_cloud_cat >= 0) {
                int nc = pp_cloud_count(pp_cloud_cat), vis = pp_cloud_drop_visible(pp_cloud_cat);
                float top = pp_cloud_drop_top(pp_cloud_cat);
                for (int row = 0; row < vis; row++) {
                    int i = pp_child_scroll + row; if (i >= nc) break;
                    float y = top + row * 34.f;
                    if (as_touch_item(as_idx(as_id("pp.net.child"), i), as_rect(8, y - 2.3f, 486, 32.9f), 0) == AS_G_TAP) tap_child = i;
                }
            }
        }
        if (as_touch_item(as_id("pp.home.pane"), as_rect(504, 44, 456, 500), 0) == AS_G_TAP && pl_active()) {
            mixtape_open_player(); return;
        }
        if (as_touch_item(as_id("pp.net.cookie"), as_rect(593, 464, 280, 42), 0) == AS_G_TAP) {
            pp_mode = PP_COOKIE_HELP; as_input_consume(); return;
        }
        if (as_pressed(AS_BACK) || as_pressed(AS_TRIANGLE)) {
            if (pp_cloud_cat >= 0) { pp_cloud_cat = -1; pp_child_sel = pp_child_scroll = 0; as_input_consume(); }
            else { pp_mode = PP_HOME; as_input_consume(); }
        } else if (as_pressed(AS_SQUARE)) {
            pp_mode = PP_COOKIE_HELP; as_input_consume();
        } else if (st == 2) {
            if (tap_row >= 0) {
                if (pp_cloud_cat < 0) pp_cloud_root = tap_row;
                else if (tap_row != pp_cloud_cat) {
                    pp_cloud_root = tap_row; pp_cloud_cat = tap_row;
                    pp_child_sel = pp_child_scroll = 0; tap_child = -1;
                } else {
                    pp_cloud_cat = -1; pp_child_sel = pp_child_scroll = 0; tap_row = -1; tap_child = -1;
                }
            }
            if (pp_cloud_cat >= 0) {
                int nc = pp_cloud_count(pp_cloud_cat), vis = pp_cloud_drop_visible(pp_cloud_cat);
                if (nc > 0) {
                    if (as_nav(AS_UP) && pp_child_sel > 0) pp_child_sel--;
                    if (as_nav(AS_DOWN) && pp_child_sel < nc - 1) pp_child_sel++;
                    if (as_pressed(AS_L)) { pp_child_sel -= vis > 1 ? vis - 1 : 1; if (pp_child_sel < 0) pp_child_sel = 0; }
                    if (as_pressed(AS_R)) { pp_child_sel += vis > 1 ? vis - 1 : 1; if (pp_child_sel >= nc) pp_child_sel = nc - 1; }
                    if (tap_child >= 0) pp_child_sel = tap_child;
                    if (as_pressed(AS_CONFIRM) || tap_child >= 0) {
                        if (pp_cloud_cat == 2) {
                            int start = pp_child_sel;
                            if (ns_view_open(1, start) > 0) { pp_cloud_saved_child = start; pp_enter_online_flow(start); ns_queue_start_async(start); }
                        } else {
                            int pi = pp_cloud_cat == 0 ? ns_created_index(pp_child_sel) : ns_subscribed_index(pp_child_sel);
                            if (pi >= 0) { pp_cloud_saved_child = pp_child_sel; pp_sel = pp_scroll = 0; pp_cloud_pending_flow = true; pp_mode = PP_CLOUD; ns_playlist_open_async(pi); }
                        }
                    }
                }
            } else {
                if (as_nav(AS_UP)) pp_cloud_root = (pp_cloud_root + 2) % 3;
                if (as_nav(AS_DOWN)) pp_cloud_root = (pp_cloud_root + 1) % 3;
                if (as_pressed(AS_CONFIRM) || tap_row >= 0) {
                    if (tap_row == 2) {
                        /* Kept from v1.19: touching the "最近播放" row starts
                         * the newest recent track at once; ○ opens its list. */
                        if (ns_recent_count() > 0) {
                            int start = 0; ns_view_open(1, start); pp_enter_online_flow(start); ns_queue_start_async(start);
                        } else as_toast_show(AS_TOAST_INFO, "最近没有在线播放记录");
                    } else {
                        pp_cloud_cat = pp_cloud_root; pp_child_sel = pp_child_scroll = 0;
                    }
                }
            }
        } else if (st == 0) {
            ns_login_async();
        } else if (st == 3 && as_pressed(AS_CONFIRM)) {
            /* Always re-read cookie.txt and re-login from this menu, even if
             * the last error came from opening a playlist (g_retry_task == 2). */
            ns_login_async();
        }
    } else if (pp_mode == PP_LOCAL) {
        int tap_row = -1;
        for (int i = 0; i < 4; i++) {
            float y = 72.f + i * 61.2f;
            if (as_touch_item(as_idx(as_id("pp.local.row"), i), as_rect(8, y - 5.7f, 491, 51), 0) == AS_G_TAP) tap_row = i;
        }
        if (as_touch_item(as_id("pp.home.pane"), as_rect(504, 44, 456, 500), 0) == AS_G_TAP && pl_active()) {
            mixtape_open_player(); return;
        }
        if (as_pressed(AS_BACK) || as_pressed(AS_TRIANGLE)) { pp_mode = PP_HOME; as_input_consume(); }
        else if (as_pressed(AS_SQUARE)) mixtape_rescan();
        else {
            if (as_nav(AS_UP)) pp_local_sel = (pp_local_sel + 3) % 4;
            if (as_nav(AS_DOWN)) pp_local_sel = (pp_local_sel + 1) % 4;
            if (as_pressed(AS_CONFIRM) || tap_row >= 0) {
                int act = tap_row >= 0 ? tap_row : pp_local_sel;
                pp_local_sel = act;
                if (act == 0) pp_view_all();
                else if (act == 1) { pp_mode = PP_ARTISTS; pp_sel = pp_scroll = 0; }
                else if (act == 2) { pp_mode = PP_FOLDERS; pp_sel = pp_scroll = 0; }
                else pp_view_recent();
            }
        }
    } else if (pp_mode == PP_COOKIE_HELP) {
        if (as_pressed(AS_BACK) || as_pressed(AS_TRIANGLE) || as_pressed(AS_SQUARE)) {
            pp_mode = PP_NETEASE; as_input_consume();
        } else if (as_pressed(AS_CONFIRM)) {
            /* Re-read cookie.txt even when already connected, so a replaced
             * token takes effect without restarting PocketPod. */
            if (ns_status() != 1) ns_login_async();
            pp_mode = PP_NETEASE; as_input_consume();
        }
    } else if (pp_mode == PP_ARTISTS || pp_mode == PP_FOLDERS) {
        int n = pp_mode == PP_FOLDERS ? pp_ndirs : g_lib->nartists;
        if (n > 0) {
            if (as_nav(AS_UP)) pp_sel = (pp_sel + n - 1) % n;
            if (as_nav(AS_DOWN)) pp_sel = (pp_sel + 1) % n;
            if (as_pressed(AS_L)) pp_sel = (pp_sel - 10 + n) % n;
            if (as_pressed(AS_R)) pp_sel = (pp_sel + 10) % n;
            if (as_pressed(AS_CONFIRM)) {
                if (pp_mode == PP_FOLDERS) pp_view_folder(pp_sel); else pp_view_artist(pp_sel);
                return;
            }
        }
        if (as_pressed(AS_BACK) || as_pressed(AS_TRIANGLE)) pp_mode = PP_LOCAL;
    } else if (pp_mode == PP_CLOUD) {
        int st = ns_status();
        if (as_pressed(AS_BACK) || as_pressed(AS_TRIANGLE)) {
            if (st == 5) { ns_back_to_playlists(); pp_sel = pp_scroll = 0; pp_child_sel = pp_cloud_saved_child; pp_mode = PP_NETEASE; }
            else if (st == 2 && pp_cloud_cat >= 0) { pp_cloud_cat = -1; pp_child_sel = pp_child_scroll = 0; }
            else pp_mode = PP_NETEASE;
            as_input_consume();
        } else if (as_pressed(AS_CONFIRM) && st == 3) ns_retry_async();
        else if (st == 2 && pp_cloud_cat < 0) {
            if (as_nav(AS_UP) || as_pressed(AS_L)) pp_cloud_root = (pp_cloud_root + 2) % 3;
            if (as_nav(AS_DOWN) || as_pressed(AS_R)) pp_cloud_root = (pp_cloud_root + 1) % 3;
            if (as_pressed(AS_CONFIRM)) {
                pp_cloud_cat = pp_cloud_root; pp_child_sel = pp_child_scroll = 0;
            }
        } else if (st == 2) {
            int nc = pp_cloud_count(pp_cloud_cat), vis = pp_cloud_drop_visible(pp_cloud_cat);
            if (nc > 0) {
                if (as_nav(AS_UP) && pp_child_sel > 0) pp_child_sel--;
                if (as_nav(AS_DOWN) && pp_child_sel < nc - 1) pp_child_sel++;
                if (as_pressed(AS_L)) { pp_child_sel -= vis > 1 ? vis - 1 : 1; if (pp_child_sel < 0) pp_child_sel = 0; }
                if (as_pressed(AS_R)) { pp_child_sel += vis > 1 ? vis - 1 : 1; if (pp_child_sel >= nc) pp_child_sel = nc - 1; }
                if (as_pressed(AS_CONFIRM)) {
                    if (pp_cloud_cat == 2) {
                        int start = pp_child_sel;
                        if (ns_view_open(1, start) > 0) { pp_cloud_saved_child = start; pp_enter_online_flow(start); ns_queue_start_async(start); }
                    }
                    else {
                        int pi = pp_cloud_cat == 0 ? ns_created_index(pp_child_sel) : ns_subscribed_index(pp_child_sel);
                        if (pi >= 0) { pp_cloud_saved_child = pp_child_sel; pp_sel = pp_scroll = 0; pp_cloud_pending_flow = true; ns_playlist_open_async(pi); }
                    }
                }
            }
        } else if (st == 5) {
            int tn = ns_track_count();
            if (tn > 0) {
                if (as_nav(AS_UP)) pp_sel = (pp_sel + tn - 1) % tn;
                if (as_nav(AS_DOWN)) pp_sel = (pp_sel + 1) % tn;
                if (as_pressed(AS_L)) pp_sel = (pp_sel - 8 + tn) % tn;
                if (as_pressed(AS_R)) pp_sel = (pp_sel + 8) % tn;
                if (as_pressed(AS_CONFIRM) && (ns_play_state() == 0 || ns_play_state() == 3)) ns_track_prepare_async(pp_sel);
            }
        }
    } else if (pp_mode == PP_FLOW) {
        int fn = pp_flow_count();
        if (fn <= 0) { pp_mode = pp_flow_online ? PP_NETEASE : PP_LOCAL; return; }
        if (pp_flow_sel < 0) pp_flow_sel = 0;
        if (pp_flow_sel >= fn) pp_flow_sel = fn - 1;
        if (as_nav(AS_LEFT) || as_nav(AS_L)) { if (pp_flow_sel > 0) pp_flow_sel--; }
        if (as_nav(AS_RIGHT) || as_nav(AS_R)) { if (pp_flow_sel < fn - 1) pp_flow_sel++; }
        if (as_pressed(AS_CONFIRM)) {
            /* Commit exactly the cover currently in front, not a queued
             * target that is still sliding in.  This keeps artwork, metadata
             * and the downloaded first track consistent even with rapid skips. */
            int shown = pp_flow_pos_seen >= 0.f ? (int)roundf(pp_flow_pos_seen) : pp_flow_sel;
            if (shown < 0) shown = 0; if (shown >= fn) shown = fn - 1;
            if (pp_flow_online) {
                ns_queue_start_async(shown);
            } else {
                ns_queue_cancel();
                static const char *paths[PP_VIEW_MAX];
                for (int i = 0; i < pp_ntracks; i++) paths[i] = g_lib->tracks[pp_tracks[i]].path;
                pl_play(paths, pp_ntracks, shown, false);
                mixtape_open_player();
            }
            return;
        }
        if (as_pressed(AS_BACK) || as_pressed(AS_TRIANGLE)) {
            if (pp_flow_online) { pp_mode = PP_NETEASE; pp_child_sel = pp_cloud_saved_child; }
            else { pp_mode = pp_back_mode; pp_sel = pp_scroll = 0; }
        }
    }
    pp_bg();
    if (pp_mode == PP_HOME) pp_draw_home();
    else if (pp_mode == PP_NETEASE) pp_draw_netease_menu();
    else if (pp_mode == PP_LOCAL) pp_draw_local_menu();
    else if (pp_mode == PP_COOKIE_HELP) pp_draw_cookie_help();
    else if (pp_mode == PP_ARTISTS || pp_mode == PP_FOLDERS) pp_draw_list(pp_mode == PP_FOLDERS);
    else if (pp_mode == PP_CLOUD) pp_draw_cloud();
    else pp_draw_flow();
}

/* ------------------------------------------------------------------ */
/* LRC lyrics: sidecar <song>.lrc first, then the bundled known set.   */
/* ------------------------------------------------------------------ */
typedef struct { int ms; char text[256]; } PPLyric;
static PPLyric pp_lrc[160];
static int pp_nlrc;
static char pp_loaded_path[512];

static int pp_lrc_time(const char **pp, int *ms)
{
    const char *p = *pp; int mm = 0, ss = 0, frac = 0, base = 100, nd = 0;
    if (*p++ != '[') return 0;
    if (!isdigit((unsigned char)*p)) return 0;
    while (isdigit((unsigned char)*p)) { mm = mm * 10 + (*p++ - '0'); if (mm > 10000) return 0; }
    if (*p++ != ':') return 0;
    if (!isdigit((unsigned char)*p)) return 0;
    while (isdigit((unsigned char)*p)) { ss = ss * 10 + (*p++ - '0'); if (ss > 1000) return 0; }
    if (*p == '.' || *p == ':') {
        p++;
        while (isdigit((unsigned char)*p) && nd < 3) { frac += (*p++ - '0') * base; base /= 10; nd++; }
        while (isdigit((unsigned char)*p)) p++;
    }
    if (*p++ != ']') return 0;
    *ms = mm * 60000 + ss * 1000 + frac; *pp = p; return 1;
}

static void pp_lrc_add_line(char *line)
{
    char *p = line, *end; int times[32], nt = 0;
    while (*p == ' ' || *p == '\t') p++;
    while (nt < (int)AS_LEN(times)) {
        int ms; const char *q = p;
        if (!pp_lrc_time(&q, &ms)) break;
        times[nt++] = ms; p = (char *)q;
    }
    while (*p == ' ' || *p == '\t') p++;
    end = p + strlen(p);
    while (end > p && (end[-1] == '\r' || end[-1] == '\n' || end[-1] == ' ' || end[-1] == '\t')) *--end = 0;
    if (!*p) return;
    /* One .lrc line can carry several timestamps, e.g. a repeated chorus. */
    for (int i = 0; i < nt && pp_nlrc < (int)AS_LEN(pp_lrc); i++) {
        pp_lrc[pp_nlrc].ms = times[i];
        snprintf(pp_lrc[pp_nlrc].text, sizeof pp_lrc[pp_nlrc].text, "%s", p);
        pp_nlrc++;
    }
}

static void pp_lrc_parse(const char *raw)
{
    if (raw && !memcmp(raw, "\xEF\xBB\xBF", 3)) raw += 3;   /* UTF-8 BOM */
    char *copy = strdup(raw ? raw : ""), *line, *save = NULL;
    if (!copy) return;
    for (line = strtok_r(copy, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        /* Most .lrc files have one timestamp per line. */
        pp_lrc_add_line(line);
    }
    free(copy);
    /* stable insertion sort, enough for at most 160 lines */
    for (int i = 1; i < pp_nlrc; i++) {
        PPLyric v = pp_lrc[i]; int j = i - 1;
        while (j >= 0 && pp_lrc[j].ms > v.ms) { pp_lrc[j + 1] = pp_lrc[j]; j--; }
        pp_lrc[j + 1] = v;
    }
}

static void pp_load_lyrics(const char *path, const char *title)
{
    if (!path || !strcmp(path, pp_loaded_path)) return;
    snprintf(pp_loaded_path, sizeof pp_loaded_path, "%s", path);
    pp_nlrc = 0;
    char lrcpath[512], raw[12000];
    const char *dot = strrchr(path, '.'), *slash = strrchr(path, '/');
    if (dot && (!slash || dot > slash) && (size_t)(dot - path) + 5 < sizeof lrcpath) {
        memcpy(lrcpath, path, (size_t)(dot - path)); strcpy(lrcpath + (dot - path), ".lrc");
        FILE *f = fopen(lrcpath, "rb");
        if (f) {
            size_t n = fread(raw, 1, sizeof raw - 1, f); fclose(f); raw[n] = 0;
            pp_lrc_parse(raw);
        }
    }
    if (!pp_nlrc && title) {
        for (int i = 0; i < PP_KNOWN_LYRIC_COUNT; i++)
            if (!strcmp(g_known_lyrics[i].title, title)) { pp_lrc_parse(g_known_lyrics[i].lrc); break; }
    }
}

static void pp_volume(int delta)
{
    int v = aud_volume() + delta; if (v < 0) v = 0; if (v > 100) v = 100;
    aud_set_volume(v);
    char msg[48]; snprintf(msg, sizeof msg, "音量 %d%%", v);
    as_toast_show(AS_TOAST_INFO, msg);
}

/* ------------------------------------------------------------------ */
/* "下载到本地": copy a cached NetEase track into the user's music    */
/* folder (A.root) as artist/album/title.mp3, with cover/lyrics/meta  */
/* sidecars.  The cache file stays untouched for online playback.     */

typedef struct PPLocalSave {
    char src_mp3[512], src_lrc[512], src_art[560];
    char dst_mp3[MC_PATH], dst_lrc[MC_PATH], dst_meta[MC_PATH], dst_art[MC_PATH];
    char title[192], artist[160], album[192];
} PPLocalSave;

static SDL_atomic_t pp_save_state;   /* 0 idle, 1 saving, 2 done, 3 failed */

static bool pp_save_cache_audio(const char *path)
{
    return path && !strncmp(path, "ux0:/data/Vpod/cache/", 21) && !mc_strcasecmp(mc_ext(path), "mp3");
}

/* Replace path-hostile characters and cap a folder/file component.  UTF-8
 * continuation bytes are kept together when the cap cuts the text. */
static void pp_save_component(const char *src, char *out, size_t cap, const char *fallback)
{
    char tmp[256]; size_t j = 0;
    if (!src) src = "";
    for (const unsigned char *p = (const unsigned char *)src; *p && j + 1 < sizeof tmp; p++) {
        unsigned char c = *p;
        if (c < 0x20 || c == 0x7f) c = ' ';
        else if (strchr("/\\:*?\"<>|", (int)c)) c = ' ';
        if (c == ' ') { if (j && tmp[j - 1] != ' ') tmp[j++] = ' '; }
        else tmp[j++] = (char)c;
    }
    while (j && (tmp[j - 1] == ' ' || tmp[j - 1] == '.')) j--;
    tmp[j] = 0;
    if (!j || !strcmp(tmp, ".") || !strcmp(tmp, "..")) { snprintf(out, cap, "%s", fallback); return; }
    if (j >= cap) {
        j = cap - 1;
        while (j > 0 && ((unsigned char)tmp[j] & 0xC0) == 0x80) j--;
        tmp[j] = 0;
        while (j > 0 && tmp[j - 1] == ' ') tmp[--j] = 0;
    }
    snprintf(out, cap, "%s", j ? tmp : fallback);
}

static bool pp_save_copy(const char *src, const char *dst)
{
    char part[MC_PATH + 8];
    if (snprintf(part, sizeof part, "%s.part", dst) >= (int)sizeof part) return false;
    FILE *in = fopen(src, "rb"); if (!in) return false;
    FILE *out = fopen(part, "wb"); if (!out) { fclose(in); return false; }
    char buf[16 * 1024]; bool ok = true; size_t n;
    while ((n = fread(buf, 1, sizeof buf, in)) > 0) {
        if (fwrite(buf, 1, n, out) != n) { ok = false; break; }
    }
    if (ferror(in)) ok = false;
    if (fclose(out) != 0) ok = false;
    fclose(in);
    if (ok && rename(part, dst) != 0) ok = false;
    if (!ok) remove(part);
    return ok;
}

static void pp_save_meta_line(FILE *f, const char *s)
{
    if (s) { for (; *s; s++) fputc((*s == '\n' || *s == '\r') ? ' ' : *s, f); }
    fputc('\n', f);
}

static bool pp_save_write_meta(const char *dst, const PPLocalSave *j)
{
    char part[MC_PATH + 8];
    if (snprintf(part, sizeof part, "%s.part", dst) >= (int)sizeof part) return false;
    FILE *f = fopen(part, "wb"); if (!f) return false;
    pp_save_meta_line(f, j->title); pp_save_meta_line(f, j->artist); pp_save_meta_line(f, j->album);
    bool ok = fclose(f) == 0;
    if (ok && rename(part, dst) != 0) ok = false;
    if (!ok) remove(part);
    return ok;
}

static void pp_save_swap_ext(const char *src, char *dst, size_t cap, const char *ext)
{
    size_t len = strlen(src);
    if (len >= cap) { dst[0] = 0; return; }
    memcpy(dst, src, len + 1);
    char *dot = strrchr(dst, '.'), *slash = strrchr(dst, '/');
    if (dot && (!slash || dot > slash)) *dot = 0;
    size_t l = strlen(dst), e = strlen(ext);
    if (l + e >= cap) { dst[0] = 0; return; }
    memcpy(dst + l, ext, e + 1);
}

static int pp_save_worker(void *arg)
{
    PPLocalSave *j = arg;
    bool ok = pp_save_copy(j->src_mp3, j->dst_mp3);
    if (ok) {
        if (j->src_lrc[0]) pp_save_copy(j->src_lrc, j->dst_lrc);
        if (j->src_art[0]) pp_save_copy(j->src_art, j->dst_art);
        pp_save_write_meta(j->dst_meta, j);
        mixtape_log("Vpod: saved local copy %s", j->dst_mp3);
    } else {
        mixtape_log("Vpod: local save failed for cache song");
    }
    free(j);
    SDL_AtomicSet(&pp_save_state, ok ? 2 : 3);
    return 0;
}

static void pp_save_to_local(const NowInfo *n)
{
    if (!n || !pp_save_cache_audio(n->path)) return;
    if (SDL_AtomicGet(&pp_save_state) == 1) {
        as_toast_show(AS_TOAST_INFO, "正在保存上一首，请稍候");
        return;
    }
    char title[192], artist[160], album[192];
    if (!ns_online_metadata(n->path, title, sizeof title, artist, sizeof artist, album, sizeof album)) {
        snprintf(title, sizeof title, "%s", n->title);
        snprintf(artist, sizeof artist, "%s", n->artist);
        snprintf(album, sizeof album, "%s", n->album);
    }
    if (!title[0] || pp_numeric_title(title)) {
        as_toast_show(AS_TOAST_INFO, "歌曲信息还没读取完成，请稍后再试");
        return;
    }
    char td[120], ad[96], ald[96];
    pp_save_component(title, td, sizeof td, "未命名歌曲");
    pp_save_component(artist, ad, sizeof ad, "未知歌手");
    pp_save_component(album, ald, sizeof ald, "未知专辑");

    char dir[MC_PATH], path[MC_PATH];
    size_t root_len = strlen(A.root); while (root_len > 1 && A.root[root_len - 1] == '/') root_len--;
    int k = snprintf(dir, sizeof dir, "%.*s/%s/%s", (int)root_len, A.root, ad, ald);
    if (k < 0 || k >= (int)sizeof dir) {
        as_toast_show(AS_TOAST_ERROR, "音乐文件夹路径太长"); return;
    }
    if (!mc_mkdirs(dir)) {
        as_toast_show(AS_TOAST_ERROR, "无法创建本地音乐文件夹"); return;
    }
    k = snprintf(path, sizeof path, "%s/%s.mp3", dir, td);
    if (k < 0 || k >= (int)sizeof path) { as_toast_show(AS_TOAST_ERROR, "音乐文件夹路径太长"); return; }
    long long src_size = mc_file_size(n->path);
    if (mc_file_size(path) >= 0) {
        if (src_size > 0 && src_size == mc_file_size(path)) {
            as_toast_show(AS_TOAST_INFO, "本地音乐里已有这首歌");
            return;
        }
        int i;
        for (i = 2; i < 100; i++) {
            k = snprintf(path, sizeof path, "%s/%s (%d).mp3", dir, td, i);
            if (k < 0 || k >= (int)sizeof path) { as_toast_show(AS_TOAST_ERROR, "音乐文件夹路径太长"); return; }
            if (mc_file_size(path) < 0) break;
        }
        if (i >= 100) { as_toast_show(AS_TOAST_ERROR, "同名文件太多，换个歌名试试"); return; }
    }

    PPLocalSave *j = calloc(1, sizeof *j);
    if (!j) { as_toast_show(AS_TOAST_ERROR, "内存不足，无法保存"); return; }
    snprintf(j->src_mp3, sizeof j->src_mp3, "%s", n->path);
    pp_save_swap_ext(j->src_mp3, j->src_lrc, sizeof j->src_lrc, ".lrc");
    pp_save_swap_ext(j->src_mp3, j->src_art, sizeof j->src_art, "_s.jpg");
    if (mc_file_size(j->src_lrc) < 0) j->src_lrc[0] = 0;
    if (mc_file_size(j->src_art) < 0) j->src_art[0] = 0;
    snprintf(j->dst_mp3, sizeof j->dst_mp3, "%s", path);
    pp_save_swap_ext(j->dst_mp3, j->dst_lrc, sizeof j->dst_lrc, ".lrc");
    pp_save_swap_ext(j->dst_mp3, j->dst_meta, sizeof j->dst_meta, ".meta");
    pp_save_swap_ext(j->dst_mp3, j->dst_art, sizeof j->dst_art, ".jpg");
    snprintf(j->title, sizeof j->title, "%s", title);
    snprintf(j->artist, sizeof j->artist, "%s", artist);
    snprintf(j->album, sizeof j->album, "%s", album);

    as_toast_show(AS_TOAST_INFO, "正在保存到本地音乐…");
    SDL_AtomicSet(&pp_save_state, 1);
    SDL_Thread *th = SDL_CreateThreadWithStackSize(pp_save_worker, "vpod-local-save", 256 * 1024, j);
    if (!th) {
        SDL_AtomicSet(&pp_save_state, 0);
        free(j);
        as_toast_show(AS_TOAST_ERROR, "无法启动保存任务");
    } else SDL_DetachThread(th);
}

void pp_download_tick(void)
{
    int s = SDL_AtomicGet(&pp_save_state);
    if (s == 2) {
        SDL_AtomicSet(&pp_save_state, 0);
        as_toast_show(AS_TOAST_SUCCESS, "已下载到本地音乐");
        mixtape_rescan();
    } else if (s == 3) {
        SDL_AtomicSet(&pp_save_state, 0);
        as_toast_show(AS_TOAST_ERROR, "保存到本地音乐失败");
    }
}

void pp_now(void)
{
    (void)pp_poll_online_queue();
    if (!pl_active() && pl_count() == 0) { pop(); return; }
    const NowInfo *n = pl_now();
    if (!n) { pop(); return; }
    pp_refresh_online_nowinfo(n);
    bool can_save_local = pp_save_cache_audio(n->path);
    const char *show_title = n->title, *show_artist = n->artist, *show_album = n->album;
    if (pp_numeric_title(show_title)) { show_title = "正在读取歌曲信息…"; show_artist = ""; show_album = ""; }
    if (as_pressed(AS_BACK) || as_pressed(AS_TRIANGLE)) { pop(); return; }
    if (as_pressed(AS_CONFIRM)) pl_toggle();
    if (as_pressed(AS_SQUARE) && can_save_local) pp_save_to_local(n);
    if (as_nav(AS_L)) pl_prev();
    if (as_nav(AS_R)) pl_next();
    if (as_nav(AS_LEFT)) pl_seek(pl_pos() - 10.0);
    if (as_nav(AS_RIGHT)) pl_seek(pl_pos() + 10.0);
    if (as_nav(AS_UP)) pp_volume(1);
    if (as_nav(AS_DOWN)) pp_volume(-1);
    pp_load_lyrics(n->path, n->title);

    pp_bg_now();
    pp_header_ex("正在播放", true);
    AsArt art = { 0 };
    art.image = pp_now_art(n); art.title = show_title; art.meta = show_artist; art.mark = as_icon_music;
    /* Larger native-size cover (312px). */
    as_elevation_f(as_rect(32, 70, 312, 312), 24, 1.6f);
    as_art(as_rect(32, 70, 312, 312), 24, &art);
    bool playing = pl_playing();
    const float RX = 382.f, RW = 548.f, RC = RX + RW * 0.5f;
    /* Status is a small right-aligned label on the title row, leaving the
     * title + metadata + lyrics block vertically centred on the cover. */
    as_text(playing ? "播放中" : "已暂停", RX + RW, 72, 22, AS_W_SEMIBOLD, playing ? as_hex(0x2B64AF) : as_hex(0x676F77), AS_AL_RIGHT);
    as_text_fit(show_title, RX, 68, RW - 112, 40, AS_W_SEMIBOLD, as_hex(0x141619), AS_AL_LEFT);
    as_text_fit(show_artist, RX, 123, RW, 26, AS_W_MEDIUM, as_hex(0x48515B), AS_AL_LEFT);
    if (show_album[0]) as_text_fit(show_album, RX, 157, RW, 18, AS_W_MEDIUM, as_hex(0x676F77), AS_AL_LEFT);

    /* Controls now share the bottom console above the key hints. */
    as_fill(as_rect(32, 411, 896, 1), 0, as_hexa(0xBCC3CA, 0.88f));
    float pos = (float)pl_pos(), len = (float)pl_len();
    float np = as_seek(as_id("pp.seek"), as_rect(48, 422, 864, AS_U(3) + as_txt_h(AS_T_META)), pos, len, false);
    if (fabsf(np - pos) > 0.35f && len > 0) pl_seek(np);
    const float BCX = 480.f, BCY = 476.f;
    as_circle(BCX, BCY, 22, as_hex(0x3074DB));
    if (playing) {
        as_fill(as_rect(BCX - 10, BCY - 11, 6, 22), 2, PP_WHITE);
        as_fill(as_rect(BCX + 4, BCY - 11, 6, 22), 2, PP_WHITE);
    } else {
        as_tri(BCX - 9, BCY - 10, BCX - 9, BCY + 10, BCX + 11, BCY, PP_WHITE);
    }

    /* Freed upper-right area becomes a six-line lyric column.  The larger
     * cover stays left; title block is top-right; lyrics run down to the
     * bottom console. */
    as_fill(as_rect(RX, 188, RW, 1), 0, as_hexa(0xBCC3CA, 0.74f));
    int ci = -1;
    if (pp_nlrc > 0) {
        int ms = (int)(pos * 1000.f);
        for (int i = 0; i < pp_nlrc; i++) { if (pp_lrc[i].ms <= ms) ci = i; else break; }
        int start = ci < 0 ? 0 : ci - 2;
        if (start > pp_nlrc - 6) start = pp_nlrc - 6;
        if (start < 0) start = 0;
        for (int row = 0; row < 6; row++) {
            int j = start + row; if (j >= pp_nlrc) break;
            bool cur = j == ci;
            as_text_fit(pp_lrc[j].text, RC, 199.f + row * 29.f, RW, cur ? 26 : 21, cur ? AS_W_SEMIBOLD : AS_W_MEDIUM,
                        cur ? as_hex(0x1A4696) : as_hex(0x6F7780), AS_AL_CENTER);
        }
    } else {
        as_text("暂无歌词", RC, 212, 25, AS_W_SEMIBOLD, as_hex(0x6C767E), AS_AL_CENTER);
        as_text_fit("在歌曲旁放同名 .lrc 文件即可显示", RC, 246, RW, 17, AS_W_MEDIUM, as_hex(0x6F7982), AS_AL_CENTER);
    }
    const char *hint = playing ? "←→ 快退/快进   ↑↓ 音量   L/R 切歌   ○ 暂停   × 返回"
                               : "←→ 快退/快进   ↑↓ 音量   L/R 切歌   ○ 播放   × 返回";
    if (can_save_local) {
        char h[240];
        snprintf(h, sizeof h, "%s   □ %s", hint,
                 SDL_AtomicGet(&pp_save_state) == 1 ? "正在保存…" : "下载到本地");
        as_text(h, 480, 514, 18, AS_W_MEDIUM, as_hex(0x4C525A), AS_AL_CENTER);
    } else {
        as_text(hint, 480, 514, 18, AS_W_MEDIUM, as_hex(0x4C525A), AS_AL_CENTER);
    }
}
