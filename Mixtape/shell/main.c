/* mixtapeshell: Mixtape's player inside SceShell.
 *
 * SceShell (the home screen and system software) runs all the time: when an app is left with
 * PS, when it's closed, while the screen is locked. Music played from here keeps going through
 * all of that (a game may mute it while it runs; it comes back on the LiveArea). Mixtape is the
 * remote: it builds the queue and tells this plugin what to play; this plugin plays it, moves on
 * to the next song by itself, and reports back.
 *
 * Loaded by taiHEN under *main in ur0:tai/config.txt. Mixtape writes two small files in
 * ux0:data/Mixtape/shell/ (each written whole and renamed into place), which this plugin only reads:
 *
 *   list.txt    "list <id>" then one path per line, in play order
 *   want.txt    "want <seq> <list id> <index> <start ms> <play 0/1> <repeat 0/1/2>"
 *               acted on once per new seq. start ms -1 = keep the song going if it's the same
 *               one (a new order after shuffle, play / pause, repeat). repeat: off / all / one.
 *   titles.txt  "titles <list id>" then "title<TAB>artist" per line, in the same order as
 *               list.txt (for the quick menu; read one line at a time, when a song starts)
 *
 * What it's doing goes back to Mixtape through a message pipe in memory (mixtapeshell_ipc.h).
 *
 * The quick menu (hold PS, anywhere) gets the song and previous / play / next, through
 * QuickMenuReborn, a separate plugin, if it's installed. Its functions are looked up while running
 * (not linked), so this plugin loads and plays the same without it, in any order in config.txt.
 * Its buttons act here directly; Mixtape, if it's open, follows (the status shows the change).
 *
 * THIS PLUGIN NEVER WRITES TO THE MEMORY CARD. It runs all the time, including while VitaShell
 * lends the card to a computer over USB, and two writers on one card corrupt its filesystem (that
 * happened with an early version that wrote a status file). The one exception is a debug log,
 * written only if ux0:data/Mixtape/shell/debug exists when the plugin starts; never leave that file
 * there while using USB.
 *
 * Plays MP3, FLAC and 16-bit WAV (other files in the queue are skipped). Kept small and
 * careful: SceShell crashing takes the home screen with it. No C library (a user plugin gets only
 * the system's own), two threads, memory from blocks of its own. */
#include <psp2/audioout.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/modulemgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <taihen.h>
#include "mixtapeshell_ipc.h"

/* the system's background music arbitration (SceAppMgr stub; not in the SDK's headers): the Music
 * app takes the BGM port this way, and the home screen's own music (a theme's) steps aside */
int sceAppMgrAcquireBgmPortWithPriority(int priority);
int sceAppMgrReleaseBgmPort(void);

#define DIR       "ux0:data/Mixtape/shell"
#define LIST_PATH DIR "/list.txt"
#define WANT_PATH DIR "/want.txt"
#define TITLES_PATH DIR "/titles.txt"
#define DEBUG_FLAG DIR "/debug"
#define LOG_PATH  DIR "/log.txt"
#define GRAIN     1024
#define RING      32768            /* frames, a power of two: about 0.7 s decoded ahead (128 KB) */
#define ARENA     (2 * 1024 * 1024)
#define LIST_MAX  (4 * 1024 * 1024)

/* ------------------------------------------------------------------ what the compiler and the decoders need */
void *memcpy(void *d, const void *s, size_t n) { return sceClibMemcpy(d, s, n); }
void *memmove(void *d, const void *s, size_t n) { return sceClibMemmove(d, s, n); }
void *memset(void *d, int c, size_t n) { return sceClibMemset(d, c, n); }
int memcmp(const void *a, const void *b, size_t n) {
    const uint8_t *x = a, *y = b;
    for (size_t i = 0; i < n; i++) if (x[i] != y[i]) return x[i] - y[i];
    return 0;
}
size_t strlen(const char *s) { size_t n = 0; while (s[n]) n++; return n; }

/* Decoder memory: one block, handed out from the bottom and emptied for each song (the decoders
 * ask for a few buffers when a song opens and nothing after). */
static uint8_t *g_arena;
static size_t g_arena_size, g_used, g_last;
static void arena_reset(void) { g_used = g_last = 0; }
static void *arena_alloc(size_t sz, void *u) {
    (void)u;
    sz = (sz + 15) & ~(size_t)15;
    if (!g_arena || g_used + sz + 16 > g_arena_size) return NULL;
    uint8_t *p = g_arena + g_used + 16;
    *(size_t *)(p - 16) = sz;
    g_last = g_used;
    g_used += sz + 16;
    return p;
}
static void *arena_realloc(void *p, size_t sz, void *u) {
    if (!p) return arena_alloc(sz, u);
    size_t old = *(size_t *)((uint8_t *)p - 16);
    if ((uint8_t *)p - 16 == g_arena + g_last) {   /* the newest one: grow it where it is */
        size_t nsz = (sz + 15) & ~(size_t)15;
        if (g_last + 16 + nsz > g_arena_size) return NULL;
        *(size_t *)((uint8_t *)p - 16) = nsz;
        g_used = g_last + 16 + nsz;
        return p;
    }
    void *q = arena_alloc(sz, u);
    if (q) sceClibMemcpy(q, p, old < sz ? old : sz);
    return q;
}
static void arena_free(void *p, void *u) { (void)p; (void)u; }

#define DR_MP3_IMPLEMENTATION
#define DR_MP3_NO_STDIO
#define DR_MP3_NO_SIMD
#define DRMP3_ASSERT(e) ((void)0)
#define DRMP3_COPY_MEMORY(d, s, n) sceClibMemcpy((d), (s), (n))
#define DRMP3_MOVE_MEMORY(d, s, n) sceClibMemmove((d), (s), (n))
#define DRMP3_ZERO_MEMORY(p, n) sceClibMemset((p), 0, (n))
#define DRMP3_MALLOC(sz) arena_alloc((sz), NULL)
#define DRMP3_REALLOC(p, sz) arena_realloc((p), (sz), NULL)
#define DRMP3_FREE(p) arena_free((p), NULL)
#include "dr_mp3.h"

#define DR_FLAC_IMPLEMENTATION
#define DR_FLAC_NO_STDIO
#define DR_FLAC_NO_OGG
#define DR_FLAC_NO_SIMD
#define DR_FLAC_NO_CRC
#define DRFLAC_ASSERT(e) ((void)0)
#define DRFLAC_COPY_MEMORY(d, s, n) sceClibMemcpy((d), (s), (n))
#define DRFLAC_ZERO_MEMORY(p, n) sceClibMemset((p), 0, (n))
#define DRFLAC_MALLOC(sz) arena_alloc((sz), NULL)
#define DRFLAC_REALLOC(p, sz) arena_realloc((p), (sz), NULL)
#define DRFLAC_FREE(p) arena_free((p), NULL)
#include "dr_flac.h"

