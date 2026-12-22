/* Queue + now playing. The queue holds paths (so it outlives a library rescan); `order` maps play
 * position to queue slot, and is a shuffled permutation while shuffle is on.
 *
 * Two engines play it. Mixtape's own (audio.c) stops when Mixtape is left or closed. mixtapeshell, the
 * plugin inside SceShell (shell/main.c), keeps going: when it's running and "Keep playing
 * outside Mixtape" is on, the play order goes to the plugin, every play / pause / skip / seek is
 * sent to it, and what it reports (the song it moved on to, where it is) comes back here. Mixtape
 * opening while the plugin plays picks up its queue rather than restarting anything.
 *
 * While Mixtape runs, Mixtape plays its own copy of the same song in step with the plugin (same song,
 * same place, same play / pause), and the plugin plays silently: it goes quiet by itself while Mixtape
 * keeps emptying its status pipe (the Vita alone doesn't silence it: a theme's music can push it
 * onto the main port, which the Vita never silences). Leaving or closing Mixtape freezes Mixtape's copy;
 * the pipe stops being emptied, and the plugin, already at the same place, is heard instead. */
#include "player.h"
void mixtape_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));   /* main.c */
#include "audio.h"
#include "decoders.h"
#include "library.h"
#include "mc.h"
#include "shell_link.h"
#include "netease.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char **g_q;
static int g_n, g_cap;
static int *g_order;
static int g_pos;            /* index into g_order */
static bool g_shuffle;
static int g_repeat;
static NowInfo g_now;
static bool g_changed, g_loaded;
static bool g_dirty;          /* the queue changed since it was last written */
static unsigned g_rng = 0x9E3779B9u;

/* the plugin engine */
static bool g_outside = true;   /* the setting: play through the plugin when it's there */
static bool g_shell;            /* the plugin is the engine now */
static uint32_t g_sh_list;      /* the play order it has (0: none sent yet) */
static bool g_sh_dirty = true;  /* the order changed since it was sent */
static uint32_t g_sh_seq;       /* the last command sent */
static bool g_sh_play;          /* what that command asked for */
static double g_sh_pos, g_sh_at;   /* where it asked to be, and when */
static bool g_sh_failed;        /* it said nothing in the queue would play */
static double g_sh_len;         /* the song's length (the plugin can't tell an MP3's without reading it all) */
static char g_mir_path[512];    /* the song Mixtape's own in-step copy has open ("" = none) */
static int g_mir_off;           /* reports in a row where Mixtape's copy and the plugin disagree */
static double g_sh_asked = -1;  /* where the last command asked the plugin to start (-1: carry on) */

static unsigned rnd(void) { g_rng ^= g_rng << 13; g_rng ^= g_rng >> 17; g_rng ^= g_rng << 5; return g_rng; }

static void clear(void) {
    for (int i = 0; i < g_n; i++) free(g_q[i]);
    g_n = 0;
    g_pos = 0;
    g_sh_dirty = true;
}

static void reserve(int n) {
    if (n <= g_cap) return;
    g_cap = n + 64;
    g_q = realloc(g_q, sizeof(char *) * (size_t)g_cap);
    g_order = realloc(g_order, sizeof(int) * (size_t)g_cap);
}

/* Shuffled order with `first` at the front (or a plain order when shuffle is off). */
static void make_order(int first) {
    g_sh_dirty = true;
    for (int i = 0; i < g_n; i++) g_order[i] = i;
    if (!g_shuffle) { g_pos = AS_CLAMP(first, 0, AS_MAX(0, g_n - 1)); return; }
    for (int i = g_n - 1; i > 0; i--) { int j = (int)(rnd() % (unsigned)(i + 1)); int t = g_order[i]; g_order[i] = g_order[j]; g_order[j] = t; }
    if (first >= 0)
        for (int i = 0; i < g_n; i++) if (g_order[i] == first) { g_order[i] = g_order[0]; g_order[0] = first; break; }
    g_pos = 0;
}

