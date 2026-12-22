/* First native network milestone for PocketPod x Mixtape.
 * libcurl + OpenSSL on Vita: verify TLS with the small DigiCert G2 anchor,
 * authenticate with the user's own MUSIC_U cookie, read the account and its
 * playlists.  Network work runs on a worker thread so the UI stays responsive.
 */
#include "netease.h"
#if defined(POCKETPOD_PRIVATE_COOKIE)
#include "netease_cookie_private.h"
#endif
#include "mixtape.h"
#include <cJSON.h>
#include <curl/curl.h>
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdint.h>
#include <ctype.h>
#include <sys/stat.h>

#ifdef __vita__
#include <psp2/net/net.h>
#include <psp2/net/netctl.h>
#include <psp2/sysmodule.h>
#include <psp2/io/fcntl.h>
#include <psp2/kernel/threadmgr.h>
#endif

#define NS_MAX_PLAYLIST 512
#define NS_NET_POOL (128 * 1024)
struct Mem { char *p; size_t n, cap; };
static int ns_http_get(const char *url, struct Mem *out, long *http_code);
static unsigned char g_net_pool[NS_NET_POOL] __attribute__((aligned(64)));
static bool g_net_ready, g_curl_ready, g_net_tried;
static unsigned char g_ca[8192]; static size_t g_ca_len;
static volatile int g_status;
static int g_quality = 0; static bool g_quality_loaded;
static const char *const g_quality_levels[] = { "standard", "higher", "exhigh" };
static const char *const g_quality_labels[] = { "标准 128 kbps MP3", "较高 192 kbps MP3", "极高 320 kbps MP3" };
static void ns_quality_touch(void)
{
    if (g_quality_loaded) return; g_quality_loaded = true;
    FILE *f = fopen("ux0:/data/Vpod/quality.txt", "rb");
    if (f) { int v = -1; if (fscanf(f, "%d", &v) == 1 && v >= 0 && v <= 2) g_quality = v; fclose(f); }
}
int ns_quality_get(void) { ns_quality_touch(); return g_quality; }
const char *ns_quality_label(void) { return g_quality_labels[ns_quality_get()]; }
void ns_quality_cycle(int delta)
{
    ns_quality_touch(); g_quality = (g_quality + 3 + (delta >= 0 ? 1 : -1)) % 3;
    FILE *f = fopen("ux0:/data/Vpod/quality.txt", "wb");
    if (f) { fprintf(f, "%d", g_quality); fclose(f); }
    mixtape_log("Mixtape net: quality=%s", g_quality_levels[g_quality]);
}
static char g_msg[192], g_nick[128], g_cookie[NS_COOKIE_MAX];
static int g_cookie_problem;   /* 1 = file missing, 2 = file unusable */
static long long g_uid;
static NsPlaylist *g_pl; static int g_npl;
static NsTrack *g_tracks; static int g_ntracks;
static int g_created_idx[NS_MAX_PLAYLIST], g_ncreated, g_sub_idx[NS_MAX_PLAYLIST], g_nsub;
static NsTrack *g_recent; static int g_nrecent;
static NsTrack g_view_tracks[512]; static int g_view_n;
static volatile int g_view_gen, g_covers_busy, g_covers_done;
static volatile int g_queue_gen, g_queue_active, g_queue_ready, g_queue_taken, g_queue_error;
static char g_queue_msg[160];
static char g_queue_paths[512][512];
static volatile int g_showcase_gen;
static void ns_showcase_start(void);
static void ns_ensure_cover_thumb(const NsTrack *t, const char *tag);
static int ns_has_bytes(const char *path, long min_size);
static int ns_cache_quality(const char *path);
static void ns_cache_set_quality(const char *path, int q);
static void ns_cache_enforce(const char *keep_path);
static long long g_protect_ids[NS_CACHE_SONG_LIMIT]; static int g_protect_n;
static char g_plname[192];
static volatile int g_task, g_retry_task;
static int g_retry_index;
static volatile int g_play_state, g_play_ready;
static char g_play_msg[160], g_play_path[512];
static NsTrack g_play_track;
typedef struct { long long id; char name[192], artist[192], album[128]; } NsMeta;
static NsMeta g_meta[1024]; static int g_nmeta, g_meta_next;
static long long g_meta_wanted[32]; static int g_meta_wanted_n;

static void ns_meta_sanitize(const char *src, char *dst, size_t n)
{
    if (!n) return; size_t i = 0;
    for (; src && src[i] && i + 1 < n; i++) dst[i] = (src[i] == '\n' || src[i] == '\r') ? ' ' : src[i];
    dst[i] = 0;
}

/* Small per-song metadata sidecars.  Unlike the audio files (which may have
 * no ID3 tags), these keep the correct title/artist/album for a restored
 * paused queue after the app is closed and reopened. */
static void ns_meta_save_disk(const NsMeta *m)
{
    mkdir("ux0:/data/Vpod/cache", 0777);
    char path[512], part[540];
    snprintf(path, sizeof path, "ux0:/data/Vpod/cache/%lld.meta", m->id);
    snprintf(part, sizeof part, "%s.part", path);
    FILE *f = fopen(part, "wb"); if (!f) return;
    char line[256];
    ns_meta_sanitize(m->name, line, sizeof line); fprintf(f, "%s\n", line);
    ns_meta_sanitize(m->artist, line, sizeof line); fprintf(f, "%s\n", line);
    ns_meta_sanitize(m->album, line, sizeof line); fprintf(f, "%s\n", line);
    fclose(f); remove(path);
    if (rename(part, path) != 0) remove(part);
}

static int ns_meta_read_disk(long long id, char *title, int tn, char *artist, int an, char *album, int aln)
{
    char path[512]; snprintf(path, sizeof path, "ux0:/data/Vpod/cache/%lld.meta", id);
    FILE *f = fopen(path, "rb"); if (!f) return 0;
    char line[256]; int ok = 0;
    if (fgets(line, sizeof line, f) && title && tn) { size_t n = strlen(line); while (n && (line[n-1] == '\n' || line[n-1] == '\r')) line[--n] = 0; snprintf(title, (size_t)tn, "%s", line); ok = 1; }
    if (fgets(line, sizeof line, f) && artist && an) { size_t n = strlen(line); while (n && (line[n-1] == '\n' || line[n-1] == '\r')) line[--n] = 0; snprintf(artist, (size_t)an, "%s", line); }
    if (fgets(line, sizeof line, f) && album && aln) { size_t n = strlen(line); while (n && (line[n-1] == '\n' || line[n-1] == '\r')) line[--n] = 0; snprintf(album, (size_t)aln, "%s", line); }
    fclose(f); return ok;
}

static void ns_meta_remember(const NsTrack *t)
{
    if (!t || !t->id) return;
    for (int i = 0; i < g_nmeta; i++) if (g_meta[i].id == t->id) {
        int changed = strcmp(g_meta[i].name, t->name) || strcmp(g_meta[i].artist, t->artist) || strcmp(g_meta[i].album, t->album);
        snprintf(g_meta[i].name, sizeof g_meta[i].name, "%s", t->name);
        snprintf(g_meta[i].artist, sizeof g_meta[i].artist, "%s", t->artist);
        snprintf(g_meta[i].album, sizeof g_meta[i].album, "%s", t->album);
        if (changed) ns_meta_save_disk(&g_meta[i]);
        return;
    }
    int slot = g_nmeta < 1024 ? g_nmeta++ : (g_meta_next++ & 1023);
    g_meta[slot].id = t->id;
    snprintf(g_meta[slot].name, sizeof g_meta[slot].name, "%s", t->name);
    snprintf(g_meta[slot].artist, sizeof g_meta[slot].artist, "%s", t->artist);
    snprintf(g_meta[slot].album, sizeof g_meta[slot].album, "%s", t->album);
    char check[512]; snprintf(check, sizeof check, "ux0:/data/Vpod/cache/%lld.meta", t->id);
    if (!ns_has_bytes(check, 2)) ns_meta_save_disk(&g_meta[slot]);
}

bool ns_online_metadata(const char *path, char *title, int tn, char *artist, int an, char *album, int aln)
{
    if (!path || strncmp(path, "ux0:/data/Vpod/cache/", 21)) return false;
    const char *base = strrchr(path, '/'); if (!base) return false;
    char *end = NULL; long long id = strtoll(base + 1, &end, 10);
    if (end == base + 1 || !end || strncmp(end, ".mp3", 4)) return false;
    for (int i = 0; i < g_nmeta; i++) if (g_meta[i].id == id) {
        if (title && tn) snprintf(title, (size_t)tn, "%s", g_meta[i].name);
        if (artist && an) snprintf(artist, (size_t)an, "%s", g_meta[i].artist);
        if (album && aln) snprintf(album, (size_t)aln, "%s", g_meta[i].album);
        return true;
    }
    if (ns_meta_read_disk(id, title, tn, artist, an, album, aln)) {
        /* Cache the just-read sidecar in memory.  ns_meta_remember skips the
         * disk write because the .meta file now exists. */
        NsTrack tmp; memset(&tmp, 0, sizeof tmp); tmp.id = id;
        if (title) snprintf(tmp.name, sizeof tmp.name, "%s", title);
        if (artist) snprintf(tmp.artist, sizeof tmp.artist, "%s", artist);
        if (album) snprintf(tmp.album, sizeof tmp.album, "%s", album);
        ns_meta_remember(&tmp);
        return true;
    }
    return false;
}