/* ------------------------------------------------------------------ log and files */
static int g_debug;   /* only with ux0:data/Mixtape/shell/debug present at start: the log writes to the card */
static void log_line(const char *fmt, ...) {
    if (!g_debug) return;
    char line[400];
    va_list ap;
    va_start(ap, fmt);
    int n = sceClibVsnprintf(line, sizeof line - 2, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if (n > (int)sizeof line - 2) n = sizeof line - 2;
    char stamp[24];   /* (the system's printf has no %f) */
    unsigned ms = (unsigned)(sceKernelGetProcessTimeWide() / 1000);
    int sn = sceClibSnprintf(stamp, sizeof stamp, "%6u.%02u  ", ms / 1000, (ms % 1000) / 10);
    line[n++] = '\n';
    SceUID f = sceIoOpen(LOG_PATH, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_APPEND, 0666);
    if (f < 0) return;
    sceIoWrite(f, stamp, sn);
    sceIoWrite(f, line, n);
    sceIoClose(f);
}

/* reads up to n-1 bytes of a small file; -1 if it isn't there */
static int read_small(const char *path, char *buf, int n) {
    SceUID f = sceIoOpen(path, SCE_O_RDONLY, 0);
    if (f < 0) return -1;
    int r = sceIoRead(f, buf, n - 1);
    sceIoClose(f);
    if (r < 0) return -1;
    buf[r] = 0;
    return r;
}

static int starts(const char *s, const char *p) { while (*p) if (*s++ != *p++) return 0; return 1; }
static int ends_ci(const char *s, const char *e) {
    size_t a = strlen(s), b = strlen(e);
    if (a < b) return 0;
    for (size_t i = 0; i < b; i++) {
        char c = s[a - b + i];
        if (c >= 'A' && c <= 'Z') c += 32;
        if (c != e[i]) return 0;
    }
    return 1;
}
/* reads a (possibly negative) decimal number, moving *s past it and the spaces after */
static int64_t num(const char **s) {
    const char *p = *s;
    while (*p == ' ') p++;
    int neg = *p == '-';
    if (neg) p++;
    int64_t v = 0;
    while (*p >= '0' && *p <= '9') v = v * 10 + (*p++ - '0');
    while (*p == ' ') p++;
    *s = p;
    return neg ? -v : v;
}

/* ------------------------------------------------------------------ the list (Mixtape's play order) */
static SceUID g_list_block = -1;
static char *g_list_text;
static uint32_t *g_list_off;     /* offset of each path in g_list_text */
static int g_list_n;
static uint32_t g_list_id;

static void list_free(void) {
    if (g_list_block >= 0) sceKernelFreeMemBlock(g_list_block);
    g_list_block = -1; g_list_text = NULL; g_list_off = NULL; g_list_n = 0; g_list_id = 0;
}

static int list_load(uint32_t want_id) {
    SceIoStat st;
    if (sceIoGetstat(LIST_PATH, &st) < 0 || st.st_size <= 0 || st.st_size > LIST_MAX) { log_line("list: missing or too big"); return 0; }
    int size = (int)st.st_size;
    /* the text, then room for one offset per line (at most one line per 2 bytes) */
    size_t need = (size_t)size + 1 + 64, lines_cap = (size_t)size / 2 + 2;
    need = (need + 3) & ~(size_t)3;
    size_t total = (need + lines_cap * 4 + 4095) & ~(size_t)4095;
    list_free();
    g_list_block = sceKernelAllocMemBlock("mixtapeshell_list", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, total, NULL);
    if (g_list_block < 0 || sceKernelGetMemBlockBase(g_list_block, (void **)&g_list_text) < 0) { log_line("list: no memory for %d bytes (0x%08x)", size, g_list_block); g_list_block = -1; return 0; }
    g_list_off = (uint32_t *)(g_list_text + need);
    SceUID f = sceIoOpen(LIST_PATH, SCE_O_RDONLY, 0);
    int r = f >= 0 ? sceIoRead(f, g_list_text, size) : -1;
    if (f >= 0) sceIoClose(f);
    if (r != size) { log_line("list: read %d of %d", r, size); list_free(); return 0; }
    g_list_text[size] = 0;
    const char *p = g_list_text;
    if (!starts(p, "list ")) { list_free(); return 0; }
    p += 5;
    uint32_t id = (uint32_t)num(&p);
    if (id != want_id) { log_line("list: has id %u, wanted %u", id, want_id); list_free(); return 0; }
    char *s = g_list_text;
    while (*s && *s != '\n') s++;
    while (*s) {
        *s++ = 0;   /* end the previous line */
        if (!*s) break;
        if ((size_t)g_list_n < lines_cap && *s != '\n' && *s != '\r') g_list_off[g_list_n++] = (uint32_t)(s - g_list_text);
        while (*s && *s != '\n') { if (*s == '\r') *s = 0; s++; }
    }
    g_list_id = id;
    log_line("list %u: %d songs", id, g_list_n);
    return 1;
}
static const char *list_path(int i) { return i >= 0 && i < g_list_n ? g_list_text + g_list_off[i] : ""; }

/* ------------------------------------------------------------------ decoders: one song at a time */
enum { D_NONE, D_MP3, D_FLAC, D_WAV };
static int g_kind;
static SceUID g_fd = -1;
static drmp3 *g_mp3;
static drflac *g_flac;
static int g_rate, g_channels, g_decim, g_out_rate;
static uint64_t g_len_frames;            /* 0 = not known (MP3) */
static uint32_t g_wav_data, g_wav_bytes; /* WAV: where the samples start, how many bytes */
static uint32_t g_wav_left;

static size_t io_read(void *u, void *buf, size_t n) { (void)u; int r = sceIoRead(g_fd, buf, n); return r > 0 ? (size_t)r : 0; }

/* MP3: the audio bytes (between the ID3v2 and ID3v1 tags), and the Xing table if there is one,
 * so a seek jumps straight to the right byte (the way Mixtape's own player does) instead of dr_mp3
 * reading the whole file up to that point, which is slow on the Vita and left a seek silent. */
static int64_t g_mp3_start, g_mp3_end, g_mp3_base;
static uint8_t g_toc[100];
static int g_has_toc;
static size_t mp3_read_cb(void *u, void *buf, size_t n) {
    (void)u;
    int64_t pos = sceIoLseek(g_fd, 0, SCE_SEEK_CUR);
    if (pos >= g_mp3_end) return 0;
    if (pos + (int64_t)n > g_mp3_end) n = (size_t)(g_mp3_end - pos);
    int r = sceIoRead(g_fd, buf, n);
    return r > 0 ? (size_t)r : 0;
}
static drmp3_bool32 mp3_seek_cb(void *u, int off, drmp3_seek_origin o) {
    (void)u;
    return sceIoLseek(g_fd, o == drmp3_seek_origin_start ? g_mp3_base + off : off, o == drmp3_seek_origin_start ? SCE_SEEK_SET : SCE_SEEK_CUR) >= 0;
}
static const int MP3_BR[2][16] = { { 0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0 },
                                   { 0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160, 0 } };
static const int MP3_SR[3][3] = { { 44100, 48000, 32000 }, { 22050, 24000, 16000 }, { 11025, 12000, 8000 } };
/* the audio's bounds, the first frame, the Xing table; returns the length in ms (0: not known) */
static int64_t mp3_scan(void) {
    g_has_toc = 0;
    g_mp3_end = sceIoLseek(g_fd, 0, SCE_SEEK_END);
    g_mp3_start = 0;
    uint8_t h[10];
    sceIoLseek(g_fd, 0, SCE_SEEK_SET);
    if (sceIoRead(g_fd, h, 10) == 10 && !memcmp(h, "ID3", 3))
        g_mp3_start = 10 + ((h[6] & 127) << 21 | (h[7] & 127) << 14 | (h[8] & 127) << 7 | (h[9] & 127)) + ((h[5] & 0x10) ? 10 : 0);
    if (g_mp3_end > 128) {
        sceIoLseek(g_fd, g_mp3_end - 128, SCE_SEEK_SET);
        if (sceIoRead(g_fd, h, 3) == 3 && !memcmp(h, "TAG", 3)) g_mp3_end -= 128;
    }
    static uint8_t b[4096];
    sceIoLseek(g_fd, g_mp3_start, SCE_SEEK_SET);
    int n = sceIoRead(g_fd, b, sizeof b);
    for (int i = 0; i + 4 < n; i++) {
        if (b[i] != 0xFF || (b[i + 1] & 0xE0) != 0xE0) continue;
        int ver = (b[i + 1] >> 3) & 3, layer = (b[i + 1] >> 1) & 3, bri = b[i + 2] >> 4, sri = (b[i + 2] >> 2) & 3;
        if (ver == 1 || layer != 1 || bri == 0 || bri == 15 || sri == 3) continue;   /* layer III only */
        int vi = ver == 3 ? 0 : ver == 2 ? 1 : 2, mono = (b[i + 3] >> 6) == 3;
        int rate = MP3_SR[vi][sri], kbps = MP3_BR[vi ? 1 : 0][bri], spf = vi ? 576 : 1152;
        g_mp3_start += i;   /* the first real frame */
        int xo = i + 4 + (vi == 0 ? (mono ? 17 : 32) : (mono ? 9 : 17));
        if (xo + 120 < n && (!memcmp(b + xo, "Xing", 4) || !memcmp(b + xo, "Info", 4))) {
            uint32_t flags = (uint32_t)b[xo + 4] << 24 | b[xo + 5] << 16 | b[xo + 6] << 8 | b[xo + 7];
            int o = xo + 8;
            uint32_t frames = 0;
            if (flags & 1) { frames = (uint32_t)b[o] << 24 | b[o + 1] << 16 | b[o + 2] << 8 | b[o + 3]; o += 4; }
            if (flags & 2) o += 4;
            if ((flags & 4) && o + 100 <= n) { memcpy(g_toc, b + o, 100); g_has_toc = 1; }
            if (frames) return (int64_t)frames * spf * 1000 / rate;
        } else if (i + 36 + 18 < n && !memcmp(b + i + 36, "VBRI", 4)) {
            const uint8_t *v = b + i + 36;
            uint32_t frames = (uint32_t)v[14] << 24 | v[15] << 16 | v[16] << 8 | v[17];
            if (frames) return (int64_t)frames * spf * 1000 / rate;
        }
        return kbps ? (g_mp3_end - g_mp3_start) * 8 / kbps : 0;   /* bytes * 8 / (kbps * 1000) s, in ms */
    }
    return 0;
}
static drmp3 *mp3_restart(int64_t at);   /* (below) */
static drflac_bool32 flac_seek_cb(void *u, int off, drflac_seek_origin o) { (void)u; return sceIoLseek(g_fd, off, o == drflac_seek_origin_start ? SCE_SEEK_SET : SCE_SEEK_CUR) >= 0; }

static void dec_close(void) {
    if (g_mp3) drmp3_uninit(g_mp3);
    if (g_flac) drflac_close(g_flac);
    g_mp3 = NULL; g_flac = NULL;
    if (g_fd >= 0) sceIoClose(g_fd);
    g_fd = -1;
    g_kind = D_NONE;
    arena_reset();
}

static int open_wav(void) {
    uint8_t h[12];
    if (sceIoRead(g_fd, h, 12) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) return 0;
    int got_fmt = 0;
    for (int guard = 0; guard < 32; guard++) {
        uint8_t c[8];
        if (sceIoRead(g_fd, c, 8) != 8) return 0;
        uint32_t len = c[4] | c[5] << 8 | c[6] << 16 | (uint32_t)c[7] << 24;
        if (!memcmp(c, "fmt ", 4)) {
            uint8_t f[16];
            if (len < 16 || sceIoRead(g_fd, f, 16) != 16) return 0;
            int fmt = f[0] | f[1] << 8, bits = f[14] | f[15] << 8;
            g_channels = f[2] | f[3] << 8;
            g_rate = f[4] | f[5] << 8 | f[6] << 16 | f[7] << 24;
            if ((fmt != 1 && fmt != 0xFFFE) || bits != 16 || g_channels < 1 || g_channels > 8) return 0;
            if (len > 16) sceIoLseek(g_fd, len - 16 + (len & 1), SCE_SEEK_CUR);
            got_fmt = 1;
        } else if (!memcmp(c, "data", 4)) {
            g_wav_bytes = len;
            g_wav_left = len;
            g_wav_data = (uint32_t)sceIoLseek(g_fd, 0, SCE_SEEK_CUR);
            g_len_frames = g_channels ? len / (2u * (uint32_t)g_channels) : 0;
            return got_fmt;
        } else sceIoLseek(g_fd, len + (len & 1), SCE_SEEK_CUR);
    }
    return 0;
}

/* The hardware takes 8 - 48 kHz; higher rates are decimated by a whole factor. */
static void plan_rate(void) {
    static const int OK[] = { 8000, 11025, 12000, 16000, 22050, 24000, 32000, 44100, 48000 };
    for (int k = 1; k <= 4; k++)
        for (unsigned i = 0; i < sizeof OK / sizeof OK[0]; i++)
            if (g_rate % k == 0 && g_rate / k == OK[i]) { g_decim = k; g_out_rate = OK[i]; return; }
    g_decim = 1; g_out_rate = 48000;   /* an odd rate plays slightly off pitch rather than not at all */
}

static int dec_seek_ms(int64_t ms) {
    if (ms <= 0) ms = 0;
    uint64_t frame = (uint64_t)ms * (uint64_t)g_rate / 1000;
    if (g_len_frames && frame >= g_len_frames) frame = g_len_frames - 1;
    switch (g_kind) {
    case D_MP3: {   /* the byte where ms falls: the Xing table for VBR files, plain proportion otherwise */
        int64_t len_ms = g_len_frames && g_rate ? (int64_t)(g_len_frames * 1000 / (uint64_t)g_rate) : 0;
        if (len_ms <= 0) return drmp3_seek_to_pcm_frame(g_mp3, frame);   /* (no way to aim: read up to it) */
        int64_t r1000 = ms * 1000 / len_ms;   /* thousandths of the way in */
        if (r1000 > 999) r1000 = 999;
        int64_t frac1e6;   /* millionths of the audio bytes */
        if (g_has_toc) {   /* the table maps percent of time to 1/256ths of the file */
            int p = (int)(r1000 / 10);
            int64_t a = g_toc[p], bn = p < 99 ? g_toc[p + 1] : 256;
            frac1e6 = (a * 1000000 + (bn - a) * 1000000 * (r1000 - p * 10) / 10) / 256;
        } else frac1e6 = r1000 * 1000;
        if (mp3_restart(g_mp3_start + (g_mp3_end - g_mp3_start) * frac1e6 / 1000000)) return 1;
        if (!mp3_restart(g_mp3_start)) dec_close();   /* back to the start, or give up on the song */
        return 0;
    }
    case D_FLAC: return drflac_seek_to_pcm_frame(g_flac, frame);
    case D_WAV: {
        uint32_t off = (uint32_t)(frame * 2u * (uint32_t)g_channels);
        if (off > g_wav_bytes) off = g_wav_bytes;
        g_wav_left = g_wav_bytes - off;
        return sceIoLseek(g_fd, g_wav_data + off, SCE_SEEK_SET) >= 0;
    }
    }
    return 0;
}

static int dec_open(const char *path) {
    dec_close();
    g_len_frames = 0;
    int mp3 = ends_ci(path, ".mp3"), flac = ends_ci(path, ".flac"), wav = ends_ci(path, ".wav");
    if (!mp3 && !flac && !wav) { log_line("skipped (plays MP3, FLAC and WAV): %s", path); return 0; }
    g_fd = sceIoOpen(path, SCE_O_RDONLY, 0);
    if (g_fd < 0) { log_line("open %s: 0x%08x", path, g_fd); g_fd = -1; return 0; }
    if (mp3) {
        int64_t len_ms = mp3_scan();
        if (!mp3_restart(g_mp3_start)) { log_line("mp3: can't decode %s", path); dec_close(); return 0; }
        g_rate = (int)g_mp3->sampleRate; g_channels = (int)g_mp3->channels; g_kind = D_MP3;
        g_len_frames = len_ms > 0 ? (uint64_t)len_ms * (uint64_t)g_rate / 1000 : 0;
    } else if (flac) {
        drflac_allocation_callbacks cb = { NULL, arena_alloc, arena_realloc, arena_free };
        g_flac = drflac_open(io_read, flac_seek_cb, NULL, &cb);
        if (!g_flac) { log_line("flac: can't decode %s", path); dec_close(); return 0; }
        g_rate = (int)g_flac->sampleRate; g_channels = (int)g_flac->channels; g_kind = D_FLAC;
        g_len_frames = g_flac->totalPCMFrameCount;
    } else {
        if (!open_wav()) { log_line("wav: only 16-bit PCM: %s", path); dec_close(); return 0; }
        g_kind = D_WAV;
    }
    if (g_rate <= 0 || g_channels <= 0 || g_channels > 8) { dec_close(); return 0; }
    plan_rate();
    return 1;
}

/* (Re)starts the MP3 decoder at a byte of the file (a frame boundary is found from there). The
 * decoder's memory starts over each time: the MP3 decoder is the only thing in the arena. */
static drmp3 *mp3_restart(int64_t at) {
    if (g_mp3) drmp3_uninit(g_mp3);
    g_mp3 = NULL;
    arena_reset();
    g_mp3_base = at;
    sceIoLseek(g_fd, at, SCE_SEEK_SET);
    drmp3_allocation_callbacks cb = { NULL, arena_alloc, arena_realloc, arena_free };
    drmp3 *m = arena_alloc(sizeof(drmp3), NULL);
    if (!m || !drmp3_init(m, mp3_read_cb, mp3_seek_cb, NULL, &cb)) return NULL;
    g_mp3 = m;
    return m;
}

/* up to GRAIN stereo frames at the output rate into out; 0 at the end */
static int16_t g_src[GRAIN * 4 * 8];   /* GRAIN x decimation x channels (up to 8) */
static int dec_read(int16_t *out) {
    int want = GRAIN * g_decim, got = 0;
    if (want * g_channels > (int)(sizeof g_src / 2)) want = (int)(sizeof g_src / 2) / g_channels;
    switch (g_kind) {
    case D_MP3: got = g_mp3 ? (int)drmp3_read_pcm_frames_s16(g_mp3, (drmp3_uint64)want, g_src) : 0; break;
    case D_FLAC: got = (int)drflac_read_pcm_frames_s16(g_flac, (drflac_uint64)want, g_src); break;
    case D_WAV: {
        uint32_t bytes = (uint32_t)want * 2u * (uint32_t)g_channels;
        if (bytes > g_wav_left) bytes = g_wav_left;
        int r = bytes ? sceIoRead(g_fd, g_src, bytes) : 0;
        if (r <= 0) return 0;
        g_wav_left -= (uint32_t)r;
        got = r / (2 * g_channels);
        break;
    }
    default: return 0;
    }
    int on = got / g_decim, ch = g_channels;
    for (int i = 0; i < on; i++) {
        int l = 0, r = 0;
        for (int k = 0; k < g_decim; k++) {
            const int16_t *s = g_src + (i * g_decim + k) * ch;
            l += s[0]; r += s[ch > 1 ? 1 : 0];
        }
        out[i * 2] = (int16_t)(l / g_decim);
        out[i * 2 + 1] = (int16_t)(r / g_decim);
    }
    return on;
}

/* ------------------------------------------------------------------ ring between the two threads */
static int16_t g_ring[RING * 2];
static volatile unsigned g_rd, g_wr;            /* frames ever read / written */
static SceKernelLwMutexWork g_mu __attribute__((aligned(8)));
static volatile int g_playing;                  /* the output plays (vs paused / stopped) */
static volatile int g_state;                    /* 0 stopped, 1 playing, 2 paused */
static volatile int g_cur_rate = 48000;         /* output rate of what's in the ring */
static volatile uint64_t g_played;              /* frames played since the song (or the seek) began */
static volatile int64_t g_start_ms;             /* where in the song g_played counts from */
static volatile int g_run;
static volatile unsigned g_flush;               /* goes up whenever the ring is emptied for a new start */
/* Mixtape is open and reading the status pipe: Mixtape plays its own copy then, so the output keeps time
 * but stays silent (the Vita only silences background music for the app in front, and the main
 * port, which a theme's music may force us onto, isn't silenced at all) */
static volatile int g_mixtape_reading;

static void lock(void) { sceKernelLockLwMutex(&g_mu, 1, NULL); }
static void unlock(void) { sceKernelUnlockLwMutex(&g_mu, 1); }

/* ------------------------------------------------------------------ output thread: ring -> hardware
 * The background music port first (asked for the way the Music app does, so a theme's music steps
 * aside). If it's taken anyway, the main port, which only takes 48 kHz: then the music is
 * resampled to 48 kHz here (linear interpolation; 44.1 kHz songs are the usual case). */

/* takes up to n frames off the ring into dst; returns how many (counts them as played) */
static int ring_pull(int16_t *dst, int n) {
    unsigned have = g_wr - g_rd;
    int got = have < (unsigned)n ? (int)have : n;
    unsigned r = g_rd & (RING - 1), first = (unsigned)got < RING - r ? (unsigned)got : RING - r;
    memcpy(dst, g_ring + r * 2, first * 4);
    if ((unsigned)got > first) memcpy(dst + first * 2, g_ring, ((unsigned)got - first) * 4);
    g_rd += (unsigned)got;
    g_played += (uint64_t)got;
    return got;
}

static int out_main(SceSize args, void *argp) {
    (void)args; (void)argp;
    static int16_t buf[2][GRAIN * 2];
    static int16_t inb[(GRAIN * 2 + 8) * 2];   /* resampler input: up to 2 x GRAIN frames (48 kHz from 8 kHz needs 6x: capped) */
    int inb_n = 0;
    uint32_t phase = 0;                        /* 16.16 position in inb */
    unsigned seen_flush = 0;
    int port = -1, rate = 0, idle = 0, b = 0, resample = 0, acquired = 0, retry = 0;
    while (g_run) {
        if (port < 0) {
            if (!g_playing) { sceKernelDelayThread(20000); continue; }
            rate = g_cur_rate;
            int acq = sceAppMgrAcquireBgmPortWithPriority(0x80);
            acquired = acq >= 0;
            port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_BGM, GRAIN, rate, SCE_AUDIO_OUT_MODE_STEREO);
            int p2 = -1;
            resample = 0;
            if (port < 0) {   /* the main port: 48 kHz only */
                p2 = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, GRAIN, 48000, SCE_AUDIO_OUT_MODE_STEREO);
                resample = p2 >= 0;
            }
            log_line("audio: acquire 0x%08x, BGM port 0x%08x, MAIN port 0x%08x, song at %d Hz%s", (unsigned)acq, port, p2, rate, resample ? " (resampled to 48 kHz)" : "");
            if (port < 0) port = p2;
            if (port < 0) { if (acquired) sceAppMgrReleaseBgmPort(); acquired = 0; sceKernelDelayThread(500000); continue; }
            int vol[2] = { SCE_AUDIO_OUT_MAX_VOL, SCE_AUDIO_OUT_MAX_VOL };
            sceAudioOutSetVolume(port, SCE_AUDIO_VOLUME_FLAG_L_CH | SCE_AUDIO_VOLUME_FLAG_R_CH, vol);
            idle = 0; inb_n = 0; phase = 0;
        }
        /* on the main port: keep asking for the background music port (about once a second); the
         * home screen's own music (a theme's) lets go of it when the system tells it to, and then
         * we take it, so the two don't play together */
        if (resample && g_playing && ++retry >= 47) {
            retry = 0;
            if (!acquired) acquired = sceAppMgrAcquireBgmPortWithPriority(0x80) >= 0;
            int bp = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_BGM, GRAIN, g_cur_rate, SCE_AUDIO_OUT_MODE_STEREO);
            if (bp >= 0) {
                sceAudioOutOutput(port, NULL);
                sceAudioOutReleasePort(port);
                port = bp;
                rate = g_cur_rate;
                resample = 0;
                int vol[2] = { SCE_AUDIO_OUT_MAX_VOL, SCE_AUDIO_OUT_MAX_VOL };
                sceAudioOutSetVolume(port, SCE_AUDIO_VOLUME_FLAG_L_CH | SCE_AUDIO_VOLUME_FLAG_R_CH, vol);
                inb_n = 0; phase = 0;   /* (the few ms the resampler still held are skipped) */
                log_line("audio: got the background music port 0x%08x, left the main port", bp);
            }
        }
        int got = 0;
        lock();
        if (g_flush != seen_flush) { seen_flush = g_flush; inb_n = 0; phase = 0; }
        if (!resample && g_cur_rate != rate) { rate = g_cur_rate; sceAudioOutSetConfig(port, GRAIN, rate, SCE_AUDIO_OUT_MODE_STEREO); }
        if (g_playing) {
            if (!resample) got = ring_pull(buf[b], GRAIN);
            else {
                uint32_t step = (uint32_t)(((uint64_t)g_cur_rate << 16) / 48000);
                int16_t *o = buf[b];
                for (; got < GRAIN; got++) {
                    int idx = (int)(phase >> 16);
                    if (idx + 1 >= inb_n) {   /* top up the input */
                        int room = (int)(sizeof inb / 4) - inb_n;
                        if (room > 0) inb_n += ring_pull(inb + inb_n * 2, room);
                        if (idx + 1 >= inb_n) break;   /* the ring ran dry */
                    }
                    int f = (int)(phase & 0xFFFF);
                    const int16_t *a = inb + idx * 2, *c = a + 2;
                    o[got * 2] = (int16_t)(a[0] + (((c[0] - a[0]) * f) >> 16));
                    o[got * 2 + 1] = (int16_t)(a[1] + (((c[1] - a[1]) * f) >> 16));
                    phase += step;
                }
                int k = (int)(phase >> 16);   /* input frames used up */
                if (k > inb_n) k = inb_n;
                if (k > 0) { memmove(inb, inb + k * 2, (size_t)(inb_n - k) * 4); inb_n -= k; phase -= (uint32_t)k << 16; }
            }
        }
        unlock();
        if (got < GRAIN) memset(buf[b] + got * 2, 0, (size_t)(GRAIN - got) * 4);
        if (g_mixtape_reading) memset(buf[b], 0, sizeof buf[b]);   /* keeping time, silently: Mixtape plays its own copy */
        sceAudioOutOutput(port, buf[b]);   /* blocks until the hardware wants more: paces us */
        b ^= 1;
        idle = g_playing ? 0 : idle + 1;
        if (idle > 48) {   /* a second of silence: give the port (and the background music) back */
            sceAudioOutOutput(port, NULL);
            sceAudioOutReleasePort(port);
            if (acquired) sceAppMgrReleaseBgmPort();
            acquired = 0;
            port = -1;
            log_line("audio: port released");
        }
    }
    if (port >= 0) { sceAudioOutOutput(port, NULL); sceAudioOutReleasePort(port); }
    if (acquired) sceAppMgrReleaseBgmPort();
    return 0;
}