static void fill_info(const char *path) {
    memset(&g_now, 0, sizeof g_now);
    snprintf(g_now.path, sizeof g_now.path, "%s", path);
    snprintf(g_now.art_key, sizeof g_now.art_key, "%s", path);
    int t = lib_find(path);
    if (t >= 0) {
        const Track *tr = &g_lib->tracks[t];
        snprintf(g_now.title, sizeof g_now.title, "%s", tr->title);
        snprintf(g_now.artist, sizeof g_now.artist, "%s", tr->artist);
        snprintf(g_now.album, sizeof g_now.album, "%s", tr->album);
        g_now.year = tr->year;
        const Album *al = &g_lib->albums[tr->alb];
        /* the album's art (some albums carry it on one track only) */
        int at = al->art_track >= 0 ? al->art_track : al->tracks[0];
        snprintf(g_now.art_key, sizeof g_now.art_key, "%s", g_lib->tracks[at].path);
        return;
    }
    McTags tg;   /* a file outside the library (Folders view) */
    mc_tags_read(path, &tg);
    if (ns_online_metadata(path, g_now.title, sizeof g_now.title, g_now.artist, sizeof g_now.artist, g_now.album, sizeof g_now.album)) {
        g_now.year = tg.year;
        return;
    }
    char name[192], folder[MC_PATH];
    mc_pretty_name(path, name, sizeof name, true);
    mc_dirname(path, folder, sizeof folder);
    snprintf(g_now.title, sizeof g_now.title, "%s", tg.title[0] ? tg.title : name);
    snprintf(g_now.artist, sizeof g_now.artist, "%s", tg.artist[0] ? tg.artist : "Unknown artist");
    snprintf(g_now.album, sizeof g_now.album, "%s", tg.album[0] ? tg.album : mc_basename(folder));
    g_now.year = tg.year;
}

static double hint_len(const char *path) {
    int t = lib_find(path);
    return t >= 0 && g_lib->tracks[t].dur_ms > 0 ? g_lib->tracks[t].dur_ms / 1000.0 : 0;
}

/* ------------------------------------------------------------------ the plugin engine */
/* The length of a song the plugin plays: the library's, or Mixtape's own decoder's estimate (it reads
 * the MP3's header, not the whole file). */
static double probe_len(const char *path) {
    double len = hint_len(path);
    if (len > 0) return len;
    const char *e = mc_ext(path);
    if (mc_strcasecmp(e, "mp3") && mc_strcasecmp(e, "flac") && mc_strcasecmp(e, "wav")) return 0;
    Dec *d = dec_open(path);
    if (!d) return 0;
    len = d->length;
    d->close(d);
    return len > 0 ? len : 0;
}
static void sh_song(void) { fill_info(g_q[g_order[g_pos]]); g_sh_len = probe_len(g_now.path); }

static bool sh_caught_up(void) {
    const ShellStatus *st = shell_status();
    return st->valid && st->seq == g_sh_seq && st->list_id == g_sh_list;
}
static double sh_pos(void) {
    const ShellStatus *st = shell_status();
    double p = sh_caught_up() ? st->pos_ms / 1000.0 + (st->state == 1 ? as_time() - st->at : 0)
                              : g_sh_pos + (g_sh_play ? as_time() - g_sh_at : 0);
    double len = sh_caught_up() && st->len_ms > 0 ? st->len_ms / 1000.0 : g_sh_len;
    if (len > 0 && p > len) p = len;
    return p < 0 ? 0 : p;
}
static bool sh_playing(void) { return sh_caught_up() ? shell_status()->state == 1 : g_sh_play; }

/* the names the quick menu shows, in play order */
static void sh_send_titles(void) {
    char **t = malloc(sizeof(char *) * (size_t)(g_n ? g_n : 1)), **a = malloc(sizeof(char *) * (size_t)(g_n ? g_n : 1));
    char *buf = malloc((size_t)(g_n ? g_n : 1) * 256);
    if (t && a && buf) {
        for (int i = 0; i < g_n; i++) {
            t[i] = buf + (size_t)i * 256;
            a[i] = t[i] + 160;
            pl_info_at(i, t[i], 160, a[i], 96);
        }
        shell_send_titles(g_sh_list, t, a, g_n);
    }
    free(t); free(a); free(buf);
}