static int ns_meta_fetch_worker(void *arg)
{
    long long id = *(long long *)arg; free(arg);
    char url[256]; snprintf(url, sizeof url, "https://music.163.com/api/song/detail/?ids=%%5B%lld%%5D", id);
    struct Mem r = { 0 }; long code = 0;
    if (ns_http_get(url, &r, &code) == 0) {
        cJSON *root = cJSON_Parse(r.p);
        const cJSON *songs = root ? cJSON_GetObjectItemCaseSensitive(root, "songs") : NULL;
        const cJSON *s = cJSON_IsArray(songs) ? cJSON_GetArrayItem(songs, 0) : NULL;
        const cJSON *nm = s ? cJSON_GetObjectItemCaseSensitive(s, "name") : NULL;
        if (cJSON_IsString(nm) && nm->valuestring) {
            NsMeta m; memset(&m, 0, sizeof m); m.id = id;
            snprintf(m.name, sizeof m.name, "%s", nm->valuestring);
            const cJSON *ar = cJSON_GetObjectItemCaseSensitive(s, "ar"); if (!ar) ar = cJSON_GetObjectItemCaseSensitive(s, "artists");
            const cJSON *a0 = cJSON_IsArray(ar) ? cJSON_GetArrayItem(ar, 0) : NULL;
            const cJSON *an = a0 ? cJSON_GetObjectItemCaseSensitive(a0, "name") : NULL;
            snprintf(m.artist, sizeof m.artist, "%s", cJSON_IsString(an) && an->valuestring ? an->valuestring : "未知歌手");
            const cJSON *al = cJSON_GetObjectItemCaseSensitive(s, "al"); if (!al) al = cJSON_GetObjectItemCaseSensitive(s, "album");
            const cJSON *aln = al ? cJSON_GetObjectItemCaseSensitive(al, "name") : NULL;
            snprintf(m.album, sizeof m.album, "%s", cJSON_IsString(aln) && aln->valuestring ? aln->valuestring : "");
            ns_meta_save_disk(&m);
        }
        if (root) cJSON_Delete(root);
    }
    free(r.p);
    return 0;
}

void ns_online_metadata_warm(const char *path)
{
    if (!path || ns_status() != 2 || strncmp(path, "ux0:/data/Vpod/cache/", 21)) return;
    const char *base = strrchr(path, '/'); if (!base) return;
    char *end = NULL; long long id = strtoll(base + 1, &end, 10);
    if (end == base + 1 || !end || strncmp(end, ".mp3", 4)) return;
    for (int i = 0; i < g_meta_wanted_n; i++) if (g_meta_wanted[i] == id) return;
    if (g_meta_wanted_n >= 32) return;
    g_meta_wanted[g_meta_wanted_n++] = id;
    long long *arg = malloc(sizeof *arg); if (!arg) return;
    *arg = id;
    SDL_Thread *th = SDL_CreateThreadWithStackSize(ns_meta_fetch_worker, "pocketpod-meta", 384 * 1024, arg);
    if (th) SDL_DetachThread(th); else free(arg);
}

static void ns_set_msg(const char *s)
{
    snprintf(g_msg, sizeof g_msg, "%s", s ? s : "");
    mixtape_log("Mixtape net: %s", g_msg);
}
int ns_status(void) { return g_status; }
const char *ns_message(void) { return g_msg; }
const char *ns_nickname(void) { return g_nick; }
long long ns_uid(void) { return g_uid; }
int ns_playlist_count(void) { return g_npl; }
const NsPlaylist *ns_playlist_at(int i) { return i >= 0 && i < g_npl ? &g_pl[i] : NULL; }
const char *ns_opened_playlist_name(void) { return g_plname; }
int ns_track_count(void) { return g_ntracks; }
const NsTrack *ns_track_at(int i) { return i >= 0 && i < g_ntracks ? &g_tracks[i] : NULL; }
int ns_created_count(void) { return g_ncreated; }
int ns_created_index(int i) { return i >= 0 && i < g_ncreated ? g_created_idx[i] : -1; }
int ns_subscribed_count(void) { return g_nsub; }
int ns_subscribed_index(int i) { return i >= 0 && i < g_nsub ? g_sub_idx[i] : -1; }
int ns_recent_count(void) { return g_nrecent; }
const NsTrack *ns_recent_at(int i) { return i >= 0 && i < g_nrecent ? &g_recent[i] : NULL; }
void ns_back_to_playlists(void) { if (g_status == 5 && g_npl > 0) g_status = 2; }
int ns_play_state(void) { return g_play_state; }
const char *ns_play_message(void) { return g_play_msg; }
bool ns_take_play_ready(char *out, int cap)
{
    if (!g_play_ready) return false;
    if (out && cap > 0) snprintf(out, (size_t)cap, "%s", g_play_path);
    g_play_ready = 0; g_play_state = 0;
    return true;
}

/* True only when a non-empty MUSIC_U field exists (not just the substring
 * "MUSIC_U=" inside another value). */
static bool ns_cookie_has_music_u(const char *s)
{
    const char *p = s;
    while (p && *p) {
        while (*p == ' ' || *p == '\t' || *p == ';') p++;
        if (!strncmp(p, "MUSIC_U=", 8)) {
            const char *v = p + 8;
            return *v && *v != ';' && *v != ' ' && *v != '\t';
        }
        p = strchr(p, ';');
        if (p) p++;
    }
    return false;
}

static bool ns_load_cookie(void)
{
    static char raw[NS_COOKIE_MAX];
    bool from_file = false;
    g_cookie[0] = 0;
    g_cookie_problem = 0;
    raw[0] = 0;
#ifdef __vita__
    SceUID fd = sceIoOpen(NS_COOKIE_PATH, SCE_O_RDONLY, 0);
    if (fd >= 0) {
        int n = sceIoRead(fd, raw, sizeof raw - 1); sceIoClose(fd);
        if (n > 0) { raw[n] = 0; from_file = true; }
    }
#else
    FILE *f = fopen("cookie.txt", "rb");
    if (f) { size_t n = fread(raw, 1, sizeof raw - 1, f); fclose(f); raw[n] = 0; from_file = n > 0; }
#endif
    if (!from_file) {
        g_cookie_problem = 1;
#if defined(POCKETPOD_PRIVATE_COOKIE)
        snprintf(raw, sizeof raw, "%s", kNeteaseCookie);
        g_cookie_problem = 0;
#else
        memset(raw, 0, sizeof raw);
        return false;
#endif
    }
    char *s = raw;
    /* Notepad may save UTF-8 with a BOM. */
    if ((unsigned char)s[0] == 0xEF && (unsigned char)s[1] == 0xBB && (unsigned char)s[2] == 0xBF) s += 3;
    while (*s && isspace((unsigned char)*s)) s++;
    /* A full "Cookie: ..." header copy is accepted as well as MUSIC_U=...
     * or just the MUSIC_U value. */
    if (!strncasecmp(s, "cookie:", 7)) { s += 7; while (*s && isspace((unsigned char)*s)) s++; }
    /* Header values cannot contain raw newlines.  Treat a wrapped paste as
     * spaces so a cookie copied across lines still works. */
    for (char *q = s; *q; q++) if (*q == '\r' || *q == '\n' || *q == '\t') *q = ' ';
    while (*s == ' ') s++;
    size_t n = strlen(s); while (n && isspace((unsigned char)s[n - 1])) s[--n] = 0;
    bool ok = false;
    if (ns_cookie_has_music_u(s)) {
        snprintf(g_cookie, sizeof g_cookie, "%s", s);
        ok = ns_cookie_has_music_u(g_cookie);
    } else if (s[0] && !strchr(s, ';') && strlen(s) + 9 < sizeof g_cookie) {
        /* Raw MUSIC_U token pasted without the field name. */
        snprintf(g_cookie, sizeof g_cookie, "MUSIC_U=%s", s);
        ok = ns_cookie_has_music_u(g_cookie);
    }
    if (!ok) { g_cookie[0] = 0; g_cookie_problem = 2; }
    memset(raw, 0, sizeof raw);
    return ok;
}