/* ------------------------------------------------------------------ player thread: commands, decoding, status */
static int g_index = -1, g_repeat;
static uint32_t g_seq;
static char g_path[512];
static int g_eof;
static unsigned g_beat;
static int g_status_dirty;

static void set_playing(int on) {
    lock();
    g_playing = on && g_kind != D_NONE;
    g_state = g_kind == D_NONE ? 0 : on ? 1 : 2;
    unlock();
    g_status_dirty = 1;
}

/* Starts list[index] at ms (skipping songs that won't open, up to the whole list). */
static void start(int index, int64_t ms, int play) {
    lock();
    g_rd = g_wr;   /* drop what was decoded ahead */
    g_flush++;
    g_playing = 0;
    unlock();
    for (int tries = 0; tries < g_list_n; tries++) {
        int i = ((index + tries) % g_list_n + g_list_n) % g_list_n;
        if (dec_open(list_path(i))) {
            if (ms > 0 && !dec_seek_ms(ms)) ms = 0;
            if (g_kind == D_NONE) { ms = 0; continue; }   /* the seek lost the song: try the next */
            lock();
            g_index = i;
            g_cur_rate = g_out_rate;
            g_played = 0;
            g_start_ms = ms > 0 ? ms : 0;
            g_rd = g_wr;
            unlock();
            sceClibSnprintf(g_path, sizeof g_path, "%s", list_path(i));
            g_eof = 0;
            set_playing(play);
            return;
        }
        ms = 0;
    }
    dec_close();
    g_index = -1;
    g_path[0] = 0;
    set_playing(0);
    log_line("none of the %d songs would open", g_list_n);
}