/* Tells the plugin to play index (from seconds in; -1 = carry on with the song if it's the same) */
static void sh_send(int index, double from, bool play) {
    double keep = from < 0 ? sh_pos() : from;
    if (g_sh_dirty || !g_sh_list) {
        char **paths = malloc(sizeof(char *) * (size_t)(g_n ? g_n : 1));
        if (!paths) return;
        for (int i = 0; i < g_n; i++) paths[i] = g_q[g_order[i]];
        g_sh_list = shell_send_list(paths, g_n);
        free(paths);
        if (g_sh_list) sh_send_titles();
        g_sh_dirty = false;
    }
    g_sh_seq = shell_send_want(g_sh_list, index, from < 0 ? -1 : (int)(from * 1000), play, g_repeat);
    g_sh_asked = from;
    g_mir_off = 0;   /* a new position: earlier disagreements don't count */
    g_sh_play = play;
    g_sh_pos = keep;
    g_sh_at = as_time();
    g_sh_failed = false;
}

/* Mixtape's own copy, kept in step with the plugin: what's heard while Mixtape runs (screen off
 * included); the plugin keeps time silently meanwhile. */
static void mirror_sync(void) {
    if (!g_loaded) { if (g_mir_path[0]) { aud_unload(); g_mir_path[0] = 0; } return; }
    bool want = sh_playing();
    double pos = sh_pos();
    if (strcmp(g_mir_path, g_now.path)) {   /* a new song: open it where the plugin is */
        snprintf(g_mir_path, sizeof g_mir_path, "%s", g_now.path);   /* (even if it fails: no retry every frame) */
        if (!aud_load(g_now.path, pos, want, g_sh_len)) mixtape_log("play: Mixtape's own copy can't open %s", g_now.path);
        return;
    }
    if (!aud_loaded()) return;
    aud_take_ended();   /* (the plugin moves on to the next song; Mixtape's copy just waits for it) */
    if (aud_playing() != want) {
        mixtape_log("play: Mixtape's copy %s to match the plugin", want ? "resumed" : "paused");
        aud_set_playing(want);
    }
    if (want && sh_caught_up()) {
        /* catch up only on a real gap (Mixtape was frozen a while, or a seek went astray), seen in
         * three reports in a row: the plugin's reports are up to half a second old, and one
         * read late (a busy frame while scrolling) looks like a gap that isn't there; each
         * correction is heard as a jump */
        static unsigned beat;
        const ShellStatus *st = shell_status();
        if (st->beat != beat) {
            beat = st->beat;
            if (g_sh_asked >= 0) {   /* the first report since a seek: did it start where asked? */
                double got = st->pos_ms / 1000.0;
                if (got < g_sh_asked - 2 || got > g_sh_asked + 4)
                    mixtape_log("play: asked the plugin for %.1f s, it started at %.1f s", g_sh_asked, got);
                g_sh_asked = -1;
            }
            double d = aud_position() - pos;
            g_mir_off = d > 1.5 || d < -1.5 ? g_mir_off + 1 : 0;
            if (g_mir_off >= 3) {
                if (d > 0) {
                    /* Mixtape's copy is ahead: the plugin fell behind (its buffer is short, and a card
                     * read can stall for seconds while covers load). Mixtape's copy is what's heard:
                     * the plugin, silent meanwhile, is moved to it instead of Mixtape jumping back. */
                    mixtape_log("play: the plugin fell behind Mixtape's copy (%.1f s): moved it", d);
                    sh_send(g_pos, aud_position(), true);
                } else {
                    mixtape_log("play: Mixtape's copy caught up with the plugin (%.1f s off)", d);
                    aud_seek(pos);
                }
                g_mir_off = 0;
            }
        }
    }
}

/* (the queue's order or contents changed: the plugin carries on with the same song) */
static void sh_resync(void) { if (g_shell && g_loaded) sh_send(g_pos, -1, sh_playing()); }

/* Starts the track at play position p; skips files that won't open (up to the whole queue). */
static void start_at(int p, double from, bool play) {
    if (g_shell) {   /* the plugin opens it (and skips what won't play) */
        if (!g_n) return;
        g_pos = ((p % g_n) + g_n) % g_n;
        sh_send(g_pos, from, play);
        sh_song();
        g_loaded = true;
        g_changed = true;
        g_mir_path[0] = 0;   /* Mixtape's copy reopens the song right away */
        mirror_sync();
        return;
    }
    for (int tries = 0; tries < g_n; tries++) {
        int pp = ((p + tries) % g_n + g_n) % g_n;
        const char *path = g_q[g_order[pp]];
        if (aud_load(path, from, play, hint_len(path))) {
            g_pos = pp;
            fill_info(path);
            g_loaded = true;
            g_changed = true;
            return;
        }
        from = 0;
    }
    aud_unload();
    g_loaded = false;
    g_changed = true;
    mixtape_log("play: none of the %d files in the queue would open", g_n);
    as_toast_show(AS_TOAST_ERROR, "Can't play these files");
}