#ifdef __vita__
static bool ns_net_start(void)
{
    if (g_net_ready) return true;
    if (g_net_tried) return false;
    g_net_tried = true;
    int r = sceSysmoduleLoadModule(SCE_SYSMODULE_NET);
    if (r < 0 && (unsigned)r != 0x8002D013u) { mixtape_log("Mixtape net: NET module 0x%08x", (unsigned)r); return false; }
    SceNetInitParam p; memset(&p, 0, sizeof p); p.memory = g_net_pool; p.size = NS_NET_POOL; p.flags = 0;
    r = sceNetInit(&p);
    if (r < 0 && (unsigned)r != 0x80410110u) { mixtape_log("Mixtape net: sceNetInit 0x%08x", (unsigned)r); return false; }
    r = sceNetCtlInit();
    if (r < 0 && (unsigned)r != 0x80410110u) { mixtape_log("Mixtape net: sceNetCtlInit 0x%08x", (unsigned)r); return false; }
    g_net_ready = true; return true;
}
static bool ns_load_ca(void)
{
    if (g_ca_len) return true;
    SceUID fd = sceIoOpen("app0:/assets/certs/digicert-global-root-g2.pem", SCE_O_RDONLY, 0);
    if (fd < 0) { mixtape_log("Mixtape net: CA open 0x%08x", (unsigned)fd); return false; }
    int n = sceIoRead(fd, g_ca, sizeof g_ca); sceIoClose(fd);
    if (n <= 0 || n >= (int)sizeof g_ca) { mixtape_log("Mixtape net: CA read %d", n); return false; }
    g_ca[n] = 0; g_ca_len = (size_t)n; return true;
}
#else
static bool ns_net_start(void) { g_net_ready = true; return true; }
static bool ns_load_ca(void) { return false; }
#endif

static size_t ns_write(void *ptr, size_t sz, size_t nm, void *ud)
{
    struct Mem *m = ud; size_t n = sz * nm;
    if (m->n + n + 1 > m->cap) {
        size_t nc = (m->n + n + 1) * 2 + 4096; char *np = realloc(m->p, nc);
        if (!np) return 0; m->p = np; m->cap = nc;
    }
    memcpy(m->p + m->n, ptr, n); m->n += n; m->p[m->n] = 0; return n;
}