/* the end of a song (everything decoded has played): the next one, per repeat */
static void advance(void) {
    if (g_repeat == 2) { start(g_index, 0, 1); return; }
    int next = g_index + 1;
    if (next >= g_list_n) {
        if (g_repeat == 1) next = 0;
        else { start(0, 0, 0); return; }   /* the end: stop on the first song, ready to play again */
    }
    start(next, 0, 1);
}

static void apply_want(const char *w) {
    if (!starts(w, "want ")) return;
    const char *p = w + 5;
    uint32_t seq = (uint32_t)num(&p), id = (uint32_t)num(&p);
    int index = (int)num(&p);
    int64_t ms = num(&p);
    int play = (int)num(&p), rep = (int)num(&p);
    if (seq == g_seq) return;
    g_seq = seq;
    g_repeat = rep >= 0 && rep <= 2 ? rep : 0;
    g_status_dirty = 1;
    if (id != g_list_id) {
        char keep[512];
        sceClibSnprintf(keep, sizeof keep, "%s", g_path);
        if (!list_load(id)) { dec_close(); g_index = -1; g_path[0] = 0; set_playing(0); return; }
        /* a new order with the same song at the index: carry on with it */
        if (ms < 0 && g_kind != D_NONE && index >= 0 && index < g_list_n && !sceClibStrcmp(keep, list_path(index))) {
            g_index = index;
            set_playing(play);
            return;
        }
    }
    if (g_list_n <= 0) { set_playing(0); return; }
    if (ms < 0 && index == g_index && g_kind != D_NONE) { set_playing(play); return; }   /* play / pause */
    start(index, ms < 0 ? 0 : ms, play);
}