void pl_init(void) { aud_init(); }
void pl_shutdown(void) { pl_save(); aud_shutdown(); }

void pl_play(const char *const *paths, int n, int start, bool shuffle) {
    if (n <= 0) return;
    g_sh_dirty = true;
    clear();
    reserve(n);
    for (int i = 0; i < n; i++) g_q[i] = strdup(paths[i]);
    g_n = n;
    g_shuffle = shuffle;
    make_order(start);
    start_at(g_pos, 0, true);
    g_dirty = true;
}

static void insert_at(int pos_in_order, const char *path) {
    reserve(g_n + 1);
    g_q[g_n] = strdup(path);
    for (int i = g_n; i > pos_in_order; i--) g_order[i] = g_order[i - 1];
    g_order[pos_in_order] = g_n;
    g_n++;
}

void pl_play_next(const char *path) {
    if (!g_n) { const char *p[1] = { path }; pl_play(p, 1, 0, false); return; }
    insert_at(g_pos + 1, path);
    g_dirty = g_sh_dirty = true;
    sh_resync();
}

void pl_add(const char *path) {
    if (!g_n) { const char *p[1] = { path }; pl_play(p, 1, 0, false); return; }
    insert_at(g_n, path);
    g_dirty = g_sh_dirty = true;
    sh_resync();
}

void pl_jump(int i) { if (i >= 0 && i < g_n) start_at(i, 0, true); }

void pl_toggle(void) {
    if (!g_loaded) { if (g_n) start_at(g_pos, 0, true); return; }
    if (g_shell) { sh_send(g_pos, -1, !sh_playing()); mirror_sync(); return; }
    aud_set_playing(!aud_playing());
}

void pl_next(void) {
    if (!g_n) return;
    int p = g_pos + 1;
    if (p >= g_n) {
        if (g_repeat == REPEAT_OFF) {   /* the end: stop on the first track, ready to play again */
            if (g_shuffle) make_order(-1);
            start_at(0, 0, false);
            return;
        }
        if (g_shuffle) make_order(-1);
        p = 0;
    }
    start_at(p, 0, true);
}

void pl_prev(void) {
    if (!g_n) return;
    if (pl_pos() > 3.0 || g_pos == 0) {
        if (g_shell) { sh_send(g_pos, 0, true); if (aud_loaded()) aud_seek(0); return; }   /* (Mixtape's copy too) */
        aud_seek(0); if (!aud_playing()) aud_set_playing(true); return;
    }
    start_at(g_pos - 1, 0, true);
}

void pl_seek(double s) {
    mixtape_log("play: seek to %.1f s (from %.1f)", s, pl_pos());
    if (g_shell) {
        if (!g_loaded) return;
        sh_send(g_pos, s < 0 ? 0 : s, sh_playing());
        if (aud_loaded()) { aud_seek(s < 0 ? 0 : s); mixtape_log("play: Mixtape's copy is at %.1f s", aud_position()); }   /* Mixtape's copy jumps at once */
        return;
    }
    aud_seek(s);
}

void pl_set_shuffle(bool on) {
    if (on == g_shuffle) return;
    int cur = g_n ? g_order[g_pos] : -1;
    g_shuffle = on;
    if (!g_n) return;
    make_order(cur);
    if (!on) g_pos = cur;
    g_dirty = true;
    sh_resync();
}

void pl_cycle_repeat(void) { g_repeat = (g_repeat + 1) % 3; sh_resync(); }

