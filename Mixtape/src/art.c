/* Cover art for the mc_art cache. A track's art is its embedded picture, or else an image in
 * its folder (cover.jpg, folder.jpg, front.jpg ...). Corners are baked in at the size each
 * screen draws them, so they match Astro's radii exactly. */
#include "mixtape.h"
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const struct { char key; int px; float radius; } SIZES[] = {
    { 's', 136, AS_R_MD },   /* grid / shelf covers */
    { 'm', 48, AS_R_SM },    /* mini player */
    { 'l', 312, AS_R_LG },   /* now playing */
    { 'd', 232, AS_R_LG },   /* album page */
    { 'a', 48, 24 },         /* artist avatar (round) */
    { 'c', 136, AS_R_MD },   /* playlist collage, grid / shelf */
    { 'e', 232, AS_R_LG },   /* playlist collage, playlist page */
};

/* Collages are keyed "c|@<hash of the four paths>"; the paths live here, so a key fits the cache */
#define COLLAGES 128
static struct { unsigned h; char *p[4]; } g_col[COLLAGES];
static int g_ncol_next;
static SDL_mutex *g_col_mu;

/* Decode target: enough for the biggest cover (312 on Now Playing); JPEGs
 * are decoded straight at this size (see as_rgba_load_mem), which is most of the speed. */
#define DECODE_SIDE 320

/* ux0:data/Mixtape/art/<hash of key + file size><size letter>.rgba */
static void cache_path(const char *key, char *out, size_t n, char *dir, size_t dn) {
    char ckey[MC_PATH + 32];
    snprintf(ckey, sizeof ckey, "%s#%lld", key, mc_file_size(key + 2));
    mc_data_path(dir, dn, "art");
    snprintf(out, n, "%s/%08x%c.rgba", dir, (unsigned)mc_hash(ckey), key[0]);
}

static uint8_t *folder_image(const char *folder, int *w, int *h, bool *found) {
    static const char *const NAMES[] = { "cover", "folder", "front", "album", "albumart", "art", NULL };
    static const char *const IMG[] = { "jpg", "jpeg", "png", NULL };
    McDir d;
    if (!mc_dir_read(folder, &d, IMG, false)) return NULL;
    int pick = -1;
    for (const char *const *n = NAMES; *n && pick < 0; n++)
        for (int i = 0; i < d.n; i++) {
            if (d.e[i].dir) continue;
            char base[256];
            snprintf(base, sizeof base, "%s", d.e[i].name);
            char *dot = strrchr(base, '.');
            if (dot) *dot = 0;
            if (!mc_strcasecmp(base, *n) || (!strcmp(*n, "albumart") && !strncasecmp(base, "albumart", 8))) { pick = i; break; }
        }
    if (pick < 0)   /* a lone image in an album folder is almost always the cover */
        for (int i = 0; i < d.n; i++) if (!d.e[i].dir) { pick = i; break; }
    uint8_t *px = NULL;
    if (pick >= 0) {
        *found = true;
        char p[MC_PATH];
        mc_path_join(p, sizeof p, folder, d.e[pick].name);
        px = as_rgba_load(p, DECODE_SIDE, w, h);
    }
    mc_dir_free(&d);
    return px;
}

/* A track's picture: embedded, else an image in its folder. */
static uint8_t *decode(const char *path, int *w, int *h, bool *found) {
    uint8_t *src = NULL;
    McTags t;
    if (mc_tags_read(path, &t) && t.art_len > 0) {
        *found = true;
        uint8_t *enc = mc_tags_art(path, t.art_off, t.art_len);
        if (enc) { src = as_rgba_load_mem(enc, (size_t)t.art_len, DECODE_SIDE, w, h); free(enc); }
    }
    if (!src) {
        /* PocketPod online cache: a downloaded NetEase cover sits beside the
         * audio file as <same stem>.jpg (or .png). Indexing the online view
         * uses the jpg path itself; Now Playing uses the mp3 path. */
        char stem[MC_PATH], try[MC_PATH];
        snprintf(stem, sizeof stem, "%s", path);
        char *slash = strrchr(stem, '/'), *ext = strrchr(stem, '.');
        if (ext && (!slash || ext > slash)) *ext = 0;
        snprintf(try, sizeof try, "%s.jpg", stem);
        src = as_rgba_load(try, DECODE_SIDE, w, h);
        if (src) *found = true;
        if (!src) {
            snprintf(try, sizeof try, "%s_s.jpg", stem);
            src = as_rgba_load(try, DECODE_SIDE, w, h);
            if (src) *found = true;
        }
        if (!src) {
            snprintf(try, sizeof try, "%s.png", stem);
            src = as_rgba_load(try, DECODE_SIDE, w, h);
            if (src) *found = true;
        }
    }
    if (!src) {
        char folder[MC_PATH];
        mc_dirname(path, folder, sizeof folder);
        src = folder_image(folder, w, h, found);
    }
    return src;
}