/* ------------------------------------------------------------------ the quick menu (QuickMenuReborn) */
/* QuickMenuReborn's functions (its qm_reborn.h; library NID 0x6642F554), found while running */
#define QMR_LIB 0x6642F554u
typedef void (*QmEvent)(const char *id, int hash, int event, void *user);
typedef void (*QmLoad)(const char *id);
static struct {
    void *(*widget)(const char *id, const char *parent, int type);   /* type: 0 button, 2 text, 3 plane */
    int (*on_event)(const char *id, int event, QmEvent f, void *user);
    int (*on_load)(QmLoad f, const char *id);
    int (*separator)(const char *id, float height);
    int (*size)(const char *id, float x, float y, float z, float w);
    int (*pos)(const char *id, float x, float y, float z, float w);
    int (*color)(const char *id, float r, float g, float b, float a);
    int (*label)(const char *id, const char *text);
    int (*texture)(const char *id, const char *path);          /* registers an image (a PNG file) */
    int (*set_texture)(const char *id, const char *texture);
} qm;
static int g_qm_on;      /* the widgets are registered */
static int g_qm_icons;   /* Mixtape's icons are there (else the buttons have words) */
#define QM_ICONS  "ux0:app/HUMM00001/qm/"   /* shipped with Mixtape (shell/icons) */
#define QM_RELEASE 0x10000008   /* a button let go */
#define QM_SEP    "mixtapeshell_qm"
#define QM_TITLE  "mixtapeshell_qm_title"
#define QM_ARTIST "mixtapeshell_qm_artist"
#define QM_ROW    "mixtapeshell_qm_row"
#define QM_LOGO   "mixtapeshell_qm_logo"
#define QM_PREV   "mixtapeshell_qm_prev"
#define QM_PLAY   "mixtapeshell_qm_play"
#define QM_NEXT   "mixtapeshell_qm_next"
enum { CMD_TOGGLE = 1, CMD_NEXT, CMD_PREV };