/* Moves playback between Mixtape's own audio and the plugin, keeping the song and the place. */
static void switch_engine(bool to_shell) {
    if (to_shell) {
        const ShellStatus *st = shell_status();
        if (st->state != 0 && st->index >= 0) {   /* the plugin is already playing: pick up its queue */
            int n = 0;
            uint32_t id = 0;
            char **paths = shell_read_list(&n, &id);
            if (paths && id == st->list_id && st->index < n) {
                aud_unload();
                g_mir_path[0] = 0;
                clear();
                reserve(n);
                for (int i = 0; i < n; i++) { g_q[i] = paths[i]; g_order[i] = i; }
                free(paths);
                g_n = n;
                g_pos = st->index;
                g_shell = true;
                g_sh_list = id; g_sh_dirty = false;
                g_sh_seq = st->seq;
                g_sh_play = st->state == 1;
                g_sh_pos = st->pos_ms / 1000.0; g_sh_at = as_time();
                sh_song();
                g_loaded = true;
                g_changed = true;
                g_dirty = true;
                mixtape_log("play: picked up the plugin's queue (%d songs, at %d)", n, g_pos);
                return;
            }
            for (int i = 0; i < n; i++) free(paths[i]);
            free(paths);
        }
        bool was = g_loaded, playing = pl_playing();
        double pos = pl_pos();
        aud_unload();
        g_mir_path[0] = 0;
        g_shell = true;
        g_sh_dirty = true;
        g_loaded = false;
        mixtape_log("play: playing through the plugin");
        if (was) start_at(g_pos, pos, playing);
    } else {
        bool was = g_loaded, playing = pl_playing();
        double pos = pl_pos();
        if (shell_alive() && g_loaded) sh_send(g_pos, -1, false);   /* (the setting was turned off: quiet it) */
        g_shell = false;
        g_loaded = false;
        g_mir_path[0] = 0;
        aud_unload();
        mixtape_log("play: playing in Mixtape");
        if (was) start_at(g_pos, pos, playing);
    }
}

void pl_set_outside(bool on) { g_outside = on; }

/* Mixtape went behind PS (or came back). It keeps running (bg.c): with the plugin playing out
 * there, Mixtape's own copy goes quiet until it's back in front (pl_tick rejoins it); without the
 * plugin it's the one playing, unless the setting says music stops when you leave. */
void pl_background(bool bg) {
    if (!bg || !g_loaded) return;
    if (g_shell) aud_hold();
    else if (!g_outside && pl_playing()) { pl_toggle(); mixtape_log("play: paused on leaving (the setting is off)"); }
}
bool pl_outside(void) { return g_shell; }

void pl_tick(void) {
    shell_poll();
    aud_prefer_bgm(!shell_alive());
    if (aud_held()) {   /* back from behind PS (or the lock screen) */
        double at = g_shell ? shell_pos_now() : -1, len = pl_len();
        if (at >= 0 && aud_loaded() && (len <= 0 || at < len - 0.5)) {
            aud_seek(at + 0.05);   /* (the seek itself takes a moment) */
            mixtape_log("play: back in Mixtape: its copy rejoined the plugin at %.1f s", at);
        } else if (g_shell && aud_loaded()) {   /* (its buffer is stale: reopened from the plugin's next report) */
            mixtape_log("play: back in Mixtape: the plugin has moved on, following it");
            aud_unload();
            g_mir_path[0] = 0;
        }
        g_mir_off = 0;
        aud_release();
    }
    bool want = g_outside && shell_alive();
    if (want != g_shell) switch_engine(want);
    if (g_shell) {
        /* follow the plugin: it moves on to the next song by itself */
        const ShellStatus *st = shell_status();
        if (sh_caught_up()) {
            if (st->index >= 0 && st->index < g_n && st->index != g_pos) {
                g_pos = st->index;
                sh_song();
                g_changed = true;
            } else if (st->index < 0 && st->state == 0 && g_loaded && !g_sh_failed) {
                g_sh_failed = true;
                as_toast_show(AS_TOAST_ERROR, "Can't play these files (the system player plays MP3, FLAC and WAV)");
            }
        }
        mirror_sync();
        return;
    }
    if (!aud_take_ended()) return;
    if (g_repeat == REPEAT_ONE) start_at(g_pos, 0, true);
    else pl_next();
}

bool pl_active(void) { return g_loaded; }
bool pl_playing(void) { return g_loaded && (g_shell ? sh_playing() : aud_playing()); }
bool pl_shuffle(void) { return g_shuffle; }
int pl_repeat(void) { return g_repeat; }
double pl_pos(void) { return !g_loaded ? 0 : g_shell ? sh_pos() : aud_position(); }
double pl_len(void) {
    if (!g_loaded) return 0;
    if (g_shell) { const ShellStatus *st = shell_status(); return sh_caught_up() && st->len_ms > 0 ? st->len_ms / 1000.0 : g_sh_len; }
    return aud_length();
}
const NowInfo *pl_now(void) { return &g_now; }
int pl_count(void) { return g_n; }
int pl_index(void) { return g_pos; }
const char *pl_path_at(int i) { return i >= 0 && i < g_n ? g_q[g_order[i]] : NULL; }
void pl_refresh_info(void) { if (g_loaded) { fill_info(g_now.path); g_changed = true; } }
bool pl_take_changed(void) { bool c = g_changed; g_changed = false; return c; }

