/* Library scanning, the tag cache, and grouping into albums / artists. */
#include "library.h"
#include "decoders.h"
#include "mc.h"
void mixtape_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));   /* main.c */
#include <SDL.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#ifdef __vita__
#include <psp2/io/dirent.h>
#endif

#define MAX_TRACKS 20000
#define MAX_DEPTH 10

static Library g_empty;
Library *g_lib = &g_empty;

static SDL_Thread *g_th;
static SDL_atomic_t g_found, g_busy;
static Library *volatile g_ready;
static char g_root[MC_PATH];

static char *dup(const char *s) { return strdup(s ? s : ""); }

static void lib_free(Library *l) {
    if (!l || l == &g_empty) return;
    for (int i = 0; i < l->ntracks; i++) {
        Track *t = &l->tracks[i];
        free(t->path); free(t->title); free(t->artist); free(t->album); free(t->albumartist); free(t->genre);
    }
    for (int i = 0; i < l->nalbums; i++) { free(l->albums[i].title); free(l->albums[i].artist); free(l->albums[i].folder); free(l->albums[i].tracks); }
    for (int i = 0; i < l->nartists; i++) { free(l->artists[i].name); free(l->artists[i].albums); }
    for (int i = 0; i < l->nplaylists; i++) { free(l->playlists[i].name); free(l->playlists[i].path); free(l->playlists[i].tracks); }
    for (int i = 0; i < l->nm3u; i++) free(l->m3u[i]);
    free(l->tracks); free(l->albums); free(l->artists); free(l->songs); free(l->recent); free(l->hash);
    free(l->playlists); free(l->m3u);
    free(l);
}

/* ------------------------------------------------------------------ the tag cache (TSV) */
typedef struct { char *line; const char *path; } CacheRow;
static CacheRow *g_cache;
static int g_ncache;
static char *g_cache_buf;
static const char **g_cache_m3u;   /* "#m3u<TAB>path" lines: playlists files the last scan found */
static int g_ncache_m3u;

static int cache_cmp(const void *a, const void *b) { return strcmp(((const CacheRow *)a)->path, ((const CacheRow *)b)->path); }

static void cache_load(void) {
    char p[MC_PATH];
    mc_data_path(p, sizeof p, "library.tsv");
    g_cache_buf = mc_read_file(p, NULL, 0);
    if (!g_cache_buf) return;
    int cap = 1024;
    g_cache = malloc(sizeof(CacheRow) * (size_t)cap);
    for (char *s = g_cache_buf, *nl; s && *s; s = nl) {
        nl = strchr(s, '\n');
        if (nl) *nl++ = 0;
        if (!strncmp(s, "#m3u\t", 5)) {
            g_cache_m3u = realloc(g_cache_m3u, sizeof(char *) * (size_t)(g_ncache_m3u + 1));
            g_cache_m3u[g_ncache_m3u++] = s + 5;
            continue;
        }
        if (!strncmp(s, "#", 1)) continue;
        char *tab = strchr(s, '\t');
        if (!tab) continue;
        if (g_ncache == cap) { cap *= 2; g_cache = realloc(g_cache, sizeof(CacheRow) * (size_t)cap); }
        *tab = 0;
        g_cache[g_ncache].path = s;
        g_cache[g_ncache].line = tab + 1;
        g_ncache++;
    }
    qsort(g_cache, (size_t)g_ncache, sizeof(CacheRow), cache_cmp);
}

static void cache_free(void) {
    free(g_cache); free(g_cache_buf); free(g_cache_m3u);
    g_cache = NULL; g_cache_buf = NULL; g_ncache = 0; g_cache_m3u = NULL; g_ncache_m3u = 0;
}