/* A button press, handed from the menu's thread (SceShell's interface thread) to the player */
static volatile int g_qm_cmd;
static volatile unsigned g_qm_req, g_qm_done;

/* where Mixtape left off before this boot (want.txt), for play when nothing's loaded */
static uint32_t g_resume_list;
static int g_resume_index;
static int64_t g_resume_ms;

/* The song as the menu shows it: under the lock (the menu's thread reads it) */
static char g_title[128] = "Mixtape", g_artist[128] = "Nothing playing";
static uint32_t g_title_list;
static int g_title_index = -2, g_title_ok, g_title_tries;

/* cuts s to max characters (UTF-8), with "..." */
static void utf8_cut(char *s, int max, size_t cap) {
    int n = 0;
    for (char *p = s; *p; p++) {
        if (((unsigned char)*p & 0xC0) == 0x80) continue;
        if (++n > max && (size_t)(p - s) + 4 <= cap) { sceClibSnprintf(p, 4, "..."); return; }
    }
}

/* the file's name without its extension, and its folder's: for songs titles.txt doesn't cover */
static void name_from_path(const char *path, char *title, size_t tn, char *artist, size_t an) {
    const char *base = path, *dir = path;
    for (const char *p = path; *p; p++) if (*p == '/' || *p == ':') { dir = base; base = p + 1; }
    size_t l = 0;
    while (base[l]) l++;
    for (size_t i = l; i > 0; i--) if (base[i - 1] == '.') { l = i - 1; break; }
    if (l >= tn) l = tn - 1;
    memcpy(title, base, l);
    title[l] = 0;
    /* its folder (the album, usually) */
    size_t dl = base > dir ? (size_t)(base - dir - 1) : 0;
    if (dl >= an) dl = an - 1;
    memcpy(artist, dir, dl);
    artist[dl] = 0;
}

/* line index of titles.txt, if it's for the order being played */
static int titles_read(int index, char *title, size_t tn, char *artist, size_t an) {
    SceUID f = sceIoOpen(TITLES_PATH, SCE_O_RDONLY, 0);
    if (f < 0) return 0;
    static char buf[2048];
    char head[40];
    size_t hi = 0, ti = 0, ai = 0;
    int line = -1, field = 0, done = 0, ok = 0;
    while (!done) {
        int r = sceIoRead(f, buf, sizeof buf);
        if (r <= 0) { ok = line == index && ti > 0; break; }
        for (int k = 0; k < r && !done; k++) {
            char c = buf[k];
            if (line < 0) {   /* "titles <id>" */
                if (c != '\n') { if (hi < sizeof head - 1) head[hi++] = c; continue; }
                head[hi] = 0;
                const char *p = head + 7;
                if (!starts(head, "titles ") || (uint32_t)num(&p) != g_list_id) { done = 1; break; }
                line = 0;
                continue;
            }
            if (line < index) { if (c == '\n') line++; continue; }
            if (c == '\n' || c == '\r') { ok = ti > 0; done = 1; break; }
            if (c == '\t' && !field) { field = 1; continue; }
            if (!field) { if (ti < tn - 1) title[ti++] = c; }
            else if (ai < an - 1) artist[ai++] = c;
        }
    }
    sceIoClose(f);
    title[ti] = 0;
    artist[ai] = 0;
    return ok;
}

/* (player thread) the menu's view of the song now playing */
static void title_update(void) {
    char t[128], a[128];
    int ok = 0;
    if (g_index >= 0 && g_kind != D_NONE) {
        ok = titles_read(g_index, t, sizeof t, a, sizeof a);
        if (!ok) name_from_path(g_path, t, sizeof t, a, sizeof a);
        if (!t[0]) sceClibSnprintf(t, sizeof t, "Mixtape");
        if (!a[0]) sceClibSnprintf(a, sizeof a, "Unknown artist");
    } else {
        sceClibSnprintf(t, sizeof t, "Mixtape");
        sceClibSnprintf(a, sizeof a, g_list_n > 0 || g_resume_list ? "Press Play to carry on" : "Choose some music in Mixtape");
        ok = 1;
    }
    /* "Title - Artist" titles: the artist is on its own line already */
    for (char *d = t; ok && *d; d++) {
        if (d[0] != ' ' || d[1] != '-' || d[2] != ' ') continue;
        const char *x = d + 3;
        size_t xl = 0;
        while (x[xl]) xl++;
        for (const char *y = a; xl >= 3 && *y; y++) {
            size_t k = 0;
            while (k < xl && y[k] == x[k]) k++;
            if (k == xl) { *d = 0; break; }
        }
        if (!*d) break;
    }
    /* too long for the menu: without its "(feat. ...)" */
    int cps = 0;
    for (char *c = t; *c; c++) cps += ((unsigned char)*c & 0xC0) != 0x80;
    for (char *d = t; cps > 26 && *d; d++)
        if (d[0] == ' ' && (d[1] == '(' || d[1] == '[') && (starts(d + 2, "feat") || starts(d + 2, "ft.") || starts(d + 2, "with "))) {
            char *e = d + 2;
            while (*e && *e != ')' && *e != ']') e++;
            if (*e) e++;
            memmove(d, e, (size_t)(t + sizeof t - e));   /* (the rest, if any, moves up) */
            break;
        }
    /* the menu's text doesn't shrink or scroll: about this many fit beside the buttons */
    utf8_cut(t, 26, sizeof t);
    utf8_cut(a, 30, sizeof a);
    lock();
    sceClibSnprintf(g_title, sizeof g_title, "%s", t);
    sceClibSnprintf(g_artist, sizeof g_artist, "%s", a);
    unlock();
    if (g_title_index != g_index || g_title_list != g_list_id) g_title_tries = 0;
    g_title_list = g_list_id;
    g_title_index = g_index;
    g_title_ok = ok;
    g_title_tries++;
}

/* (player thread) a button from the menu: acted on here, as Mixtape would ask for it */
static void qm_apply(int cmd) {
    log_line("quick menu: %s", cmd == CMD_TOGGLE ? "play / pause" : cmd == CMD_NEXT ? "next" : "previous");
    if (cmd == CMD_TOGGLE) {
        if (g_kind != D_NONE) { set_playing(g_state != 1); return; }
        if (g_list_n <= 0 && g_resume_list && !list_load(g_resume_list)) g_resume_list = 0;
        if (g_list_n <= 0) return;
        if (g_index >= 0) start(g_index, 0, 1);
        else start(g_resume_index, g_resume_ms, 1);
        return;
    }
    if (g_list_n <= 0) return;
    int i = g_index < 0 ? 0 : g_index;
    if (cmd == CMD_NEXT) i++;
    else {   /* previous: the start of this song, unless it's only just begun */
        lock();
        int64_t pos = g_start_ms + (g_cur_rate ? (int64_t)(g_played * 1000 / (uint64_t)g_cur_rate) : 0);
        unlock();
        if (pos < 3000 || g_kind == D_NONE) i--;
    }
    start(i, 0, 1);   /* (start wraps around the list) */
}

/* -- these run on the menu's thread, while it's open (QuickMenuReborn calls them; its widgets
 *    may only be touched from there) */
static void qm_show(int which) {
    char t[128], a[128];
    lock();
    sceClibSnprintf(t, sizeof t, "%s", g_title);
    sceClibSnprintf(a, sizeof a, "%s", g_artist);
    int st = g_state;
    unlock();
    if (which & 1) qm.label(QM_TITLE, t);
    if (which & 2) qm.label(QM_ARTIST, a);
    if (which & 4) {
        if (g_qm_icons) qm.set_texture(QM_PLAY, st == 1 ? "mixtapeshell_tex_pause" : "mixtapeshell_tex_play");
        else qm.label(QM_PLAY, st == 1 ? "Pause" : "Play");
    }
}
static void qm_load_title(const char *id) { (void)id; qm_show(1); }
static void qm_load_artist(const char *id) { (void)id; qm_show(2); }
static void qm_load_play(const char *id) { (void)id; qm_show(4); }
static void qm_press(const char *id, int hash, int event, void *user) {
    (void)id; (void)hash; (void)event;
    g_qm_cmd = (int)(intptr_t)user;
    __sync_synchronize();
    unsigned req = ++g_qm_req;
    /* wait (briefly) for the player, to show the new song */
    for (int i = 0; i < 40 && g_qm_done != req; i++) sceKernelDelayThread(10000);
    qm_show(7);
}