static uint8_t *collage(const char *id, int px, bool *found) {
    unsigned hh = (unsigned)strtoul(id + 1, NULL, 16);
    char *p[4] = { 0 };
    SDL_LockMutex(g_col_mu);
    for (int i = 0; i < COLLAGES; i++)
        if (g_col[i].p[0] && g_col[i].h == hh) { for (int k = 0; k < 4; k++) p[k] = strdup(g_col[i].p[k]); break; }
    SDL_UnlockMutex(g_col_mu);
    if (!p[0]) return NULL;
    uint8_t *out = calloc((size_t)px * px, 4);
    int half = px / 2;
    for (int k = 0; k < 4 && out; k++) {
        int w = 0, h = 0, qx = (k & 1) * half, qy = (k >> 1) * half;
        int qw = (k & 1) ? px - half : half, qh = (k >> 1) ? px - half : half;
        uint8_t *src = p[k] ? decode(p[k], &w, &h, found) : NULL;
        uint8_t *q = src ? as_rgba_resize(src, w, h, qw, qh, true) : NULL;
        free(src);
        for (int y = 0; y < qh; y++)
            for (int x = 0; x < qw; x++) {
                uint8_t *d = out + ((size_t)(qy + y) * px + qx + x) * 4;
                if (q) memcpy(d, q + ((size_t)y * qw + x) * 4, 4);
                else { d[0] = d[1] = d[2] = 0x3A; d[3] = 0xFF; }   /* an album without art */
            }
        free(q);
    }
    *found = true;
    for (int k = 0; k < 4; k++) free(p[k]);
    return out;
}

static uint8_t *loader(const char *key, void *user, int *ow, int *oh) {
    (void)user;
    if (!key[0] || key[1] != '|') return NULL;
    int px = 136;
    float rad = AS_R_MD;
    for (size_t i = 0; i < AS_LEN(SIZES); i++) if (SIZES[i].key == key[0]) { px = SIZES[i].px; rad = SIZES[i].radius; }
    const char *path = key + 2;
    /* bake at device size: the PSP draws a 312-unit cover as 156 real pixels */
    int lpx = px;
    px = AS_MAX(1, as_dev_px((float)px));
    rad *= (float)px / lpx;
    /* disk cache: covers are decoded once (a big embedded JPEG takes ~1 s on the Vita), then
     * read back at their final size. Keyed by the request and the file's size. */
    char cpath[MC_PATH], dir[MC_PATH];
    cache_path(key, cpath, sizeof cpath, dir, sizeof dir);
    size_t clen = 0;
    uint8_t *cached = (uint8_t *)mc_read_file(cpath, &clen, (size_t)px * px * 4 + 64);
    if (cached) {
        if (clen == (size_t)px * px * 4 + 8 && !memcmp(cached, "HUMA", 4)) {
            uint8_t *out = malloc((size_t)px * px * 4);
            if (out) { memcpy(out, cached + 8, (size_t)px * px * 4); *ow = px; *oh = px; }
            free(cached);
            return out;
        }
        if (clen == 8 && !memcmp(cached, "HUMN", 4)) { free(cached); return NULL; }   /* known: no art */
        /* ("HUM0" markers from older builds are ignored: some were written when a decode merely
         * ran out of memory, so those files are looked at again) */
        free(cached);
    }
    mixtape_log("art %c %s", key[0], path);
    int w = 0, h = 0;
    bool found = false;   /* an image exists, whether or not it decoded */
    uint8_t *src = NULL;
    if (path[0] == '@') {   /* a collage: four covers, each a quarter */
        src = collage(path, px, &found);
        w = h = px;
    } else src = decode(path, &w, &h, &found);
    if (!src) {
        /* remember "no art" only when there is none: a decode that failed (too big, out of
         * memory) is tried again next time rather than hidden for good */
        if (!found) {
            mc_mkdirs(dir);
            mc_write_file(cpath, "HUMN\0\0\0\0", 8);
        }
        mixtape_log("art %s", found ? "failed to decode" : "none");
        return NULL;
    }
    mixtape_log("art decoded %dx%d", w, h);
    uint8_t *out = as_rgba_resize(src, w, h, px, px, true);
    free(src);
    if (!out) return NULL;
    as_rgba_round_corners(out, px, px, rad);
    uint8_t *file = malloc((size_t)px * px * 4 + 8);
    if (file) {
        memcpy(file, "HUMA", 4);
        file[4] = (uint8_t)px; file[5] = (uint8_t)(px >> 8); file[6] = file[7] = 0;
        memcpy(file + 8, out, (size_t)px * px * 4);
        mc_mkdirs(dir);
        mc_write_file(cpath, file, (size_t)px * px * 4 + 8);
        free(file);
    }
    *ow = px;
    *oh = px;
    return out;
}