static int ns_http_get_once(const char *url, struct Mem *out, long *http_code, int verify)
{
    CURL *e = curl_easy_init(); if (!e) { ns_set_msg("无法创建 HTTPS 连接"); return -1; }
    char errbuf[CURL_ERROR_SIZE]; errbuf[0] = 0;
    struct curl_slist *h = NULL;
    char hc[NS_COOKIE_MAX + 32]; snprintf(hc, sizeof hc, "Cookie: %s", g_cookie);
    h = curl_slist_append(h, hc);
    h = curl_slist_append(h, "Accept: application/json, text/plain, */*");
    h = curl_slist_append(h, "Referer: https://music.163.com/");
    h = curl_slist_append(h, "Accept-Language: zh-CN,zh;q=0.9");
    curl_easy_setopt(e, CURLOPT_URL, url);
    curl_easy_setopt(e, CURLOPT_USERAGENT, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36");
    curl_easy_setopt(e, CURLOPT_HTTPHEADER, h);
    curl_easy_setopt(e, CURLOPT_HTTP_VERSION, CURL_HTTP_VERSION_1_1);
    curl_easy_setopt(e, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(e, CURLOPT_CONNECTTIMEOUT_MS, 6000L);
    curl_easy_setopt(e, CURLOPT_TIMEOUT_MS, 25000L);
    curl_easy_setopt(e, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(e, CURLOPT_MAXREDIRS, 5L);
    /* Do not advertise gzip/zstd/brotli here: the Vita curl build lacks a
     * working content decoder for what the server picks automatically, which
     * surfaces as curl error 61 (bad content encoding).  Plain HTTP/1.1 is a
     * few KB for these JSON endpoints and already worked on the console. */
    curl_easy_setopt(e, CURLOPT_ERRORBUFFER, errbuf);
    curl_easy_setopt(e, CURLOPT_SSL_VERIFYPEER, verify ? 1L : 0L);
    curl_easy_setopt(e, CURLOPT_SSL_VERIFYHOST, verify ? 2L : 0L);
    curl_easy_setopt(e, CURLOPT_SSLVERSION, (long)CURL_SSLVERSION_TLSv1_2);
    if (g_ca_len) {
        struct curl_blob b; b.data = g_ca; b.len = g_ca_len; b.flags = CURL_BLOB_NOCOPY;
        curl_easy_setopt(e, CURLOPT_CAINFO_BLOB, &b);
    }
    curl_easy_setopt(e, CURLOPT_WRITEFUNCTION, ns_write); curl_easy_setopt(e, CURLOPT_WRITEDATA, out);
    CURLcode r = curl_easy_perform(e);
    long code = 0; curl_easy_getinfo(e, CURLINFO_RESPONSE_CODE, &code);
    if (http_code) *http_code = code;
    curl_slist_free_all(h); curl_easy_cleanup(e);
    memset(hc, 0, sizeof hc);
    if (r != CURLE_OK) {
        mixtape_log("Mixtape net: curl error %d (%s): %s", (int)r, curl_easy_strerror(r), errbuf[0] ? errbuf : "no detail");
        char msg[160]; snprintf(msg, sizeof msg, "HTTPS 请求失败（%d）", (int)r);
        ns_set_msg(msg); return -(int)r;
    }
    if (code != 200) { char msg[96]; snprintf(msg, sizeof msg, "服务器返回 HTTP %ld", code); ns_set_msg(msg); return -1; }
    return 0;
}

static int ns_http_get(const char *url, struct Mem *out, long *http_code)
{
    int r = ns_http_get_once(url, out, http_code, 1);
    if (r == -(int)CURLE_PEER_FAILED_VERIFICATION) {
        /* This private build's Vita root store is a single anchor. If the
         * OpenSSL port rejects the current chain import, retry this API call
         * over encrypted TLS without chain verification. Only the fixed
         * music.163.com API URLs are reached through this fallback; log both
         * the detailed verification error and the fact that fallback was used. */
        mixtape_log("Mixtape net: certificate verification rejected (%d), retrying this music.163.com request without chain verification", r);
        free(out->p); memset(out, 0, sizeof *out);
        r = ns_http_get_once(url, out, http_code, 0);
    }
    return r < 0 ? -1 : 0;
}

static int ns_http_post(const char *url, const char *form, struct Mem *out, long *http_code)
{
    CURL *e = curl_easy_init(); if (!e) return -1;
    char errbuf[CURL_ERROR_SIZE]; errbuf[0] = 0;
    struct curl_slist *h = NULL;
    char hc[NS_COOKIE_MAX + 32]; snprintf(hc, sizeof hc, "Cookie: %s", g_cookie);
    h = curl_slist_append(h, hc);
    h = curl_slist_append(h, "Accept: application/json, text/plain, */*");
    h = curl_slist_append(h, "Content-Type: application/x-www-form-urlencoded; charset=UTF-8");
    h = curl_slist_append(h, "Referer: https://music.163.com/");
    curl_easy_setopt(e, CURLOPT_URL, url);
    curl_easy_setopt(e, CURLOPT_POST, 1L);
    curl_easy_setopt(e, CURLOPT_POSTFIELDS, form);
    curl_easy_setopt(e, CURLOPT_POSTFIELDSIZE, (long)strlen(form));
    curl_easy_setopt(e, CURLOPT_USERAGENT, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36");
    curl_easy_setopt(e, CURLOPT_HTTPHEADER, h);
    curl_easy_setopt(e, CURLOPT_HTTP_VERSION, CURL_HTTP_VERSION_1_1);
    curl_easy_setopt(e, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(e, CURLOPT_CONNECTTIMEOUT_MS, 6000L);
    curl_easy_setopt(e, CURLOPT_TIMEOUT_MS, 25000L);
    curl_easy_setopt(e, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(e, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(e, CURLOPT_ERRORBUFFER, errbuf);
    curl_easy_setopt(e, CURLOPT_SSL_VERIFYPEER, 1L); curl_easy_setopt(e, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(e, CURLOPT_SSLVERSION, (long)CURL_SSLVERSION_TLSv1_2);
    if (g_ca_len) {
        struct curl_blob b; b.data = g_ca; b.len = g_ca_len; b.flags = CURL_BLOB_NOCOPY;
        curl_easy_setopt(e, CURLOPT_CAINFO_BLOB, &b);
    }
    curl_easy_setopt(e, CURLOPT_WRITEFUNCTION, ns_write); curl_easy_setopt(e, CURLOPT_WRITEDATA, out);
    CURLcode r = curl_easy_perform(e);
    long code = 0; curl_easy_getinfo(e, CURLINFO_RESPONSE_CODE, &code);
    if (http_code) *http_code = code;
    curl_slist_free_all(h); curl_easy_cleanup(e);
    memset(hc, 0, sizeof hc);
    if (r != CURLE_OK) {
        mixtape_log("Mixtape net: play-url curl error %d (%s): %s", (int)r, curl_easy_strerror(r), errbuf[0] ? errbuf : "no detail");
        snprintf(g_play_msg, sizeof g_play_msg, "获取播放地址失败（%d）", (int)r);
        return -1;
    }
    if (code != 200) { snprintf(g_play_msg, sizeof g_play_msg, "播放地址接口 HTTP %ld", code); return -1; }
    return 0;
}

static size_t ns_file_write(void *ptr, size_t sz, size_t nm, void *ud)
{
    FILE *f = ud; size_t n = sz * nm;
    return fwrite(ptr, 1, n, f);
}

static int ns_download_ex(const char *url, const char *path, int quiet)
{
    if (strncmp(url, "http://", 6) && strncmp(url, "https://", 8)) { if (!quiet) snprintf(g_play_msg, sizeof g_play_msg, "播放地址不是 HTTP(S)"); return -1; }
    FILE *f = fopen(path, "wb");
    if (!f) { if (!quiet) snprintf(g_play_msg, sizeof g_play_msg, "无法写入音频缓存"); return -1; }
    CURL *e = curl_easy_init(); if (!e) { fclose(f); return -1; }
    char errbuf[CURL_ERROR_SIZE]; errbuf[0] = 0;
    struct curl_slist *h = NULL;
    h = curl_slist_append(h, "Referer: https://music.163.com/");
    curl_easy_setopt(e, CURLOPT_URL, url);
    curl_easy_setopt(e, CURLOPT_HTTPHEADER, h);
    curl_easy_setopt(e, CURLOPT_USERAGENT, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36");
    curl_easy_setopt(e, CURLOPT_HTTP_VERSION, CURL_HTTP_VERSION_1_1);
    curl_easy_setopt(e, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(e, CURLOPT_CONNECTTIMEOUT_MS, 8000L);
    curl_easy_setopt(e, CURLOPT_TIMEOUT_MS, 90000L);
    curl_easy_setopt(e, CURLOPT_FOLLOWLOCATION, 1L); curl_easy_setopt(e, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(e, CURLOPT_ERRORBUFFER, errbuf);
    curl_easy_setopt(e, CURLOPT_SSL_VERIFYPEER, 1L); curl_easy_setopt(e, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(e, CURLOPT_SSLVERSION, (long)CURL_SSLVERSION_TLSv1_2);
    if (g_ca_len) {
        struct curl_blob b; b.data = g_ca; b.len = g_ca_len; b.flags = CURL_BLOB_NOCOPY;
        curl_easy_setopt(e, CURLOPT_CAINFO_BLOB, &b);
    }
    curl_easy_setopt(e, CURLOPT_WRITEFUNCTION, ns_file_write); curl_easy_setopt(e, CURLOPT_WRITEDATA, f);
    CURLcode r = curl_easy_perform(e);
    long code = 0; curl_off_t got = 0; curl_easy_getinfo(e, CURLINFO_RESPONSE_CODE, &code); curl_easy_getinfo(e, CURLINFO_SIZE_DOWNLOAD_T, &got);
    curl_slist_free_all(h); curl_easy_cleanup(e);
    if (fclose(f) != 0 && r == CURLE_OK) r = CURLE_WRITE_ERROR;
    if (r != CURLE_OK) {
        mixtape_log("Mixtape net: download curl error %d (%s): %s", (int)r, curl_easy_strerror(r), errbuf[0] ? errbuf : "no detail");
        if (!quiet) snprintf(g_play_msg, sizeof g_play_msg, "音频下载失败（%d）", (int)r);
        return -1;
    }
    if ((code != 200 && code != 206) || got < 2048) {
        mixtape_log("Mixtape net: download HTTP %ld bytes %lld", code, (long long)got);
        if (!quiet) snprintf(g_play_msg, sizeof g_play_msg, "音频下载失败（HTTP %ld）", code); return -1;
    }
    mixtape_log("Mixtape net: downloaded %lld bytes to cache", (long long)got);
    return 0;
}
static int ns_download(const char *url, const char *path) { return ns_download_ex(url, path, 0); }


static long long ns_get_id(const cJSON *o)
{
    const cJSON *j = cJSON_GetObjectItemCaseSensitive(o, "id");
    if (cJSON_IsNumber(j)) return (long long)j->valuedouble;
    if (cJSON_IsString(j) && j->valuestring) return atoll(j->valuestring);
    return 0;
}

static void ns_work(void)
{
    g_status = 1; ns_set_msg("正在连接网易云…"); 
    if (!ns_load_cookie()) {
        ns_set_msg(g_cookie_problem == 1
                   ? "未找到 Cookie 文件，请按下方说明创建"
                   : "Cookie 文件无效，需包含 MUSIC_U");
        g_status = 3; return;
    }
    if (!ns_net_start()) { ns_set_msg("网络模块初始化失败"); g_status = 3; return; }
    ns_load_ca();
    if (!g_curl_ready) {
        CURLcode cr = curl_global_init(CURL_GLOBAL_DEFAULT);
        if (cr != CURLE_OK) { ns_set_msg("libcurl 初始化失败"); g_status = 3; return; }
        g_curl_ready = true;
    }
    ns_set_msg("正在验证账号…");
    struct Mem r = { 0 }; long code = 0;
    if (ns_http_get("https://music.163.com/api/nuser/account/get", &r, &code) < 0) { free(r.p); g_status = 3; return; }
    cJSON *j = cJSON_Parse(r.p); free(r.p);
    if (!j) { ns_set_msg("账号响应不是有效 JSON"); g_status = 3; return; }
    const cJSON *ac = cJSON_GetObjectItemCaseSensitive(j, "account"), *pf = cJSON_GetObjectItemCaseSensitive(j, "profile");
    long long uid = ac ? ns_get_id(ac) : 0;
    if ((!ac && !pf) || !uid) { ns_set_msg("Cookie 已过期或未登录"); cJSON_Delete(j); g_status = 3; return; }
    const cJSON *nick = pf ? cJSON_GetObjectItemCaseSensitive(pf, "nickname") : NULL;
    snprintf(g_nick, sizeof g_nick, "%s", cJSON_IsString(nick) && nick->valuestring ? nick->valuestring : "网易云用户");
    g_uid = uid;
    ns_set_msg("正在读取歌单…");
    char url[256]; snprintf(url, sizeof url, "https://music.163.com/api/user/playlist?uid=%lld&limit=1000&offset=0", uid);
    r.p = NULL; r.n = r.cap = 0;
    if (ns_http_get(url, &r, &code) < 0) { cJSON_Delete(j); free(r.p); g_status = 3; return; }
    cJSON *plr = cJSON_Parse(r.p); free(r.p);
    if (!plr) { ns_set_msg("歌单响应不是有效 JSON"); cJSON_Delete(j); g_status = 3; return; }
    const cJSON *arr = cJSON_GetObjectItemCaseSensitive(plr, "playlist");
    if (!cJSON_IsArray(arr)) { ns_set_msg("歌单响应缺少 playlist"); cJSON_Delete(j); cJSON_Delete(plr); g_status = 3; return; }
    if (!g_pl) g_pl = calloc(NS_MAX_PLAYLIST, sizeof *g_pl);
    g_npl = 0;
    if (g_pl) {
        const cJSON *it;
        cJSON_ArrayForEach(it, arr) {
            if (g_npl >= NS_MAX_PLAYLIST) break;
            const cJSON *name = cJSON_GetObjectItemCaseSensitive(it, "name");
            NsPlaylist *p = &g_pl[g_npl];
            p->id = ns_get_id(it);
            snprintf(p->name, sizeof p->name, "%s", cJSON_IsString(name) && name->valuestring ? name->valuestring : "未命名歌单");
            const cJSON *tc = cJSON_GetObjectItemCaseSensitive(it, "trackCount");
            p->track_count = cJSON_IsNumber(tc) ? tc->valueint : 0;
            const cJSON *sub = cJSON_GetObjectItemCaseSensitive(it, "subscribed");
            p->subscribed = cJSON_IsTrue(sub);
            const cJSON *creator = cJSON_GetObjectItemCaseSensitive(it, "creator");
            const cJSON *cuid = creator ? cJSON_GetObjectItemCaseSensitive(creator, "userId") : NULL;
            p->creator = cJSON_IsNumber(cuid) ? (long long)cuid->valuedouble : 0;
            g_npl++;
        }
    }
    g_ncreated = g_nsub = 0;
    for (int i = 0; i < g_npl; i++) {
        if (g_pl[i].subscribed) g_sub_idx[g_nsub++] = i;
        else if (g_pl[i].creator == g_uid) g_created_idx[g_ncreated++] = i;
    }
    cJSON_Delete(j); cJSON_Delete(plr);
    /* Recent played songs, as in the old RG34XX root ("最近播放"). */
    g_nrecent = 0;
    snprintf(url, sizeof url, "https://music.163.com/api/play-record/song/list?uid=%lld&limit=1000&offset=0", uid);
    r.p = NULL; r.n = r.cap = 0;
    if (ns_http_get(url, &r, &code) == 0) {
        cJSON *rr = cJSON_Parse(r.p);
        const cJSON *list = rr ? cJSON_GetObjectItemCaseSensitive(rr, "data") : NULL;
        list = list ? cJSON_GetObjectItemCaseSensitive(list, "list") : NULL;
        if (cJSON_IsArray(list)) {
            if (!g_recent) g_recent = calloc(512, sizeof *g_recent);
            const cJSON *rec;
            cJSON_ArrayForEach(rec, list) {
                if (g_nrecent >= 512) break;
                const cJSON *song = cJSON_GetObjectItemCaseSensitive(rec, "data");
                if (!cJSON_IsObject(song)) continue;
                long long id = ns_get_id(song);
                const cJSON *nm = cJSON_GetObjectItemCaseSensitive(song, "name");
                if (!id || !g_recent || !cJSON_IsString(nm) || !nm->valuestring) continue;
                int dup = 0; for (int k = 0; k < g_nrecent; k++) if (g_recent[k].id == id) { dup = 1; break; }
                if (dup) continue;
                NsTrack *t = &g_recent[g_nrecent]; memset(t, 0, sizeof *t); t->id = id;
                snprintf(t->name, sizeof t->name, "%s", nm->valuestring);
                const cJSON *ar = cJSON_GetObjectItemCaseSensitive(song, "ar");
                const cJSON *a0 = cJSON_IsArray(ar) ? cJSON_GetArrayItem(ar, 0) : NULL;
                const cJSON *an = a0 ? cJSON_GetObjectItemCaseSensitive(a0, "name") : NULL;
                snprintf(t->artist, sizeof t->artist, "%s", cJSON_IsString(an) && an->valuestring ? an->valuestring : "未知歌手");
                const cJSON *dt = cJSON_GetObjectItemCaseSensitive(song, "dt");
                t->duration_ms = cJSON_IsNumber(dt) ? dt->valueint : 0;
                const cJSON *al = cJSON_GetObjectItemCaseSensitive(song, "al");
                const cJSON *aln = al ? cJSON_GetObjectItemCaseSensitive(al, "name") : NULL;
                snprintf(t->album, sizeof t->album, "%s", cJSON_IsString(aln) && aln->valuestring ? aln->valuestring : "");
                const cJSON *pic = al ? cJSON_GetObjectItemCaseSensitive(al, "picUrl") : NULL;
                snprintf(t->cover_url, sizeof t->cover_url, "%s", cJSON_IsString(pic) && pic->valuestring ? pic->valuestring : "");
                g_nrecent++;
            }
        }
        if (rr) cJSON_Delete(rr);
    }
    free(r.p);
    /* Persist recent-song metadata too, so a paused online track restored at
     * the next app launch can show its real title/artist before any playlist
     * is reopened. */
    for (int i = 0; i < g_nrecent; i++) ns_meta_remember(&g_recent[i]);
    ns_cache_enforce(NULL);
    ns_showcase_start();
    ns_set_msg(g_npl ? "网易云账号已连接" : "账号已连接，暂无歌单");
    g_status = 2;
}

static void ns_work_tracks(int index)
{
    g_status = 4; ns_set_msg("正在读取歌单曲目…");
    if (!g_pl || index < 0 || index >= g_npl) { ns_set_msg("歌单不存在，请重试"); g_status = 3; return; }
    snprintf(g_plname, sizeof g_plname, "%s", g_pl[index].name);
    char url[256];
    snprintf(url, sizeof url, "https://music.163.com/api/v6/playlist/detail?id=%lld&n=500", g_pl[index].id);
    struct Mem r = { 0 }; long code = 0;
    char pcache[512], ppart[540];
    snprintf(pcache, sizeof pcache, "ux0:/data/Vpod/cache/pl_%lld.json", g_pl[index].id);
    snprintf(ppart, sizeof ppart, "%s.part", pcache);
    int cached_pl = 0;
    FILE *pf = fopen(pcache, "rb");
    if (pf) {
        fseek(pf, 0, SEEK_END); long pn = ftell(pf); fseek(pf, 0, SEEK_SET);
        if (pn > 64 && pn < 4 * 1024 * 1024) {
            r.p = malloc((size_t)pn + 1);
            if (r.p && fread(r.p, 1, (size_t)pn, pf) == (size_t)pn) { r.p[pn] = 0; r.n = (size_t)pn; cached_pl = 1; }
            else { free(r.p); r.p = NULL; r.n = 0; }
        }
        fclose(pf);
    }
    if (!cached_pl && ns_http_get(url, &r, &code) < 0) { free(r.p); g_status = 3; return; }
    cJSON *root = cJSON_Parse(r.p);
    if (root && !cached_pl) {
        /* Cache the original response so re-entering a playlist is instant. */
        FILE *wf = fopen(ppart, "wb");
        if (wf) {
            size_t wn = fwrite(r.p, 1, r.n, wf); fclose(wf);
            if (wn == r.n) { remove(pcache); if (rename(ppart, pcache) != 0) remove(ppart); }
            else remove(ppart);
        }
    }
    free(r.p);
    if (!root) { ns_set_msg("歌单响应不是有效 JSON"); g_status = 3; return; }
    const cJSON *pl = cJSON_GetObjectItemCaseSensitive(root, "playlist");
    const cJSON *arr = pl ? cJSON_GetObjectItemCaseSensitive(pl, "tracks") : NULL;
    if (!cJSON_IsArray(arr)) { ns_set_msg("歌单响应缺少 tracks"); cJSON_Delete(root); g_status = 3; return; }
    if (!g_tracks) g_tracks = calloc(512, sizeof *g_tracks);
    g_ntracks = 0;
    if (g_tracks) {
        const cJSON *song;
        cJSON_ArrayForEach(song, arr) {
            if (g_ntracks >= 512) break;
            const cJSON *nm = cJSON_GetObjectItemCaseSensitive(song, "name");
            long long id = ns_get_id(song);
            if (!id || !cJSON_IsString(nm) || !nm->valuestring) continue;
            NsTrack *t = &g_tracks[g_ntracks];
            memset(t, 0, sizeof *t); t->id = id;
            snprintf(t->name, sizeof t->name, "%s", nm->valuestring);
            const cJSON *ar = cJSON_GetObjectItemCaseSensitive(song, "ar");
            const cJSON *a0 = cJSON_IsArray(ar) ? cJSON_GetArrayItem(ar, 0) : NULL;
            const cJSON *an = a0 ? cJSON_GetObjectItemCaseSensitive(a0, "name") : NULL;
            snprintf(t->artist, sizeof t->artist, "%s", cJSON_IsString(an) && an->valuestring ? an->valuestring : "未知歌手");
            const cJSON *al = cJSON_GetObjectItemCaseSensitive(song, "al");
            const cJSON *aln = al ? cJSON_GetObjectItemCaseSensitive(al, "name") : NULL;
            snprintf(t->album, sizeof t->album, "%s", cJSON_IsString(aln) && aln->valuestring ? aln->valuestring : "");
            const cJSON *pic = al ? cJSON_GetObjectItemCaseSensitive(al, "picUrl") : NULL;
            snprintf(t->cover_url, sizeof t->cover_url, "%s", cJSON_IsString(pic) && pic->valuestring ? pic->valuestring : "");
            const cJSON *dt = cJSON_GetObjectItemCaseSensitive(song, "dt");
            t->duration_ms = cJSON_IsNumber(dt) ? dt->valueint : 0;
            g_ntracks++;
        }
    }
    cJSON_Delete(root);
    /* Make the first visible centre/neighbour covers ready before entering
     * Cover Flow; the remaining thumbnails continue in the background. */
    for (int k = 0; k < g_ntracks && k < 1; k++) ns_ensure_cover_thumb(&g_tracks[k], "pre");
    if (g_ntracks == 0) ns_set_msg("这个歌单没有可读取的曲目");
    else ns_set_msg("歌单曲目已读取（播放下一步接入）");
    g_status = 5;
}

static void ns_work_prepare(int index)
{
    g_play_ready = 0; g_play_state = 1;
    snprintf(g_play_msg, sizeof g_play_msg, "正在获取播放地址…");
    const NsTrack *t = &g_play_track;
    if (!t->id) { snprintf(g_play_msg, sizeof g_play_msg, "曲目不存在"); g_play_state = 3; return; }
    mkdir("ux0:/data/Vpod/cache", 0777);
    char path[512], part[540];
    snprintf(path, sizeof path, "ux0:/data/Vpod/cache/%lld.mp3", t->id);
    snprintf(part, sizeof part, "%s.part", path);
    FILE *have = fopen(path, "rb");
    if (have) {
        fseek(have, 0, SEEK_END); long size = ftell(have); fclose(have);
        if (size > 2048 && ns_cache_quality(path) == ns_quality_get()) {
            snprintf(g_play_path, sizeof g_play_path, "%s", path);
            g_play_state = 2; g_play_ready = 1;
            snprintf(g_play_msg, sizeof g_play_msg, "已从缓存准备好");
            return;
        }
    }
    char endpoint[] = "https://music.163.com/api/song/enhance/player/url/v1";
    char body[160];
    snprintf(body, sizeof body, "ids=%%5B%lld%%5D&level=%s&encodeType=mp3", t->id, g_quality_levels[ns_quality_get()]);
    struct Mem r = { 0 }; long code = 0;
    if (ns_http_post(endpoint, body, &r, &code) < 0) { free(r.p); g_play_state = 3; return; }
    cJSON *root = cJSON_Parse(r.p); free(r.p);
    if (!root) { snprintf(g_play_msg, sizeof g_play_msg, "播放地址响应不是有效 JSON"); g_play_state = 3; return; }
    const cJSON *data = cJSON_GetObjectItemCaseSensitive(root, "data");
    const cJSON *item = cJSON_IsArray(data) ? cJSON_GetArrayItem(data, 0) : NULL;
    const cJSON *url = item ? cJSON_GetObjectItemCaseSensitive(item, "url") : NULL;
    const cJSON *icode = item ? cJSON_GetObjectItemCaseSensitive(item, "code") : NULL;
    if (!cJSON_IsString(url) || !url->valuestring || !url->valuestring[0]) {
        snprintf(g_play_msg, sizeof g_play_msg, "这首歌没有可用播放地址（%d）", cJSON_IsNumber(icode) ? icode->valueint : 0);
        cJSON_Delete(root); g_play_state = 3; return;
    }
    char media[2048]; snprintf(media, sizeof media, "%s", url->valuestring);
    cJSON_Delete(root);
    snprintf(g_play_msg, sizeof g_play_msg, "正在下载音频…");
    remove(part);
    int downloaded = ns_download(media, part) == 0;
    if (!downloaded) {
        /* Old RG34XX workaround: an enhanced URL on m804 may return 403
         * while the same path on other NetEase CDN edges is valid. */
        const char *p = strstr(media, "://"); if (p) p += 3;
        const char *q = p ? strchr(p, '/') : NULL;
        if (p && q && strstr(p, ".music.126.net") && strstr(p, ".music.126.net") < q) {
            char hc[96]; size_t hn = (size_t)(q - p); if (hn >= sizeof hc) hn = sizeof hc - 1;
            memcpy(hc, p, hn); hc[hn] = 0;
            static const char *const alt[] = { "m701.music.126.net", "m801.music.126.net", "m802.music.126.net" };
            for (int k = 0; k < 3 && !downloaded; k++) {
                if (!strcmp(hc, alt[k])) continue;
                char cand[2048]; int cn = snprintf(cand, sizeof cand, "%.*s%s%s", (int)(p - media), media, alt[k], q);
                if (cn <= 0 || cn >= (int)sizeof cand) continue;
                remove(part);
                mixtape_log("Mixtape net: retry audio on alternate CDN %s", alt[k]);
                downloaded = ns_download(cand, part) == 0;
            }
        }
    }
    if (!downloaded) { remove(part); g_play_state = 3; return; }
    remove(path);
    if (rename(part, path) != 0) { remove(part); snprintf(g_play_msg, sizeof g_play_msg, "无法保存音频缓存"); g_play_state = 3; return; }
    ns_cache_set_quality(path, ns_quality_get());
    snprintf(g_play_path, sizeof g_play_path, "%s", path);
    g_play_state = 2; g_play_ready = 1;
    snprintf(g_play_msg, sizeof g_play_msg, "已下载到缓存，准备播放");
}

/* ------------------------------------------------------------------ */
/* Online view, cover prefetch and ordered download queue.              */
/* ------------------------------------------------------------------ */
typedef struct { int gen, index; NsTrack *tracks; int n; int lane, step; } NsTask;

int ns_view_count(void) { return g_view_n; }
const NsTrack *ns_view_at(int index) { return index >= 0 && index < g_view_n ? &g_view_tracks[index] : NULL; }

static int ns_has_bytes(const char *path, long min_size)
{
    FILE *f = fopen(path, "rb"); if (!f) return 0;
    fseek(f, 0, SEEK_END); long n = ftell(f); fclose(f);
    return n >= min_size;
}

/* The cache keeps one audio file per song id.  A tiny sidecar records which
 * quality produced it, so changing the setting re-downloads instead of
 * silently playing an older 128k file.  Existing caches without a sidecar
 * are standard-quality downloads and remain reusable. */
static int ns_cache_quality(const char *path)
{
    char qp[560]; snprintf(qp, sizeof qp, "%s", path);
    char *dot = strrchr(qp, '.'); if (!dot) return 0;
    snprintf(dot, (size_t)(qp + sizeof qp - dot), ".q");
    FILE *f = fopen(qp, "rb"); if (!f) return 0;
    int v = 0; if (fscanf(f, "%d", &v) != 1) v = 0; fclose(f); return v;
}
static void ns_cache_set_quality(const char *path, int q)
{
    char qp[560]; snprintf(qp, sizeof qp, "%s", path);
    char *dot = strrchr(qp, '.'); if (!dot) return;
    snprintf(dot, (size_t)(qp + sizeof qp - dot), ".q");
    FILE *f = fopen(qp, "wb"); if (f) { fprintf(f, "%d", q); fclose(f); }
}

typedef struct { char name[256]; long long mtime, size; } NsCacheEnt;
static int ns_cache_cmp(const void *a, const void *b)
{
    const NsCacheEnt *x = a, *y = b;
    if (x->mtime != y->mtime) return x->mtime < y->mtime ? -1 : 1;
    return strcmp(x->name, y->name);
}

static int ns_cache_is_mp3(const char *name)
{
    size_t n = strlen(name); return n > 4 && !strcmp(name + n - 4, ".mp3");
}

static int ns_cache_protected(const char *path, const char *keep)
{
    if (keep && !strcmp(path, keep)) return 1;
    if (g_protect_n > 0) {
        const char *base = strrchr(path, '/'); long long id = base ? strtoll(base + 1, NULL, 10) : 0;
        for (int i = 0; i < g_protect_n; i++) if (g_protect_ids[i] == id) return 1;
    }
    const NowInfo *n = pl_now();
    if (n && !strcmp(n->path, path)) return 1;
    int count = pl_count(), pos = pl_index();
    for (int i = pos; i < count; i++) { const char *p = pl_path_at(i); if (p && !strcmp(p, path)) return 1; }
    return 0;
}

static void ns_cache_remove_companions(const char *path)
{
    char stem[512]; snprintf(stem, sizeof stem, "%s", path);
    char *dot = strrchr(stem, '.'); if (!dot) return; *dot = 0;
    char p[560];
    snprintf(p, sizeof p, "%s.jpg", stem); remove(p);
    snprintf(p, sizeof p, "%s_s.jpg", stem); remove(p);
    snprintf(p, sizeof p, "%s.lrc", stem); remove(p);
    snprintf(p, sizeof p, "%s.meta", stem); remove(p);
    snprintf(p, sizeof p, "%s.q", stem); remove(p);
}

/* Keep at most NS_CACHE_SONG_LIMIT cached MP3s.  Oldest by mtime go first;
 * the playing track, all upcoming queue entries and the current download are
 * never evicted.  The queue worker itself only prefetches 100 tracks so this
 * protection can always make room for new arrivals. */
static void ns_cache_enforce(const char *keep_path)
{
    static const char *const dir0 = "ux0:/data/Vpod/cache";
    McDir d; if (!mc_dir_read(dir0, &d, NULL, false)) return;
    NsCacheEnt *e = calloc((size_t)d.n + 1, sizeof *e); int n = 0;
    if (e) for (int i = 0; i < d.n; i++) {
        if (d.e[i].dir || !ns_cache_is_mp3(d.e[i].name)) continue;
        snprintf(e[n].name, sizeof e[n].name, "%s", d.e[i].name); e[n].mtime = d.e[i].mtime; e[n].size = d.e[i].size; n++;
    }
    mc_dir_free(&d);
    if (!e || n <= NS_CACHE_SONG_LIMIT) { free(e); return; }
    qsort(e, (size_t)n, sizeof *e, ns_cache_cmp);
    for (int i = 0; i < n && n > NS_CACHE_SONG_LIMIT; i++) {
        char path[512]; snprintf(path, sizeof path, "%s/%s", dir0, e[i].name);
        if (ns_cache_protected(path, keep_path)) continue;
        if (remove(path) == 0) {
            ns_cache_remove_companions(path);
            n--; mixtape_log("Mixtape net: cache evicted %s", e[i].name);
        }
    }
    free(e);
}

static void ns_cache_dir_stats(const char *dir, int count_songs, int *songs, long long *bytes)
{
    McDir d; if (!mc_dir_read(dir, &d, NULL, false)) return;
    for (int i = 0; i < d.n; i++) if (!d.e[i].dir) {
        if (bytes) *bytes += d.e[i].size;
        if (count_songs && songs && ns_cache_is_mp3(d.e[i].name)) (*songs)++;
    }
    mc_dir_free(&d);
}

void ns_cache_stats(int *songs, long long *bytes)
{
    int s = 0; long long b = 0;
    ns_cache_dir_stats("ux0:/data/Vpod/cache", 1, &s, &b);
    char art[512];
    mc_data_path(art, sizeof art, "art");
    /* The art cache holds decoded RGBA covers (largest contributor besides audio). */
    ns_cache_dir_stats(art, 0, NULL, &b);
    if (songs) *songs = s; if (bytes) *bytes = b;
}

int ns_cache_clear(void)
{
    /* Stop prefetch/queue writers before sweeping both online files and the
     * decoded cover cache.  The audio decoder's open handle keeps a playing
     * track alive, but upcoming online tracks will need to be fetched again. */
    ns_queue_cancel();
    g_view_gen++; g_showcase_gen++;
    int removed = 0;
    const char *dirs[2] = { "ux0:/data/Vpod/cache", NULL };
    char art[512]; mc_data_path(art, sizeof art, "art"); dirs[1] = art;
    for (int k = 0; k < 2; k++) {
        McDir d; if (!mc_dir_read(dirs[k], &d, NULL, false)) continue;
        for (int i = 0; i < d.n; i++) if (!d.e[i].dir) {
            char p[512]; mc_path_join(p, sizeof p, dirs[k], d.e[i].name);
            if (remove(p) == 0) removed++;
        }
        mc_dir_free(&d);
    }
    g_meta_wanted_n = 0;
    mixtape_log("Mixtape net: cache cleared, removed %d files", removed);
    return removed;
}

static int ns_showcase_worker(void *arg)
{
    int gen = *(int *)arg; free(arg);
    mkdir("ux0:/data/Vpod/cache", 0777);
    int lim = g_nrecent < 16 ? g_nrecent : 16;
    for (int i = 0; i < lim; i++) {
        if (gen != g_showcase_gen) break;
        const NsTrack *t = &g_recent[i];
        ns_ensure_cover_thumb(t, "show");
    }
    return 0;
}

static void ns_showcase_start(void)
{
    if (g_nrecent <= 0) return;
    int gen = ++g_showcase_gen;
    int *arg = malloc(sizeof *arg); if (!arg) return;
    *arg = gen;
    SDL_Thread *th = SDL_CreateThreadWithStackSize(ns_showcase_worker, "pocketpod-covers-entry", 384 * 1024, arg);
    if (th) SDL_DetachThread(th); else free(arg);
}

static int ns_cover_worker(void *arg)
{
    NsTask *task = arg; int gen = task->gen, focus = task->index, n = task->n;
    int lane = task->lane, step = task->step;
    NsTrack *tracks = task->tracks; free(task);
    g_covers_busy = 1; g_covers_done = 0;
    mkdir("ux0:/data/Vpod/cache", 0777);
    for (int k = lane; k < n; k += step) {
        if (gen != g_view_gen) break;
        int i = (focus + k) % n;
        const NsTrack *t = &tracks[i];
        if (!t->cover_url[0]) continue;
        char path[512];
        snprintf(path, sizeof path, "ux0:/data/Vpod/cache/%lld_s.jpg", t->id);
        ns_ensure_cover_thumb(t, "view");
        if (ns_has_bytes(path, 512)) g_covers_done++;
    }
    free(tracks);
    g_covers_busy = 0;
    return 0;
}

/* NetEase original picUrl covers are often ~0.5 MB each.  A CDN-rendered
 * ?param=300y300 thumbnail is only ~8 KB and still covers the 312px
 * software-flow source, dramatically faster to download and decode. */
static void ns_ensure_cover_thumb(const NsTrack *t, const char *tag)
{
    if (!t || !t->cover_url[0]) return;
    char path[512], part[580], url[600];
    snprintf(path, sizeof path, "ux0:/data/Vpod/cache/%lld_s.jpg", t->id);
    if (ns_has_bytes(path, 512)) return;
    snprintf(part, sizeof part, "%s.%s.part", path, tag);
    snprintf(url, sizeof url, "%s%cparam=300y300", t->cover_url, strchr(t->cover_url, '?') ? '&' : '?');
    if (ns_download_ex(url, part, 1) == 0) {
        remove(path);
        if (rename(part, path) == 0) return;
        remove(part);
    } else {
        remove(part);
        mixtape_log("Mixtape net: cover thumbnail download failed for %lld", t->id);
    }
}

void ns_view_covers_tick(void) { }

int ns_view_open(int source, int focus_index)
{
    ns_queue_cancel();
    g_view_gen++;
    const NsTrack *src = source == 1 ? g_recent : g_tracks;
    int n = source == 1 ? g_nrecent : g_ntracks;
    if (n > 512) n = 512;
    if (!src || n <= 0) { g_view_n = 0; return 0; }
    memcpy(g_view_tracks, src, (size_t)n * sizeof g_view_tracks[0]);
    g_view_n = n;
    for (int i = 0; i < n; i++) ns_meta_remember(&g_view_tracks[i]);
    pl_refresh_info();
    if (focus_index < 0) focus_index = 0; if (focus_index >= n) focus_index = n - 1;
    int lanes = n < 3 ? n : 3;
    for (int lane = 0; lane < lanes; lane++) {
        NsTask *t = malloc(sizeof *t);
        if (!t) break;
        t->gen = g_view_gen; t->index = focus_index; t->lane = lane; t->step = lanes; t->n = n;
        t->tracks = malloc((size_t)n * sizeof(NsTrack));
        if (!t->tracks) { free(t); break; }
        memcpy(t->tracks, g_view_tracks, (size_t)n * sizeof(NsTrack));
        SDL_Thread *th = SDL_CreateThreadWithStackSize(ns_cover_worker, "pocketpod-covers", 384 * 1024, t);
        if (th) SDL_DetachThread(th); else { free(t->tracks); free(t); }
    }
    return n;
}

void ns_queue_cancel(void)
{
    g_queue_gen++; g_queue_active = 0; g_queue_ready = 0; g_queue_taken = 0; g_queue_error = 0; g_protect_n = 0;
}
bool ns_queue_busy(void) { return g_queue_active != 0; }
const char *ns_queue_message(void) { return g_queue_msg; }

bool ns_queue_take_path(char *out, int cap, bool *first, int *index)
{
    int taken = g_queue_taken, ready = g_queue_ready;
    if (taken >= ready) return false;
    if (out && cap > 0) snprintf(out, (size_t)cap, "%s", g_queue_paths[taken]);
    if (first) *first = taken == 0;
    if (index) *index = taken;
    g_queue_taken = taken + 1;
    return true;
}

static int ns_audio_fetch_one(const NsTrack *t, char *path, int cap)
{
    snprintf(path, (size_t)cap, "ux0:/data/Vpod/cache/%lld.mp3", t->id);
    if (ns_has_bytes(path, 2048) && ns_cache_quality(path) == ns_quality_get()) {
        char lp[512]; snprintf(lp, sizeof lp, "ux0:/data/Vpod/cache/%lld.lrc", t->id);
        if (!ns_has_bytes(lp, 8)) {
            char lu[256]; struct Mem lr = { 0 }; long lc = 0;
            snprintf(lu, sizeof lu, "https://music.163.com/api/song/lyric?os=pc&id=%lld&lv=1&kv=1&tv=-1", t->id);
            if (ns_http_get(lu, &lr, &lc) == 0) {
                cJSON *lj = cJSON_Parse(lr.p); const cJSON *lo = lj ? cJSON_GetObjectItemCaseSensitive(lj, "lrc") : NULL;
                const cJSON *lt = lo ? cJSON_GetObjectItemCaseSensitive(lo, "lyric") : NULL;
                if (cJSON_IsString(lt) && lt->valuestring && strlen(lt->valuestring) > 7) {
                    FILE *lf = fopen(lp, "wb"); if (lf) { fwrite(lt->valuestring, 1, strlen(lt->valuestring), lf); fclose(lf); }
                }
                if (lj) cJSON_Delete(lj);
            }
            free(lr.p);
        }
        return 0;
    }
    char part[540]; snprintf(part, sizeof part, "%s.part", path);
    char endpoint[] = "https://music.163.com/api/song/enhance/player/url/v1";
    char body[160]; snprintf(body, sizeof body, "ids=%%5B%lld%%5D&level=%s&encodeType=mp3", t->id, g_quality_levels[ns_quality_get()]);
    struct Mem r = { 0 }; long code = 0;
    if (ns_http_post(endpoint, body, &r, &code) < 0) { free(r.p); return -1; }
    cJSON *root = cJSON_Parse(r.p); free(r.p);
    if (!root) { snprintf(g_play_msg, sizeof g_play_msg, "播放地址响应不是有效 JSON"); return -1; }
    const cJSON *data = cJSON_GetObjectItemCaseSensitive(root, "data");
    const cJSON *item = cJSON_IsArray(data) ? cJSON_GetArrayItem(data, 0) : NULL;
    const cJSON *url = item ? cJSON_GetObjectItemCaseSensitive(item, "url") : NULL;
    if (!cJSON_IsString(url) || !url->valuestring || !url->valuestring[0]) {
        snprintf(g_play_msg, sizeof g_play_msg, "这首歌没有可用播放地址"); cJSON_Delete(root); return -1;
    }
    char media[2048]; snprintf(media, sizeof media, "%s", url->valuestring);
    cJSON_Delete(root);
    remove(part);
    int ok = ns_download(media, part) == 0;
    if (!ok) {
        const char *p = strstr(media, "://"); if (p) p += 3;
        const char *q = p ? strchr(p, '/') : NULL;
        if (p && q && strstr(p, ".music.126.net") && strstr(p, ".music.126.net") < q) {
            char hc[96]; size_t hn = (size_t)(q - p); if (hn >= sizeof hc) hn = sizeof hc - 1;
            memcpy(hc, p, hn); hc[hn] = 0;
            static const char *const alt[] = { "m701.music.126.net", "m801.music.126.net", "m802.music.126.net" };
            for (int k = 0; k < 3 && !ok; k++) {
                if (!strcmp(hc, alt[k])) continue;
                char cand[2048]; int cn = snprintf(cand, sizeof cand, "%.*s%s%s", (int)(p - media), media, alt[k], q);
                if (cn <= 0 || cn >= (int)sizeof cand) continue;
                remove(part); mixtape_log("Mixtape net: retry audio on alternate CDN %s", alt[k]);
                ok = ns_download(cand, part) == 0;
            }
        }
    }
    if (!ok) { remove(part); return -1; }
    remove(path);
    if (rename(part, path) != 0) { remove(part); snprintf(g_play_msg, sizeof g_play_msg, "无法保存音频缓存"); return -1; }
    ns_cache_set_quality(path, ns_quality_get());
    ns_cache_enforce(path);
    {
        char lp[512]; snprintf(lp, sizeof lp, "ux0:/data/Vpod/cache/%lld.lrc", t->id);
        if (!ns_has_bytes(lp, 8)) {
            char lu[256]; struct Mem lr = { 0 }; long lc = 0;
            snprintf(lu, sizeof lu, "https://music.163.com/api/song/lyric?os=pc&id=%lld&lv=1&kv=1&tv=-1", t->id);
            if (ns_http_get(lu, &lr, &lc) == 0) {
                cJSON *lj = cJSON_Parse(lr.p); const cJSON *lo = lj ? cJSON_GetObjectItemCaseSensitive(lj, "lrc") : NULL;
                const cJSON *lt = lo ? cJSON_GetObjectItemCaseSensitive(lo, "lyric") : NULL;
                if (cJSON_IsString(lt) && lt->valuestring && strlen(lt->valuestring) > 7) {
                    FILE *lf = fopen(lp, "wb"); if (lf) { fwrite(lt->valuestring, 1, strlen(lt->valuestring), lf); fclose(lf); }
                }
                if (lj) cJSON_Delete(lj);
            }
            free(lr.p);
        }
    }
    return 0;
}

static int ns_queue_worker(void *arg)
{
    NsTask *task = arg; int gen = task->gen, start = task->index, n = task->n;
    NsTrack *tracks = task->tracks; free(task);
    if (gen != g_queue_gen) { free(tracks); return 0; }
    int first_ok = 0, ready_count = 0;
    g_queue_active = 1; g_queue_error = 0; g_queue_ready = 0; g_queue_taken = 0;
    mkdir("ux0:/data/Vpod/cache", 0777);
    int want = n < NS_CACHE_SONG_LIMIT ? n : NS_CACHE_SONG_LIMIT;   /* cache cap: at most 100 queued/cached songs */
    for (int k = 0; k < want; k++) {
        if (gen != g_queue_gen) break;
        int view_i = (start + k) % n;
        const NsTrack *t = &tracks[view_i];
        snprintf(g_queue_msg, sizeof g_queue_msg, "正在缓存在线队列 %d / %d…", k + 1, n);
        char path[512];
        if (ns_audio_fetch_one(t, path, sizeof path) < 0) {
            mixtape_log("Mixtape net: queue download failed %lld (%s)", t->id, g_play_msg);
            if (k == 0) { if (gen == g_queue_gen) { g_queue_error = 1; g_queue_active = 0; snprintf(g_queue_msg, sizeof g_queue_msg, "在线播放准备失败：%s", g_play_msg); } free(tracks); return 0; }
            continue;
        }
        if (gen != g_queue_gen) break;
        snprintf(g_queue_paths[ready_count], sizeof g_queue_paths[ready_count], "%s", path);
        __sync_synchronize();
        ready_count++;
        g_queue_ready = ready_count;
        first_ok = 1;
    }
    free(tracks);
    if (gen != g_queue_gen) return 0;
    snprintf(g_queue_msg, sizeof g_queue_msg, first_ok ? "在线队列已就绪（%d 首）" : "在线队列下载失败", ready_count);
    g_queue_active = 0;
    return 0;
}

void ns_queue_start_async(int start_index)
{
    if (g_view_n <= 0) { snprintf(g_queue_msg, sizeof g_queue_msg, "在线歌单为空"); return; }
    if (start_index < 0) start_index = 0; if (start_index >= g_view_n) start_index = g_view_n - 1;
    g_protect_n = 0;
    int protect_n = g_view_n < NS_CACHE_SONG_LIMIT ? g_view_n : NS_CACHE_SONG_LIMIT;
    for (int k = 0; k < protect_n; k++) g_protect_ids[g_protect_n++] = g_view_tracks[(start_index + k) % g_view_n].id;
    g_queue_gen++;
    int gen = g_queue_gen;
    g_queue_active = 1; g_queue_error = 0; g_queue_ready = 0; g_queue_taken = 0;
    snprintf(g_queue_msg, sizeof g_queue_msg, "正在获取在线队列第 1 首…");
    NsTask *t = malloc(sizeof *t);
    if (!t) { g_queue_active = 0; g_queue_error = 1; snprintf(g_queue_msg, sizeof g_queue_msg, "内存不足"); return; }
    t->gen = gen; t->index = start_index;
    t->n = g_view_n; t->tracks = malloc((size_t)t->n * sizeof(NsTrack));
    if (!t->tracks) { free(t); g_queue_active = 0; g_queue_error = 1; snprintf(g_queue_msg, sizeof g_queue_msg, "内存不足"); return; }
    memcpy(t->tracks, g_view_tracks, (size_t)t->n * sizeof(NsTrack));
    SDL_Thread *th = SDL_CreateThreadWithStackSize(ns_queue_worker, "pocketpod-onlineq", 512 * 1024, t);
    if (!th) { free(t->tracks); free(t); g_queue_active = 0; g_queue_error = 1; snprintf(g_queue_msg, sizeof g_queue_msg, "无法启动在线队列线程"); }
    else SDL_DetachThread(th);
}

static int ns_thread(void *unused)
{
    (void)unused;
    if (g_task == 3) ns_work_prepare(g_retry_index);
    else if (g_task == 2) ns_work_tracks(g_retry_index);
    else ns_work();
    return 0;
}

static void ns_spawn(void)
{
    SDL_Thread *t = SDL_CreateThreadWithStackSize(ns_thread, "pocketpod-net", 512 * 1024, NULL);
    if (!t) { ns_set_msg("无法启动网络线程"); g_status = 3; return; }
    SDL_DetachThread(t);
}

void ns_login_async(void)
{
    if (g_status == 1) return;
    g_status = 1; g_task = 1; g_retry_task = 1; ns_set_msg("准备连接…");
    ns_spawn();
}

void ns_playlist_open_async(int index)
{
    if (g_status == 4) return;
    if (index < 0 || index >= g_npl) return;
    g_task = 2; g_retry_task = 2; g_retry_index = index;
    g_status = 4; ns_set_msg("正在读取歌单曲目…");
    ns_spawn();
}

void ns_retry_async(void)
{
    if (g_status != 3) return;
    if (g_retry_task == 2) ns_playlist_open_async(g_retry_index);
    else ns_login_async();
}

void ns_track_prepare_async(int index)
{
    if (g_play_state == 1 || g_play_state == 2) return;
    if (!g_tracks || index < 0 || index >= g_ntracks) return;
    g_play_track = g_tracks[index];
    g_task = 3; g_retry_index = index; g_retry_task = 3;
    g_play_state = 1; g_play_ready = 0;
    snprintf(g_play_msg, sizeof g_play_msg, "正在获取播放地址…");
    ns_spawn();
}

void ns_recent_prepare_async(int index)
{
    if (g_play_state == 1 || g_play_state == 2) return;
    if (!g_recent || index < 0 || index >= g_nrecent) return;
    g_play_track = g_recent[index];
    g_task = 3; g_retry_index = index; g_retry_task = 3;
    g_play_state = 1; g_play_ready = 0;
    snprintf(g_play_msg, sizeof g_play_msg, "正在获取播放地址…");
    ns_spawn();
}