/* fields after the path: size mtime title artist album albumartist genre track disc year dur art_off art_len */
static bool row_parse(const char *line, Track *t, long long *size, long long *mtime) {
    char buf[1024];
    snprintf(buf, sizeof buf, "%s", line);
    char *f[13];
    int n = 0;
    for (char *s = buf; n < 13; n++) {
        f[n] = s;
        char *tab = strchr(s, '\t');
        if (!tab) { n++; break; }
        *tab = 0;
        s = tab + 1;
    }
    if (n < 13) return false;
    *size = atoll(f[0]);
    *mtime = atoll(f[1]);
    t->title = dup(f[2]); t->artist = dup(f[3]); t->album = dup(f[4]); t->albumartist = dup(f[5]); t->genre = dup(f[6]);
    t->track = atoi(f[7]); t->disc = atoi(f[8]); t->year = atoi(f[9]); t->dur_ms = atoi(f[10]);
    t->art_off = atoll(f[11]); t->art_len = atoi(f[12]);
    return true;
}

static void track_strings_free(Track *t) {
    free(t->title); free(t->artist); free(t->album); free(t->albumartist); free(t->genre);
    t->title = t->artist = t->album = t->albumartist = t->genre = NULL;
}

static bool cache_get(const char *path, long long size, long long mtime, Track *t) {
    CacheRow key = { NULL, path };
    CacheRow *r = g_ncache ? bsearch(&key, g_cache, (size_t)g_ncache, sizeof(CacheRow), cache_cmp) : NULL;
    if (!r) return false;
    long long sz, mt;
    if (!row_parse(r->line, t, &sz, &mt)) return false;
    if (sz != size || mt != mtime) { track_strings_free(t); return false; }
    return true;
}

static void clean(char *o, size_t n, const char *s) {   /* no tabs or newlines in a TSV field */
    snprintf(o, n, "%s", s ? s : "");
    for (char *p = o; *p; p++) if (*p == '\t' || *p == '\n' || *p == '\r') *p = ' ';
}

static void cache_save(const Library *l) {
    size_t cap = 4096 + (size_t)l->ntracks * 400, n = 0;
    char *b = malloc(cap);
    if (!b) return;
    n += (size_t)snprintf(b, cap, "# Mixtape library cache v1\n");
    for (int i = 0; i < l->nm3u; i++) {
        if (cap - n < 2048) { cap *= 2; char *nb = realloc(b, cap); if (!nb) break; b = nb; }
        n += (size_t)snprintf(b + n, cap - n, "#m3u\t%s\n", l->m3u[i]);
    }
    for (int i = 0; i < l->ntracks; i++) {
        const Track *t = &l->tracks[i];
        char ti[200], ar[170], al[200], aa[170], ge[70];
        clean(ti, sizeof ti, t->title); clean(ar, sizeof ar, t->artist); clean(al, sizeof al, t->album);
        clean(aa, sizeof aa, t->albumartist); clean(ge, sizeof ge, t->genre);
        if (cap - n < 2048) { cap *= 2; char *nb = realloc(b, cap); if (!nb) break; b = nb; }
        n += (size_t)snprintf(b + n, cap - n, "%s\t%lld\t%lld\t%s\t%s\t%s\t%s\t%s\t%d\t%d\t%d\t%d\t%lld\t%d\n", t->path, t->size, t->mtime,
                              ti, ar, al, aa, ge, t->track, t->disc, t->year, t->dur_ms, t->art_off, t->art_len);
    }
    char p[MC_PATH];
    mc_data_path(p, sizeof p, "library.tsv");
    mc_write_file(p, b, n);
    free(b);
}

/* ------------------------------------------------------------------ scanning */
typedef struct { Track *t; int n, cap; char **m3u; int nm3u; } Acc;

static bool is_m3u(const char *name) { const char *e = mc_ext(name); return !mc_strcasecmp(e, "m3u") || !mc_strcasecmp(e, "m3u8"); }

/* what the scan lists: the audio files plus playlist files */
static const char *const *scan_exts(void) {
    static const char *e[24];
    if (!e[0]) {
        int n = 0;
        for (const char *const *x = MIXTAPE_EXTS; *x && n < 20; x++) e[n++] = *x;
        e[n++] = "m3u";
        e[n++] = "m3u8";
        e[n] = NULL;
    }
    return e;
}