void pl_info_at(int i, char *title, int tn, char *artist, int an) {
    const char *p = pl_path_at(i);
    title[0] = artist[0] = 0;
    if (!p) return;
    int t = lib_find(p);
    if (t >= 0) {
        snprintf(title, (size_t)tn, "%s", g_lib->tracks[t].title);
        snprintf(artist, (size_t)an, "%s", g_lib->tracks[t].artist);
    } else {
        mc_pretty_name(p, title, (size_t)tn, true);
        char folder[MC_PATH];
        mc_dirname(p, folder, sizeof folder);
        snprintf(artist, (size_t)an, "%s", mc_basename(folder));
        ns_online_metadata(p, title, tn, artist, an, NULL, 0);
    }
}

/* queue.txt: "pos <play position> <seconds>", "flags <shuffle> <repeat>", then "order slot path" lines */
/* pos.txt is tiny and written often; queue.txt (every path) only when the queue changed */
void pl_save_pos(void) {
    if (g_dirty) { pl_save(); return; }
    char p[MC_PATH], b[96];
    mc_data_path(p, sizeof p, "pos.txt");
    int n = snprintf(b, sizeof b, "pos %d %.1f\nflags %d %d\n", g_pos, pl_pos(), g_shuffle, g_repeat);
    mc_write_file(p, b, (size_t)n);
}

void pl_save(void) {
    g_dirty = false;
    char p[MC_PATH];
    mc_data_path(p, sizeof p, "pos.txt");
    remove(p);   /* queue.txt carries the position too */
    mc_data_path(p, sizeof p, "queue.txt");
    size_t cap = 256 + (size_t)g_n * (MC_PATH + 16), n = 0;
    char *b = malloc(cap);
    if (!b) return;
    n += (size_t)snprintf(b + n, cap - n, "pos %d %.1f\nflags %d %d\n", g_pos, pl_pos(), g_shuffle, g_repeat);
    for (int i = 0; i < g_n && n < cap - MC_PATH - 16; i++) n += (size_t)snprintf(b + n, cap - n, "%d\t%s\n", g_order[i], g_q[g_order[i]]);
    mc_write_file(p, b, n);
    free(b);
}

void pl_restore(bool play) {
    char p[MC_PATH];
    mc_data_path(p, sizeof p, "queue.txt");
    char *b = mc_read_file(p, NULL, 4 * 1024 * 1024);
    if (!b) return;
    int pos = 0, sh = 0, rep = 0;
    double sec = 0;
    clear();
    for (char *line = strtok(b, "\n"); line; line = strtok(NULL, "\n")) {
        if (!strncmp(line, "pos ", 4)) sscanf(line + 4, "%d %lf", &pos, &sec);
        else if (!strncmp(line, "flags ", 6)) sscanf(line + 6, "%d %d", &sh, &rep);
        else {
            char *tab = strchr(line, '\t');
            if (!tab) continue;   /* missing files are skipped when they come up, not stat'ed here */
            reserve(g_n + 1);
            g_q[g_n] = strdup(tab + 1);
            g_order[g_n] = g_n;   /* stored in play order already */
            g_n++;
        }
    }
    free(b);
    mc_data_path(p, sizeof p, "pos.txt");
    char *q = mc_read_file(p, NULL, 1024);
    if (q) {
        for (char *line = strtok(q, "\n"); line; line = strtok(NULL, "\n")) {
            if (!strncmp(line, "pos ", 4)) sscanf(line + 4, "%d %lf", &pos, &sec);
            else if (!strncmp(line, "flags ", 6)) sscanf(line + 6, "%d %d", &sh, &rep);
        }
        free(q);
    }
    g_shuffle = sh != 0;
    g_repeat = AS_CLAMP(rep, 0, 2);
    if (!g_n) return;
    start_at(AS_CLAMP(pos, 0, g_n - 1), sec, play);
}
