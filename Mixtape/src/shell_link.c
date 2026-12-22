/* The Mixtape side of mixtapeshell (see shell_link.h, shell/mixtapeshell_ipc.h and shell/main.c). Mixtape writes
 * the play order and its commands as files (written whole and renamed into place, so the plugin
 * never reads half of one); the plugin answers through a message pipe in memory. */
#include "shell_link.h"
#include "mixtape.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../shell/mixtapeshell_ipc.h"
#include "audio.h"
#include <time.h>

static ShellStatus g_st;
static uint32_t g_seq;
#if defined(__vita__) || defined(MIXTAPE_SHELL_SIM)
static double g_last_read = -10;
#endif

static void path_of(char *out, size_t n, const char *name) {
    char rel[64];
    snprintf(rel, sizeof rel, "shell/%s", name);
    mc_data_path(out, n, rel);
}

static bool write_shell(const char *name, const void *d, size_t n) {
    char dir[MC_PATH], p[MC_PATH];
    mc_data_path(dir, sizeof dir, "shell");
    mc_mkdirs(dir);
    path_of(p, sizeof p, name);
    return mc_write_file(p, d, n);
}

/* ---- the plugin's status pipe (in memory: the plugin never writes to the card) */
#ifdef __vita__
#include <psp2/kernel/threadmgr.h>
SceUID sceKernelOpenMsgPipe(const char *name);   /* (in the SDK's stubs, not its headers) */
int sceKernelCloseMsgPipe(SceUID uid);
static SceUID g_pipe = -1;
static bool pipe_open(void) { if (g_pipe < 0) g_pipe = sceKernelOpenMsgPipe(MIXTAPESHELL_PIPE); return g_pipe >= 0; }
static bool pipe_take(MixtapeShellStatus *m) { return sceKernelTryReceiveMsgPipe(g_pipe, m, sizeof *m, 1, NULL) >= 0; }
static void pipe_close(void) { if (g_pipe >= 0) sceKernelCloseMsgPipe(g_pipe); g_pipe = -1; }
#elif defined(MIXTAPE_SHELL_SIM)
#include <sys/time.h>
/* the desktop test harness's stand-in for the pipe: fixed-size records appended to a file */
static FILE *g_pipe;
static bool pipe_open(void) {
    if (!g_pipe) { char p[MC_PATH]; path_of(p, sizeof p, "pipe.sim"); g_pipe = fopen(p, "rb"); if (g_pipe) fseek(g_pipe, 0, SEEK_END); }
    return g_pipe != NULL;
}
static bool pipe_take(MixtapeShellStatus *m) {
    { char p[MC_PATH]; path_of(p, sizeof p, "mixtape_open"); FILE *t = fopen(p, "a"); if (t) fclose(t); utimes(p, NULL); }   /* (the fake plugin's "Mixtape is reading") */
    long at = ftell(g_pipe);
    if (fread(m, sizeof *m, 1, g_pipe) == 1) return true;
    clearerr(g_pipe); fseek(g_pipe, at, SEEK_SET);
    return false;
}
static void pipe_close(void) { if (g_pipe) fclose(g_pipe); g_pipe = NULL; }
#endif

#if defined(__vita__) || defined(MIXTAPE_SHELL_SIM)
/* The pipe is emptied by a thread of its own, not the interface: mixtapeshell takes a pipe left
 * unread for 0.7 s to mean Mixtape has left (it's frozen behind PS, or closed) and plays out loud.
 * The interface can be busy that long (covers loading while scrolling fast); this thread can't,
 * and it stops only when Mixtape really is frozen or gone. */
#include <SDL.h>
static SDL_mutex *g_rd_mu;
static MixtapeShellStatus g_rd_last;
static bool g_rd_new;
static Uint64 g_rd_ms;   /* when the reader took it from the pipe */
static volatile bool g_rd_run;
/* The heartbeat, kept by the reader on the real clock: the interface's frame clock jumps after
 * it's been busy, and a busy interface once read as a silent plugin (Mixtape took the music back
 * and handed it over again, a hiccup). */
static volatile Uint64 g_beat_ms;   /* when the beat last moved (0: not yet) */