static int qm_find(uint32_t nid, void *fn) {
    uintptr_t a = 0;
    if (taiGetModuleExportFunc("QuickMenuReborn", QMR_LIB, nid, &a) < 0 || !a) return 0;
    memcpy(fn, &a, sizeof a);
    return 1;
}
/* (player thread) looks for QuickMenuReborn; adds the widgets once it's there */
static void qm_try(void) {
    if (!qm_find(0x77BD7806, &qm.widget) || !qm_find(0x0863AF23, &qm.on_event) || !qm_find(0x3DF0A41F, &qm.on_load) ||
        !qm_find(0x554D28CD, &qm.separator) || !qm_find(0xB49B464C, &qm.size) || !qm_find(0x979759AE, &qm.pos) ||
        !qm_find(0x72BF9D2A, &qm.color) || !qm_find(0x2CD65CA6, &qm.label) || !qm_find(0x474BBCDF, &qm.texture) ||
        !qm_find(0x8475801A, &qm.set_texture))
        return;
    SceIoStat st;
    g_qm_icons = sceIoGetstat(QM_ICONS "play.png", &st) >= 0;
    if (g_qm_icons) {
        qm.texture("mixtapeshell_tex_logo", QM_ICONS "mixtape.png");
        qm.texture("mixtapeshell_tex_prev", QM_ICONS "prev.png");
        qm.texture("mixtapeshell_tex_play", QM_ICONS "play.png");
        qm.texture("mixtapeshell_tex_pause", QM_ICONS "pause.png");
        qm.texture("mixtapeshell_tex_next", QM_ICONS "next.png");
    }
    title_update();
    /* Laid out like the system's Music row: the icon and the song on the left, the buttons on the
     * right. Positions are from the row's centre (it's 835 wide), y up. */
    qm.separator(QM_SEP, 20.0f);
    qm.widget(QM_ROW, NULL, 3);
    qm.size(QM_ROW, 835.0f, 100.0f, 0, 0);
    qm.color(QM_ROW, 1, 1, 1, 0);
    if (g_qm_icons) {
        qm.widget(QM_LOGO, QM_ROW, 3);
        qm.size(QM_LOGO, 48.0f, 48.0f, 0, 0);
        qm.pos(QM_LOGO, -372.0f, 0, 0, 0);
        qm.color(QM_LOGO, 1, 1, 1, 1);
        qm.set_texture(QM_LOGO, "mixtapeshell_tex_logo");
    }
    qm.widget(QM_TITLE, QM_ROW, 2);
    qm.size(QM_TITLE, 420.0f, 40.0f, 0, 0);
    qm.pos(QM_TITLE, -130.0f, 18.0f, 0, 0);
    qm.color(QM_TITLE, 1, 1, 1, 1);
    qm_show(1);
    qm.on_load(qm_load_title, QM_TITLE);
    qm.widget(QM_ARTIST, QM_ROW, 2);
    qm.size(QM_ARTIST, 420.0f, 36.0f, 0, 0);
    qm.pos(QM_ARTIST, -130.0f, -18.0f, 0, 0);
    qm.color(QM_ARTIST, 0.65f, 0.65f, 0.65f, 1);
    qm_show(2);
    qm.on_load(qm_load_artist, QM_ARTIST);
    static const struct { const char *id; float x; int cmd; const char *label, *tex; } B[] = {
        { QM_PREV, 136.0f, CMD_PREV, "Previous", "mixtapeshell_tex_prev" },
        { QM_PLAY, 248.0f, CMD_TOGGLE, "Play", "mixtapeshell_tex_play" },
        { QM_NEXT, 360.0f, CMD_NEXT, "Next", "mixtapeshell_tex_next" } };
    for (int i = 0; i < 3; i++) {
        qm.widget(B[i].id, QM_ROW, 0);
        qm.size(B[i].id, g_qm_icons ? 104.0f : 108.0f, 64.0f, 0, 0);
        qm.pos(B[i].id, B[i].x, 0, 0, 0);
        qm.color(B[i].id, 1, 1, 1, 1);
        if (g_qm_icons) qm.set_texture(B[i].id, B[i].tex);
        else qm.label(B[i].id, B[i].label);
        qm.on_event(B[i].id, QM_RELEASE, qm_press, (void *)(intptr_t)B[i].cmd);
    }
    qm_show(4);
    qm.on_load(qm_load_play, QM_PLAY);
    g_qm_on = 1;
    log_line("quick menu: controls added (%s)", g_qm_icons ? "icons" : "words: Mixtape's icons are missing");
}

/* What it's doing, to Mixtape through the message pipe (never a file: see the top).
 *
 * The player only fills in g_snap; a thread of its own sends it. Mixtape stops reading the pipe when
 * it's left or closed, and the pipe fills: the sender makes room by dropping the oldest message
 * and checks for space first, so it never waits, and if a pipe call ever did block, only that
 * thread would (an early version sent from the player thread, and the music stopped whenever Mixtape
 * wasn't reading). */
static SceUID g_pipe = -1;
static MixtapeShellStatus g_snap;          /* the latest, under the lock */
static volatile int g_snap_new;
static void write_status(void) {
    MixtapeShellStatus st;
    memset(&st, 0, sizeof st);
    lock();
    int64_t pos = g_start_ms + (g_cur_rate ? (int64_t)(g_played * 1000 / (uint64_t)g_cur_rate) : 0);
    uint64_t at = (uint64_t)sceKernelGetSystemTimeWide();
    st.state = g_state;
    unlock();
    st.at_lo = (uint32_t)at;
    st.at_hi = (uint32_t)(at >> 32);
    st.magic = MIXTAPESHELL_MAGIC;
    st.version = MIXTAPESHELL_VERSION;
    st.list_id = g_list_id;
    st.index = g_index;
    st.pos_ms = (int32_t)pos;
    st.len_ms = g_len_frames && g_rate ? (int32_t)(g_len_frames * 1000 / (uint64_t)g_rate) : 0;
    st.seq = g_seq;
    st.beat = ++g_beat;
    sceClibSnprintf(st.path, sizeof st.path, "%s", g_path);
    lock();
    g_snap = st;
    g_snap_new = 1;
    unlock();
    g_status_dirty = 0;
}

static int status_main(SceSize args, void *argp) {
    (void)args; (void)argp;
    static MixtapeShellStatus st, junk;
    unsigned sent = 0, dropped = 0, failed = 0;
    uint64_t last_report = 0, emptied_at = 0;
    while (g_run) {
        sceKernelDelayThread(30000);
        if (g_pipe < 0) continue;
        SceKernelMppInfo info;
        memset(&info, 0, sizeof info);
        info.size = sizeof info;
        if (sceKernelGetMsgPipeInfo(g_pipe, &info) < 0) { failed++; continue; }
        /* Mixtape empties the pipe every 40 ms while it runs (a thread of its own, above its
         * interface); frozen (PS, the screen locked) or closed, it doesn't, and the pipe stays
         * full. The sooner that's noticed, the shorter the gap in the music. */
        uint64_t t = sceKernelGetProcessTimeWide();
        if (info.freeSize >= info.bufSize) emptied_at = t;
        int reading = emptied_at && t - emptied_at < 200000;
        if (reading != g_mixtape_reading) { g_mixtape_reading = reading; log_line("Mixtape %s", reading ? "is open: playing silently in step" : "left: playing out loud"); }
        if (!g_snap_new) continue;
        lock();
        st = g_snap;
        g_snap_new = 0;
        unlock();
        /* nobody reading (Mixtape left or closed): drop the oldest to make room for the newest */
        for (int i = 0; i < 8 && info.freeSize < (int)sizeof st; i++) {
            if (sceKernelTryReceiveMsgPipe(g_pipe, &junk, sizeof junk, 1, NULL) < 0) break;
            dropped++;
            if (sceKernelGetMsgPipeInfo(g_pipe, &info) < 0) break;
        }
        if (info.freeSize >= (int)sizeof st && sceKernelTrySendMsgPipe(g_pipe, &st, sizeof st, 1, NULL) >= 0) sent++;
        else failed++;
        uint64_t now = sceKernelGetProcessTimeWide();
        if (now - last_report > 30000000) {
            last_report = now;
            log_line("pipe: %u sent, %u old dropped, %u failed (free %d of %d)", sent, dropped, failed, info.freeSize, info.bufSize);
        }
    }
    return 0;
}