/* ------------------------------------------------------------------ background covers
 * While nothing on screen is waiting, the art workers build the grid cover of every album in
 * turn (artists use the same ones), so scrolling reads them back instead of decoding. */
static SDL_mutex *g_pre_mu;
static char **g_pre;
static int g_pre_n, g_pre_next;

static bool prebuild_one(void *user) {
    (void)user;
    char key[MC_PATH + 4];
    SDL_LockMutex(g_pre_mu);
    bool have = g_pre_next < g_pre_n;
    if (have) snprintf(key, sizeof key, "%s", g_pre[g_pre_next++]);
    bool more = g_pre_next < g_pre_n;
    SDL_UnlockMutex(g_pre_mu);
    if (!have) return false;
    char cpath[MC_PATH], dir[MC_PATH];
    cache_path(key, cpath, sizeof cpath, dir, sizeof dir);
    if (!mc_exists(cpath)) {
        int w, h;
        free(loader(key, NULL, &w, &h));   /* writes the cache file */
    }
    return more;
}

void art_prebuild(void) {
    if (!g_pre_mu) return;
    SDL_LockMutex(g_pre_mu);
    for (int i = 0; i < g_pre_n; i++) free(g_pre[i]);
    free(g_pre);
    g_pre = NULL;
    g_pre_n = g_pre_next = 0;
    if (g_lib->nalbums > 0 && (g_pre = malloc(sizeof(char *) * (size_t)g_lib->nalbums))) {
        for (int i = 0; i < g_lib->nalbums; i++) {   /* in grid order, so the top fills first */
            const char *p = album_art_path(A.sort && i < g_lib->nshown ? g_lib->recent[i] : i);
            if (!p) continue;
            size_t n = strlen(p) + 3;
            char *k = malloc(n);
            if (!k) break;
            snprintf(k, n, "s|%s", p);
            g_pre[g_pre_n++] = k;
        }
    }
    SDL_UnlockMutex(g_pre_mu);
    mc_art_idle(prebuild_one, NULL);
}

void art_init(void) {
    g_pre_mu = SDL_CreateMutex();
    g_col_mu = SDL_CreateMutex();
#ifdef __psp__
    /* one CPU and 24 MB on a PSP-1000: decode one cover at a time, and keep fewer (a 68 px
     * cover is a 128 x 128 texture there, 64 KB) */
    mc_art_set_workers(1);
    mc_art_init(loader, NULL, 48);
#else
    mc_art_set_workers(2);   /* the loader only touches its own files and buffers */
    mc_art_init(loader, NULL, 160);
#endif
}

const AsImage *art_get(char size, const char *track_path) {
    if (!track_path || !track_path[0]) return NULL;
    char key[MC_PATH + 4];
    snprintf(key, sizeof key, "%c|%s", size, track_path);
    return mc_art_get(key);
}

const uint8_t *art_rgba(char size, const char *track_path, int *w, int *h) {
    if (w) *w = 0;
    if (h) *h = 0;
    if (!track_path || !track_path[0]) return NULL;
    char key[MC_PATH + 4];
    snprintf(key, sizeof key, "%c|%s", size, track_path);
    return mc_art_rgba(key, w, h);
}

const char *album_art_path(int album) {
    if (album < 0 || album >= g_lib->nalbums) return NULL;
    const Album *a = &g_lib->albums[album];
    int t = a->art_track >= 0 ? a->art_track : a->tracks[0];
    return g_lib->tracks[t].path;
}

const AsImage *art_playlist(char size, int playlist) {
    if (playlist < 0 || playlist >= g_lib->nplaylists) return NULL;
    const Playlist *pl = &g_lib->playlists[playlist];
    const char *p[4];
    int albs[4], n = 0;
    for (int i = 0; i < pl->ntracks && n < 4; i++) {
        int al = g_lib->tracks[pl->tracks[i]].alb, k = 0;
        while (k < n && albs[k] != al) k++;
        if (k == n) { albs[n] = al; p[n++] = album_art_path(al); }
    }
    if (!n) return NULL;
    if (n < 4) return art_get(size == 'd' ? 'd' : 's', p[0]);
    char all[4 * MC_PATH + 4];
    snprintf(all, sizeof all, "%s\n%s\n%s\n%s", p[0], p[1], p[2], p[3]);
    unsigned h = mc_hash(all);
    SDL_LockMutex(g_col_mu);
    int at = -1;
    for (int i = 0; i < COLLAGES; i++) if (g_col[i].p[0] && g_col[i].h == h) { at = i; break; }
    if (at < 0) {
        at = g_ncol_next++ % COLLAGES;
        for (int k = 0; k < 4; k++) { free(g_col[at].p[k]); g_col[at].p[k] = strdup(p[k]); }
        g_col[at].h = h;
    }
    SDL_UnlockMutex(g_col_mu);
    char key[24];
    snprintf(key, sizeof key, "%c|@%08x", size == 'd' ? 'e' : 'c', h);
    return mc_art_get(key);
}