/* the system clock (us since boot): the same in every process, so the plugin's timestamps can be
 * compared with it; and it runs on while Mixtape is frozen behind PS */
static uint64_t sys_us(void) {
#ifdef __vita__
    return (uint64_t)sceKernelGetSystemTimeWide();
#else
    struct timespec ts;   /* (the desktop harness's fake plugin uses this clock too) */
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u;
#endif
}

static int reader(void *arg) {
    (void)arg;
#ifdef __vita__
    /* above the interface and on the audio's core: the interface thread can keep its own core
     * busy past 0.7 s (a slow frame), and a reader waiting behind it would let mixtapeshell start
     * playing over Mixtape's copy */
    sceKernelChangeThreadPriority(0, 0x10000100 - 20);
    sceKernelChangeThreadCpuAffinityMask(0, SCE_KERNEL_CPU_MASK_USER_1);
#endif
    double last_msg = SDL_GetTicks() / 1000.0, pipe_try = -100;   /* (as_time is the interface's frame clock) */
    while (g_rd_run) {
        SDL_Delay(40);   /* (mixtapeshell takes 0.2 s without a read to mean Mixtape has gone) */
        if (aud_held()) continue;   /* Mixtape is back from behind PS, not yet in step: the plugin plays on meanwhile */
        double now = SDL_GetTicks() / 1000.0;
        if (!pipe_open()) {   /* no plugin (yet): look again every couple of seconds */
            if (now - pipe_try < 2) continue;
            pipe_try = now;
            if (!pipe_open()) continue;
        }
        MixtapeShellStatus m, last;
        bool got = false;
        for (int i = 0; i < 32 && pipe_take(&m); i++)   /* everything waiting; the newest wins */
            if (m.magic == MIXTAPESHELL_MAGIC && m.version == MIXTAPESHELL_VERSION) { last = m; got = true; }
        if (!got) {
            if (now - last_msg > 5) { pipe_close(); last_msg = now; }   /* (the plugin may have restarted) */
            continue;
        }
        last_msg = now;
        static bool have_beat;   /* the first message only notes the beat: one left in the pipe from before isn't "alive" */
        static unsigned last_beat;
        if (!have_beat) { have_beat = true; last_beat = last.beat; }
        else if (last.beat != last_beat) { last_beat = last.beat; g_beat_ms = SDL_GetTicks64(); }
        SDL_LockMutex(g_rd_mu);
        g_rd_last = last;
        g_rd_new = true;
        g_rd_ms = SDL_GetTicks64();
        SDL_UnlockMutex(g_rd_mu);
    }
    return 0;
}
#endif

void shell_poll(void) {
#if defined(__vita__) || defined(MIXTAPE_SHELL_SIM)
    if (!g_rd_mu) {
        g_rd_mu = SDL_CreateMutex();
        g_rd_run = true;
        SDL_Thread *th = SDL_CreateThreadWithStackSize(reader, "mixtape_shell", 32 * 1024, NULL);
        if (th) SDL_DetachThread(th);
    }
    double now = as_time();
    if (now - g_last_read < 0.25) return;
    g_last_read = now;
    MixtapeShellStatus last;
    SDL_LockMutex(g_rd_mu);
    bool got = g_rd_new;
    last = g_rd_last;
    Uint64 got_ms = g_rd_ms;
    g_rd_new = false;
    SDL_UnlockMutex(g_rd_mu);
    if (!got) return;
    ShellStatus t;
    memset(&t, 0, sizeof t);
    t.list_id = last.list_id; t.index = last.index; t.state = last.state;
    t.pos_ms = last.pos_ms; t.len_ms = last.len_ms; t.seq = last.seq; t.beat = last.beat;
    last.path[sizeof last.path - 1] = 0;
    snprintf(t.path, sizeof t.path, "%s", last.path);
    t.valid = true;
    /* when the reader took it, on the interface's clock (sh_pos counts on from there): a busy
     * frame may come a while after */
    /* when pos_ms was true, on the interface's clock (sh_pos counts on from there) */
    uint64_t at = (uint64_t)last.at_hi << 32 | last.at_lo, sn = sys_us();
    t.at = at && sn > at ? now - (double)(sn - at) / 1e6 : now - (double)(SDL_GetTicks64() - got_ms) / 1000.0;
    t.sys_at = at;
    g_st = t;
#endif
}