static int player_main(SceSize args, void *argp) {
    (void)args; (void)argp;
    SceIoStat dst;
    g_debug = sceIoGetstat(DEBUG_FLAG, &dst) >= 0;
    if (g_debug) sceIoRemove(LOG_PATH);
    log_line("mixtapeshell 1.0 started inside SceShell (%u KB for decoding, pipe 0x%08x)", (unsigned)(g_arena_size / 1024), g_pipe);
    /* a command left over from before this boot is not acted on, but play in the quick menu
     * picks up where it was */
    char w[160];
    if (read_small(WANT_PATH, w, sizeof w) > 0 && starts(w, "want ")) {
        const char *p = w + 5;
        g_seq = (uint32_t)num(&p);
        g_resume_list = (uint32_t)num(&p);
        g_resume_index = (int)num(&p);
        g_resume_ms = num(&p);
        if (g_resume_ms < 0) g_resume_ms = 0;
        if (g_resume_index < 0) g_resume_index = 0;
    }
    static int16_t chunk[GRAIN * 2];
    uint64_t t0 = sceKernelGetProcessTimeWide(), last_want = 0, last_status = 0, last_qm = 0, last_title = 0;
    unsigned qm_seen = 0;
    while (g_run) {
        uint64_t now = sceKernelGetProcessTimeWide();
        if (now - last_want >= 150000) {   /* commands: about 7 looks a second */
            last_want = now;
            if (read_small(WANT_PATH, w, sizeof w) > 0) apply_want(w);
        }
        /* QuickMenuReborn loads with the home screen: looked for every 2 s for the first 2 minutes */
        if (!g_qm_on && now - last_qm >= 2000000 && now - t0 < 120000000) { last_qm = now; qm_try(); }
        if (g_qm_on) {
            if (g_qm_req != qm_seen) {
                qm_seen = g_qm_req;
                __sync_synchronize();
                qm_apply(g_qm_cmd);
                title_update();
                g_status_dirty = 1;
                __sync_synchronize();
                g_qm_done = qm_seen;
            }
            /* the song changed, or titles.txt wasn't written yet (a few tries) */
            if (g_title_index != g_index || g_title_list != g_list_id ||
                (!g_title_ok && g_title_tries < 4 && now - last_title >= 1000000)) { last_title = now; title_update(); }
        }
        int did = 0;
        if (g_kind != D_NONE && !g_eof && RING - (g_wr - g_rd) >= GRAIN) {
            int got = dec_read(chunk);
            if (got <= 0) g_eof = 1;
            else {
                lock();
                unsigned wpos = g_wr & (RING - 1), first = (unsigned)got < RING - wpos ? (unsigned)got : RING - wpos;
                memcpy(g_ring + wpos * 2, chunk, first * 4);
                if ((unsigned)got > first) memcpy(g_ring, chunk + first * 2, ((unsigned)got - first) * 4);
                g_wr += (unsigned)got;
                unlock();
                did = 1;
            }
        }
        if (g_eof && g_kind != D_NONE && g_wr == g_rd && g_playing) { log_line("end of %s", g_path); advance(); did = 1; }
        now = sceKernelGetProcessTimeWide();
        if (g_status_dirty || now - last_status >= (g_state == 1 ? 500000u : 1000000u)) { last_status = now; write_status(); }
        if (!did) sceKernelDelayThread(10000);
    }
    dec_close();
    list_free();
    return 0;
}

/* ------------------------------------------------------------------ module */
/* vita-elf-create appends the module's records (about 850 bytes) at the end of the code segment;
 * when the code happens to end just short of a page boundary there's no room and the build fails
 * ("segment 1 overlaps"). A kilobyte of read-only padding at the end always makes room. */
__attribute__((used, aligned(4))) static const char g_elf_room[1024] = "mixtapeshell: room for the module records";

static SceUID g_block = -1, g_th_player = -1, g_th_out = -1, g_th_status = -1;

int module_start(SceSize args, void *argp) {
    (void)args; (void)argp;
    __asm__ volatile("" :: "r"(g_elf_room));   /* keeps the padding from being stripped */
    g_block = sceKernelAllocMemBlock("mixtapeshell", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, ARENA, NULL);
    g_arena_size = ARENA;
    if (g_block < 0) {   /* SceShell's memory is tight: half will do for most songs */
        g_block = sceKernelAllocMemBlock("mixtapeshell", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, ARENA / 2, NULL);
        g_arena_size = ARENA / 2;
    }
    if (g_block < 0 || sceKernelGetMemBlockBase(g_block, (void **)&g_arena) < 0) { g_arena = NULL; g_block = -1; g_arena_size = 0; }
    if (sceKernelCreateLwMutex(&g_mu, "mixtapeshell", 0, 0, NULL) < 0) return SCE_KERNEL_START_SUCCESS;   /* stay idle */
    /* the status pipe Mixtape opens by name: 4 KB holds about seven messages */
    g_pipe = sceKernelCreateMsgPipe(MIXTAPESHELL_PIPE, 0x40, 12 | SCE_KERNEL_ATTR_OPENABLE, 0x1000, NULL);
    g_run = 1;
    /* the player below the home screen's own threads; the output above them (it only copies) */
    g_th_player = sceKernelCreateThread("mixtapeshell_player", player_main, 0x10000100 + 16, 0x10000, 0, 0, NULL);
    g_th_out = sceKernelCreateThread("mixtapeshell_out", out_main, 0x10000100 - 8, 0x4000, 0, 0, NULL);
    g_th_status = sceKernelCreateThread("mixtapeshell_status", status_main, 0x10000100 + 24, 0x2000, 0, 0, NULL);
    if (g_th_player >= 0) sceKernelStartThread(g_th_player, 0, NULL);
    if (g_th_out >= 0) sceKernelStartThread(g_th_out, 0, NULL);
    if (g_th_status >= 0) sceKernelStartThread(g_th_status, 0, NULL);
    return SCE_KERNEL_START_SUCCESS;
}

int module_stop(SceSize args, void *argp) {
    (void)args; (void)argp;
    g_run = 0;
    if (g_th_player >= 0) { sceKernelWaitThreadEnd(g_th_player, NULL, NULL); sceKernelDeleteThread(g_th_player); }
    if (g_th_out >= 0) { sceKernelWaitThreadEnd(g_th_out, NULL, NULL); sceKernelDeleteThread(g_th_out); }
    if (g_th_status >= 0) { sceKernelWaitThreadEnd(g_th_status, NULL, NULL); sceKernelDeleteThread(g_th_status); }
    sceKernelDeleteLwMutex(&g_mu);
    if (g_pipe >= 0) sceKernelDeleteMsgPipe(g_pipe);
    if (g_block >= 0) sceKernelFreeMemBlock(g_block);
    return SCE_KERNEL_STOP_SUCCESS;
}

#ifdef __vita__   /* (off the Vita, a test harness calls module_start itself) */
int _start(SceSize, void *) __attribute__((weak, alias("module_start")));
#endif