/* Vpod's "下载到本地" writes <name>.mp3 plus a small <name>.meta sidecar
 * (title / artist / album, one per line).  Prefer that over filename and
 * folder guesses so downloaded NetEase files keep their real names. */
static bool local_meta_read(const char *path, char *title, int tn, char *artist, int an, char *album, int aln)
{
    char p[MC_PATH];
    if (snprintf(p, sizeof p, "%s", path) >= (int)sizeof p) return false;
    char *dot = strrchr(p, '.'), *slash = strrchr(p, '/');
    if (dot && (!slash || dot > slash)) *dot = 0;
    size_t len = strlen(p);
    if (len + 6 >= sizeof p) return false;
    memcpy(p + len, ".meta", 6);
    FILE *f = fopen(p, "rb"); if (!f) return false;
    char line[256]; bool ok = false;
    for (int i = 0; i < 3 && fgets(line, sizeof line, f); i++) {
        size_t n = strlen(line);
        while (n && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = 0;
        if (i == 0 && title && tn) { snprintf(title, (size_t)tn, "%s", line); ok = line[0] != 0; }
        else if (i == 1 && artist && an) snprintf(artist, (size_t)an, "%s", line);
        else if (i == 2 && album && aln) snprintf(album, (size_t)aln, "%s", line);
    }
    fclose(f);
    return ok;
}

static void add_file(Acc *a, const char *path, const McEntry *e, const char *root) {
    if (a->n >= MAX_TRACKS) return;
    if (a->n == a->cap) { a->cap = a->cap ? a->cap * 2 : 512; a->t = realloc(a->t, sizeof(Track) * (size_t)a->cap); }
    Track *t = &a->t[a->n];
    memset(t, 0, sizeof *t);
    t->path = dup(path);
    t->size = e->size;
    t->mtime = e->mtime;
    if (!cache_get(path, e->size, e->mtime, t)) {
        McTags tg;
        mc_tags_read(path, &tg);
        char name[256], folder[MC_PATH], parent[MC_PATH];
        mc_pretty_name(path, name, sizeof name, true);
        mc_dirname(path, folder, sizeof folder);
        mc_dirname(folder, parent, sizeof parent);
        bool in_root = !mc_strcasecmp(folder, root);
        bool parent_in_root = !mc_strcasecmp(parent, root) || in_root;
        char mt[200] = "", ma[180] = "", mal[200] = "";
        bool mok = local_meta_read(path, mt, (int)sizeof mt, ma, (int)sizeof ma, mal, (int)sizeof mal);
        t->title = dup(mok && mt[0] ? mt : tg.title[0] ? tg.title : name);
        t->album = dup(mok && mal[0] ? mal : tg.album[0] ? tg.album : in_root ? "Unknown album" : mc_basename(folder));
        /* Artist / Album / track.mp3: the folders say who made it */
        t->artist = dup(mok && ma[0] ? ma : tg.artist[0] ? tg.artist : (!tg.album[0] && !parent_in_root) ? mc_basename(parent) : "Unknown artist");
        t->albumartist = dup(tg.albumartist);
        t->genre = dup(tg.genre);
        t->track = tg.track;
        if (!t->track) { const char *b = mc_basename(path); if (isdigit((unsigned char)b[0])) t->track = atoi(b); }
        t->disc = tg.disc;
        t->year = tg.year;
        t->dur_ms = tg.duration_ms;
        t->art_off = tg.art_off;
        t->art_len = tg.art_len;
    }
    a->n++;
    SDL_AtomicSet(&g_found, a->n);
}

static volatile int g_root_blocked;   /* the system refused the music folder itself (permission) */
bool lib_root_blocked(void) { return g_root_blocked != 0; }

static void walk(Acc *a, const char *dir, const char *root, int depth) {
    if (depth > MAX_DEPTH || a->n >= MAX_TRACKS) return;
    McDir d;
    if (depth == 0) {
        g_root_blocked = 0;
#ifdef __vita__
        /* the Vita sometimes refuses ux0:music to homebrew (0x80010001), even "unsafe": say so */
        SceUID h = sceIoDopen(dir);
        if (h >= 0) sceIoDclose(h);
        else if ((unsigned)h == 0x80010001u) g_root_blocked = 1;
#endif
    }
    if (!mc_dir_read(dir, &d, scan_exts(), false)) { mixtape_log("play: scan can't open folder %s", dir); return; }
    if (depth == 0) mixtape_log("play: scan %s: %d entries", dir, d.n);
    for (int i = 0; i < d.n; i++) {
        char p[MC_PATH];
        mc_path_join(p, sizeof p, dir, d.e[i].name);
        if (d.e[i].dir) walk(a, p, root, depth + 1);
        else if (is_m3u(d.e[i].name)) { if (a->nm3u < 500) { a->m3u = realloc(a->m3u, sizeof(char *) * (size_t)(a->nm3u + 1)); a->m3u[a->nm3u++] = dup(p); } }
        else add_file(a, p, &d.e[i], root);
    }
    mc_dir_free(&d);
}

/* ------------------------------------------------------------------ grouping */
static const Library *G;   /* for the sort callbacks */
static const char *sortable(const char *s) {   /* "The Beatles" sorts under B */
    if (!mc_strcasecmp(s, "the") || strncasecmp(s, "the ", 4)) return s;
    return s + 4;
}
static const char *album_key_artist(const Track *t) { return t->albumartist[0] ? t->albumartist : ""; }

static int track_group_cmp(const void *a, const void *b) {
    const Track *x = &G->tracks[*(const int *)a], *y = &G->tracks[*(const int *)b];
    int c = mc_strcasecmp(album_key_artist(x), album_key_artist(y));
    if (c) return c;
    if ((c = mc_strcasecmp(x->album, y->album))) return c;
    if (!x->albumartist[0]) {   /* no album artist: an album is a title within one folder */
        char fx[MC_PATH], fy[MC_PATH];
        mc_dirname(x->path, fx, sizeof fx);
        mc_dirname(y->path, fy, sizeof fy);
        if ((c = strcmp(fx, fy))) return c;
    }
    if (x->disc != y->disc) return x->disc - y->disc;
    if (x->track != y->track) return x->track - y->track;
    return mc_natcmp(mc_basename(x->path), mc_basename(y->path));
}

static bool same_album(const Track *x, const Track *y) {
    if (mc_strcasecmp(album_key_artist(x), album_key_artist(y)) || mc_strcasecmp(x->album, y->album)) return false;
    if (x->albumartist[0]) return true;
    char fx[MC_PATH], fy[MC_PATH];
    mc_dirname(x->path, fx, sizeof fx);
    mc_dirname(y->path, fy, sizeof fy);
    return !strcmp(fx, fy);
}

static int album_cmp(const void *a, const void *b) {
    const Album *x = a, *y = b;
    if (x->mix != y->mix) return x->mix ? 1 : -1;
    int c = mc_natcmp(sortable(x->artist), sortable(y->artist));
    if (c) return c;
    if (x->year != y->year) return x->year - y->year;
    return mc_natcmp(x->title, y->title);
}
static int song_cmp(const void *a, const void *b) {
    const Track *x = &G->tracks[*(const int *)a], *y = &G->tracks[*(const int *)b];
    int c = mc_natcmp(x->title, y->title);
    return c ? c : mc_natcmp(x->artist, y->artist);
}
static int recent_cmp(const void *a, const void *b) {
    const Album *x = &G->albums[*(const int *)a], *y = &G->albums[*(const int *)b];
    return x->added < y->added ? 1 : x->added > y->added ? -1 : 0;
}

static int find_in(const Library *l, const char *path) {
    if (!l->hash || !path) return -1;
    unsigned m = (unsigned)(l->hcap - 1), h = mc_hash(path) & m;
    for (; l->hash[h] >= 0; h = (h + 1) & m)
        if (!strcmp(l->tracks[l->hash[h]].path, path)) return l->hash[h];
    return -1;
}

/* ------------------------------------------------------------------ playlists */
static int path_cmp(const void *a, const void *b) {
    const Track *x = &G->tracks[*(const int *)a], *y = &G->tracks[*(const int *)b];
    char fx[MC_PATH], fy[MC_PATH];
    mc_dirname(x->path, fx, sizeof fx);
    mc_dirname(y->path, fy, sizeof fy);
    int c = strcmp(fx, fy);
    return c ? c : mc_natcmp(mc_basename(x->path), mc_basename(y->path));
}
static int playlist_cmp(const void *a, const void *b) {
    return mc_natcmp(((const Playlist *)a)->name, ((const Playlist *)b)->name);
}

static Playlist *new_playlist(Library *l, int *cap) {
    if (l->nplaylists == *cap) {
        *cap = *cap ? *cap * 2 : 16;
        l->playlists = realloc(l->playlists, sizeof(Playlist) * (size_t)*cap);
    }
    Playlist *p = &l->playlists[l->nplaylists];
    memset(p, 0, sizeof *p);
    return p;
}

/* A track named in an .m3u: exact path first, then ignoring case (the Vita's file system does). */
static int m3u_find(const Library *l, const char *path) {
    int k = find_in(l, path);
    if (k >= 0) return k;
    for (int i = 0; i < l->ntracks; i++) if (!mc_strcasecmp(l->tracks[i].path, path)) return i;
    return -1;
}

/* "a/b/../c/./d" -> "a/c/d", in place */
static void tidy_path(char *p) {
    char *seg[64];
    int n = 0;
    char *start = p;
    char *colon = strchr(p, ':'), *slash = strchr(p, '/');
    if (colon && (!slash || colon < slash)) start = colon + 1;   /* keep "ux0:" */
    bool lead = *start == '/';
    char buf[MC_PATH];
    snprintf(buf, sizeof buf, "%s", start + (lead ? 1 : 0));
    for (char *t = strtok(buf, "/"); t && n < 64; t = strtok(NULL, "/")) {
        if (!strcmp(t, ".")) continue;
        if (!strcmp(t, "..")) { if (n) n--; continue; }
        seg[n++] = t;
    }
    char out[MC_PATH];
    size_t o = 0;
    out[0] = 0;
    for (int i = 0; i < n && o < sizeof out - 1; i++) o += (size_t)snprintf(out + o, sizeof out - o, "%s%s", i ? "/" : "", seg[i]);
    snprintf(start, MC_PATH - (size_t)(start - p), "%s%s", lead ? "/" : "", out);
}

static void m3u_playlist(Library *l, int *cap, const char *file) {
    char *text = mc_read_file(file, NULL, 1 << 20);
    if (!text) return;
    char dir[MC_PATH];
    mc_dirname(file, dir, sizeof dir);
    int *tr = NULL, n = 0, tcap = 0;
    char *s = text;
    if ((unsigned char)s[0] == 0xEF && (unsigned char)s[1] == 0xBB && (unsigned char)s[2] == 0xBF) s += 3;
    for (char *nl; s && *s; s = nl) {
        nl = strchr(s, '\n');
        if (nl) *nl++ = 0;
        while (*s == ' ' || *s == '\t') s++;
        size_t len = strlen(s);
        while (len && (s[len - 1] == '\r' || s[len - 1] == ' ' || s[len - 1] == '\t')) s[--len] = 0;
        if (!len || *s == '#') continue;
        for (char *c = s; *c; c++) if (*c == '\\') *c = '/';
        if (!strncmp(s, "file://", 7)) s += 7;
        char p[MC_PATH];
        if (strchr(s, ':') || s[0] == '/') snprintf(p, sizeof p, "%s", s);
        else mc_path_join(p, sizeof p, dir, s);
        tidy_path(p);
        int k = m3u_find(l, p);
        if (k < 0) continue;
        if (n == tcap) { tcap = tcap ? tcap * 2 : 64; tr = realloc(tr, sizeof(int) * (size_t)tcap); }
        tr[n++] = k;
    }
    free(text);
    if (!n) { free(tr); return; }
    Playlist *pl = new_playlist(l, cap);
    char name[256];
    snprintf(name, sizeof name, "%s", mc_basename(file));
    char *dot = strrchr(name, '.');
    if (dot && dot != name) *dot = 0;
    pl->name = dup(name);
    pl->path = dup(file);
    pl->tracks = tr;
    pl->ntracks = n;
    pl->m3u = true;
    for (int i = 0; i < n; i++) if (l->tracks[tr[i]].mtime > pl->added) pl->added = l->tracks[tr[i]].mtime;
    l->nplaylists++;
}

static int g_plcap;

/* A folder is a playlist when its songs come from two or more albums by two or more artists: a
 * mix put together by copying files. (One artist's loose songs from several albums stay albums.)
 * Its songs are marked, so albums made only of them stay out of the Albums and Artists views. */
static void folder_playlists(Library *l) {
    int n = l->ntracks;
    g_plcap = 0;
    int *ord = malloc(sizeof(int) * (size_t)(n ? n : 1));
    for (int i = 0; i < n; i++) ord[i] = i;
    qsort(ord, (size_t)n, sizeof(int), path_cmp);
    for (int i = 0; i < n;) {
        char dir[MC_PATH], d2[MC_PATH];
        mc_dirname(l->tracks[ord[i]].path, dir, sizeof dir);
        int j = i + 1;
        while (j < n) { mc_dirname(l->tracks[ord[j]].path, d2, sizeof d2); if (strcmp(dir, d2)) break; j++; }
        const Track *f = &l->tracks[ord[i]];
        bool albums = false, artists = false;
        for (int k = i + 1; k < j; k++) {
            const Track *t = &l->tracks[ord[k]];
            if (mc_strcasecmp(t->album, f->album) || mc_strcasecmp(t->albumartist, f->albumartist)) albums = true;
            if (mc_strcasecmp(t->artist, f->artist)) artists = true;
        }
        if (albums && artists && mc_strcasecmp(dir, g_root)) {
            Playlist *pl = new_playlist(l, &g_plcap);
            pl->name = dup(mc_basename(dir));
            pl->path = dup(dir);
            pl->ntracks = j - i;
            pl->tracks = malloc(sizeof(int) * (size_t)pl->ntracks);
            for (int k = i; k < j; k++) {
                pl->tracks[k - i] = ord[k];
                l->tracks[ord[k]].mix = true;
                if (l->tracks[ord[k]].mtime > pl->added) pl->added = l->tracks[ord[k]].mtime;
            }
            l->nplaylists++;
        }
        i = j;
    }
    free(ord);
}

/* after grouping (needs the path index): .m3u files, then everything in name order */
static void make_playlists(Library *l) {
    for (int i = 0; i < l->nm3u; i++) m3u_playlist(l, &g_plcap, l->m3u[i]);
    if (l->nplaylists > 1) qsort(l->playlists, (size_t)l->nplaylists, sizeof(Playlist), playlist_cmp);
}

static void group(Library *l) {
    G = l;
    folder_playlists(l);
    int n = l->ntracks;
    int *ord = malloc(sizeof(int) * (size_t)(n ? n : 1));
    for (int i = 0; i < n; i++) ord[i] = i;
    qsort(ord, (size_t)n, sizeof(int), track_group_cmp);
    l->albums = calloc((size_t)(n ? n : 1), sizeof(Album));
    for (int i = 0; i < n;) {
        int j = i + 1;
        while (j < n && same_album(&l->tracks[ord[i]], &l->tracks[ord[j]])) j++;
        Album *al = &l->albums[l->nalbums];
        const Track *first = &l->tracks[ord[i]];
        al->title = dup(first->album);
        bool one_artist = true;
        for (int k = i + 1; k < j; k++) if (mc_strcasecmp(l->tracks[ord[k]].artist, first->artist)) one_artist = false;
        al->artist = dup(first->albumartist[0] ? first->albumartist : one_artist ? first->artist : "Various artists");
        char folder[MC_PATH];
        mc_dirname(first->path, folder, sizeof folder);
        al->folder = dup(folder);
        al->ntracks = j - i;
        al->tracks = malloc(sizeof(int) * (size_t)al->ntracks);
        al->art_track = -1;
        for (int k = i; k < j; k++) {
            Track *t = &l->tracks[ord[k]];
            al->tracks[k - i] = ord[k];
            if (t->year && !al->year) al->year = t->year;
            if (t->art_len > 0 && al->art_track < 0) al->art_track = ord[k];
            if (t->mtime > al->added) al->added = t->mtime;
        }
        al->mix = true;
        for (int k = i; k < j; k++) if (!l->tracks[ord[k]].mix) al->mix = false;
        l->nalbums++;
        i = j;
    }
    free(ord);
    /* A playlist folder's songs only stay out of Albums / Artists when they're copies of an album
     * that's also there in full (same title and artist). Otherwise they're the only place those
     * songs live, so they show like any album (a library that is all mixes still has artists). */
    for (int a = 0; a < l->nalbums; a++) {
        Album *al = &l->albums[a];
        if (!al->mix) continue;
        bool copy = false;
        for (int b = 0; b < l->nalbums && !copy; b++)
            if (!l->albums[b].mix && !mc_strcasecmp(l->albums[b].title, al->title) && !mc_strcasecmp(l->albums[b].artist, al->artist)) copy = true;
        if (!copy) al->mix = false;
    }
    /* sort albums, then point tracks at their album */
    qsort(l->albums, (size_t)l->nalbums, sizeof(Album), album_cmp);
    for (int a = 0; a < l->nalbums; a++)
        for (int k = 0; k < l->albums[a].ntracks; k++) l->tracks[l->albums[a].tracks[k]].alb = a;
    l->nshown = 0;
    while (l->nshown < l->nalbums && !l->albums[l->nshown].mix) l->nshown++;
    /* artists: consecutive albums by the same album artist (shown albums only) */
    l->artists = calloc((size_t)(l->nalbums > 0 ? l->nalbums : 1), sizeof(Artist));
    for (int a = 0; a < l->nshown;) {
        int b = a + 1;
        while (b < l->nshown && !mc_strcasecmp(l->albums[a].artist, l->albums[b].artist)) b++;
        Artist *ar = &l->artists[l->nartists];
        ar->name = dup(l->albums[a].artist);
        ar->nalbums = b - a;
        ar->albums = malloc(sizeof(int) * (size_t)ar->nalbums);
        for (int k = a; k < b; k++) { ar->albums[k - a] = k; ar->ntracks += l->albums[k].ntracks; l->albums[k].artist_idx = l->nartists; }
        l->nartists++;
        a = b;
    }
    l->songs = malloc(sizeof(int) * (size_t)(n ? n : 1));
    for (int i = 0; i < n; i++) l->songs[i] = i;
    qsort(l->songs, (size_t)n, sizeof(int), song_cmp);
    for (int a = l->nshown; a < l->nalbums; a++) {   /* a mix's songs still lead to their artist */
        l->albums[a].artist_idx = -1;
        for (int k = 0; k < l->nartists; k++) if (!mc_strcasecmp(l->artists[k].name, l->albums[a].artist)) { l->albums[a].artist_idx = k; break; }
    }
    l->recent = malloc(sizeof(int) * (size_t)(l->nalbums ? l->nalbums : 1));
    for (int i = 0; i < l->nshown; i++) l->recent[i] = i;
    qsort(l->recent, (size_t)l->nshown, sizeof(int), recent_cmp);
    l->hcap = 64;
    while (l->hcap < n * 2) l->hcap *= 2;
    l->hash = malloc(sizeof(int) * (size_t)l->hcap);
    for (int i = 0; i < l->hcap; i++) l->hash[i] = -1;
    for (int i = 0; i < n; i++) {
        unsigned h = mc_hash(l->tracks[i].path) & (unsigned)(l->hcap - 1);
        while (l->hash[h] >= 0) h = (h + 1) & (unsigned)(l->hcap - 1);
        l->hash[h] = i;
    }
    make_playlists(l);
}

static int scan_thread(void *arg) {
    (void)arg;
    mc_thread_background();
    cache_load();
    Acc a = { 0 };
    walk(&a, g_root, g_root, 0);
    Library *l = calloc(1, sizeof *l);
    l->tracks = a.t;
    l->ntracks = a.n;
    l->m3u = a.m3u;
    l->nm3u = a.nm3u;
    group(l);
    mixtape_log("play: scan found %d songs under %s", l->ntracks, g_root);
    cache_save(l);
    cache_free();
    g_ready = l;
    SDL_AtomicSet(&g_busy, 0);
    return 0;
}

/* Builds the library straight from library.tsv, without touching the music files, so the
 * library is on screen at once; the background scan then checks it against the card. */
static void load_cached(void) {
    cache_load();
    if (!g_ncache) { cache_free(); return; }
    Library *l = calloc(1, sizeof *l);
    l->tracks = calloc((size_t)g_ncache, sizeof(Track));
    for (int i = 0; i < g_ncache; i++) {
        Track *t = &l->tracks[l->ntracks];
        if (!row_parse(g_cache[i].line, t, &t->size, &t->mtime)) continue;
        t->path = dup(g_cache[i].path);
        l->ntracks++;
    }
    if (g_ncache_m3u) {
        l->m3u = malloc(sizeof(char *) * (size_t)g_ncache_m3u);
        for (int i = 0; i < g_ncache_m3u; i++) l->m3u[l->nm3u++] = dup(g_cache_m3u[i]);
    }
    cache_free();
    group(l);
    g_lib = l;
}

void lib_init(const char *root) {
    snprintf(g_root, sizeof g_root, "%s", root);
    SDL_AtomicSet(&g_busy, 0);
    load_cached();
}

/* The scan found exactly what we already show: same files, same sizes and times. */
static bool same_as_current(const Library *n) {
    if (n->ntracks != g_lib->ntracks || n->nplaylists != g_lib->nplaylists) return false;
    for (int i = 0; i < n->nplaylists; i++)
        if (n->playlists[i].ntracks != g_lib->playlists[i].ntracks || strcmp(n->playlists[i].path, g_lib->playlists[i].path)) return false;
    for (int i = 0; i < n->ntracks; i++) {
        int k = lib_find(n->tracks[i].path);
        if (k < 0 || g_lib->tracks[k].size != n->tracks[i].size || g_lib->tracks[k].mtime != n->tracks[i].mtime) return false;
    }
    return true;
}

void lib_scan(const char *root) {
    if (SDL_AtomicGet(&g_busy)) return;
    if (g_th) { SDL_WaitThread(g_th, NULL); g_th = NULL; }
    snprintf(g_root, sizeof g_root, "%s", root);
    SDL_AtomicSet(&g_found, 0);
    SDL_AtomicSet(&g_busy, 1);
    g_th = SDL_CreateThreadWithStackSize(scan_thread, "mixtape_scan", 256 * 1024, NULL);
    if (!g_th) SDL_AtomicSet(&g_busy, 0);
}

bool lib_poll(void) {
    if (!g_ready) return false;
    if (same_as_current(g_ready)) {   /* nothing changed: keep what's on screen untouched */
        lib_free(g_ready);
        g_ready = NULL;
        if (g_th) { SDL_WaitThread(g_th, NULL); g_th = NULL; }
        return false;
    }
    Library *old = g_lib;
    g_lib = g_ready;
    g_ready = NULL;
    lib_free(old);
    if (g_th) { SDL_WaitThread(g_th, NULL); g_th = NULL; }
    return true;
}

bool lib_scanning(int *found) {
    if (found) *found = SDL_AtomicGet(&g_found);
    return SDL_AtomicGet(&g_busy) != 0;
}

int lib_find(const char *path) { return find_in(g_lib, path); }

const char *lib_album_artist(const Album *a) { return a->artist; }