bool shell_alive(void) {
#if defined(__vita__) || defined(MIXTAPE_SHELL_SIM)
    /* 5 s: a plugin that's really gone costs a short gap; a false alarm costs a hiccup */
    return g_st.valid && g_beat_ms && SDL_GetTicks64() - g_beat_ms < 5000;
#else
    return false;
#endif
}
const ShellStatus *shell_status(void) { return &g_st; }

uint32_t shell_send_list(char *const *paths, int n) {
    static uint32_t counter;
    uint32_t id = ((uint32_t)as_ticks_us() ^ (++counter * 2654435761u)) | 1u;
    size_t cap = 32, used = 0;
    for (int i = 0; i < n; i++) cap += strlen(paths[i]) + 1;
    char *b = malloc(cap);
    if (!b) return 0;
    used += (size_t)snprintf(b, cap, "list %u\n", (unsigned)id);
    for (int i = 0; i < n; i++) {
        size_t l = strlen(paths[i]);
        memcpy(b + used, paths[i], l);
        used += l;
        b[used++] = '\n';
    }
    bool ok = write_shell("list.txt", b, used);
    free(b);
    return ok ? id : 0;
}

void shell_send_titles(uint32_t list_id, char *const *titles, char *const *artists, int n) {
    size_t cap = 32;
    for (int i = 0; i < n; i++) cap += strlen(titles[i]) + strlen(artists[i]) + 2;
    char *b = malloc(cap);
    if (!b) return;
    size_t used = (size_t)snprintf(b, cap, "titles %u\n", (unsigned)list_id);
    for (int i = 0; i < n; i++) {
        for (int f = 0; f < 2; f++) {
            for (const char *c = f ? artists[i] : titles[i]; *c; c++)
                b[used++] = *c == '\t' || *c == '\n' || *c == '\r' ? ' ' : *c;
            b[used++] = f ? '\n' : '\t';
        }
    }
    write_shell("titles.txt", b, used);
    free(b);
}

uint32_t shell_send_want(uint32_t list_id, int index, int start_ms, bool play, int repeat) {
    if (!g_seq) g_seq = ((uint32_t)as_ticks_us() * 2246822519u) | 1u;   /* differs from a previous run's */
    uint32_t seq = ++g_seq;
    char b[128];
    int n = snprintf(b, sizeof b, "want %u %u %d %d %d %d\n", (unsigned)seq, (unsigned)list_id, index, start_ms, play ? 1 : 0, repeat);
    write_shell("want.txt", b, (size_t)n);
    mixtape_log("play: plugin <- %s", b);
    return seq;
}

char **shell_read_list(int *n, uint32_t *id) {
    *n = 0;
    char p[MC_PATH];
    path_of(p, sizeof p, "list.txt");
    char *b = mc_read_file(p, NULL, 4 * 1024 * 1024);
    if (!b) return NULL;
    unsigned lid = 0;
    if (sscanf(b, "list %u", &lid) != 1) { free(b); return NULL; }
    *id = lid;
    int cap = 0;
    char **out = NULL;
    char *save = NULL;
    strtok_r(b, "\n", &save);   /* the header */
    for (char *line = strtok_r(NULL, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        char *cr = strchr(line, '\r');
        if (cr) *cr = 0;
        if (!line[0]) continue;
        if (*n == cap) { cap = cap ? cap * 2 : 256; out = realloc(out, sizeof(char *) * (size_t)cap); }
        out[(*n)++] = strdup(line);
    }
    free(b);
    return out;
}

/* Where the plugin is now, from its last report and the system clock (which ran on while Mixtape was
 * frozen); -1 if there's no timed report. */
double shell_pos_now(void) {
#if defined(__vita__) || defined(MIXTAPE_SHELL_SIM)
    if (!g_st.valid || !g_st.sys_at) return -1;
    uint64_t n = sys_us();
    double p = g_st.pos_ms / 1000.0 + (g_st.state == 1 && n > g_st.sys_at ? (double)(n - g_st.sys_at) / 1e6 : 0);
    return p;
#else
    return -1;
#endif
}
