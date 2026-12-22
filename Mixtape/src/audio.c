/* Playback engine. decode_locked() reads the decoder under a mutex, folds it to stereo and,
 * when the hardware can't take the file's rate, decimates by a whole factor
 * (88.2 / 96 / 176.4 / 192 kHz -> 44.1 / 48 kHz).
 *
 * On desktop the SDL callback pulls fill(); the consoles decode ahead into a ring buffer (see
 * the output section). */
#include "audio.h"
#include "bg.h"
#include "decoders.h"
#include "mc.h"
void mixtape_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));   /* main.c */
#include <SDL.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static SDL_mutex *g_mu;
static Dec *g_dec;
static volatile bool g_playing, g_ended;
static volatile bool g_eof;    /* the decoder ran out; g_ended follows once the output has played it all */
static double g_base;          /* seconds at the last seek / open (for decoders without tell) */
static uint64_t g_frames;      /* source frames read since g_base */
static double g_length;
static int g_src_rate, g_out_rate, g_decim;
static float g_level;
/* the position as of the last decode: the UI reads it every frame without taking the lock */
static volatile float g_pos_pub;
static volatile int g_vol_pct = 100;

static void publish(void) {   /* call with the lock held */
    if (!g_dec) { g_pos_pub = 0; return; }
    double p = g_dec->tell ? g_dec->tell(g_dec) : g_base + (g_src_rate ? (double)g_frames / g_src_rate : 0);
    g_pos_pub = (float)p;
}

#ifdef __vita__
static bool rate_ok(int r) {
    static const int OK[] = { 8000, 11025, 12000, 16000, 22050, 24000, 32000, 44100, 48000 };
    for (size_t i = 0; i < AS_LEN(OK); i++) if (OK[i] == r) return true;
    return false;
}
#endif
/* Picks the output rate for a source rate: itself, or a whole-number fraction of it. */
static void plan_rate(int src, int *out, int *decim) {
#ifdef __vita__
    for (int k = 1; k <= 4; k++) if (src % k == 0 && rate_ok(src / k)) { *out = src / k; *decim = k; return; }
    *out = 48000; *decim = 1;   /* odd rate: plays slightly off pitch rather than not at all */
#else
    *out = src > 0 ? src : 48000; *decim = 1;   /* SDL converts any rate */
#endif
}

/* Decodes up to `frames` stereo frames at g_out_rate into out; call with g_mu held. Returns the
 * frames written; sets g_eof at the end of the stream. */
static int decode_locked(int16_t *out, int frames, float *peak_out) {
    int got = 0;
    float peak = 0;
    if (g_dec && g_playing && !g_eof) {
        static int16_t tmp[2048 * 2 * 4];   /* 32 KB: not on the stack (one decoding thread) */
        int ch = g_dec->channels;
        while (got < frames) {
            int want = AS_MIN(frames - got, 2048) * g_decim;
            int n = g_dec->read(g_dec, tmp, want);
            if (n < 0) break;   /* nothing ready yet (hardware decoder warming up) */
            if (n == 0) { g_eof = true; break; }
            g_frames += (uint64_t)n;
            int on = n / g_decim;
            for (int i = 0; i < on; i++) {
                int l = 0, r = 0;
                for (int k = 0; k < g_decim; k++) {
                    const int16_t *s = tmp + (i * g_decim + k) * ch;
                    l += s[0]; r += s[ch > 1 ? 1 : 0];
                }
                out[(got + i) * 2] = (int16_t)(l / g_decim);
                out[(got + i) * 2 + 1] = (int16_t)(r / g_decim);
                float a = fabsf((float)l / g_decim) / 32768.f;
                if (a > peak) peak = a;
            }
            got += on;
            if (n < want && on == 0) break;   /* short read: the next call reports the end */
        }
    }
    *peak_out = peak;
    return got;
}

#if !defined(__psp__) && !defined(__vita__)   /* (the consoles decode ahead into a ring instead: see the output section) */
/* Called by the output with the mutex free; fills `frames` stereo frames at g_out_rate. */
static void fill(int16_t *out, int frames) {
    SDL_LockMutex(g_mu);
    float peak = 0;
    int got = decode_locked(out, frames, &peak);
    if (g_eof) g_ended = true;
    g_level = g_level * 0.8f + peak * 0.2f;
    if (got) publish();
    SDL_UnlockMutex(g_mu);
    if (got < frames) memset(out + got * 2, 0, (size_t)(frames - got) * 4);
}
#endif

/* ------------------------------------------------------------------ output */
#if defined(__vita__) || defined(__psp__)
/* Both consoles decode ahead: a decode thread fills a ring buffer and the output thread only
 * copies from it, so a slow memory card read (the art threads reading and writing covers, the
 * library scan) is absorbed by the buffer instead of being heard as a stutter. */
#define MIXTAPE_RING 1
#define GRAIN 1024
#if defined(__vita__)
#define RING 262144  /* frames, a power of two: about 5.5-6 s (1 MB): covers loading on the card
                      * while scrolling can hold up the decoder for more than a second */
#else
#define RING 65536   /* frames, a power of two: about 1.4-1.5 s (256 KB) */
#endif
static int16_t g_ring[RING * 2];
static volatile unsigned g_rd, g_wr;   /* frames ever read / written; buffered = g_wr - g_rd */
static SDL_mutex *g_ring_mu;           /* lock order: g_mu, then g_ring_mu */
static volatile bool g_run;

static unsigned ring_count(void) { return g_wr - g_rd; }
static volatile uint64_t g_lock_worst;     /* the decoder's longest wait for the player's lock (us) */
extern volatile uint64_t g_dec_read_worst; /* decoders.c: its longest read from the card (us) */
extern volatile uint64_t g_frame_worst;    /* main.c: the interface's longest frame (us) */
/* Drops what's buffered; call with g_mu held (so the decode thread can't push stale audio). */
static void ring_flush(void) { SDL_LockMutex(g_ring_mu); g_rd = g_wr; SDL_UnlockMutex(g_ring_mu); }

/* One step of the decode thread: false when there was nothing to do (full, paused, idle). */
static bool ring_decode(void) {
    static int16_t tmp[2048 * 2];
    if (RING - ring_count() < 2048) return false;
    bool did = false;
    uint64_t t0 = as_ticks_us();
    SDL_LockMutex(g_mu);
    uint64_t waited = as_ticks_us() - t0;
    if (waited > g_lock_worst) g_lock_worst = waited;
    float peak = 0;
    int got = decode_locked(tmp, 2048, &peak);
    if (got > 0) {
        SDL_LockMutex(g_ring_mu);
        unsigned w = g_wr & (RING - 1), first = AS_MIN((unsigned)got, RING - w);
        memcpy(g_ring + w * 2, tmp, first * 4);
        if ((unsigned)got > first) memcpy(g_ring, tmp + first * 2, ((unsigned)got - first) * 4);
        g_wr += (unsigned)got;
        SDL_UnlockMutex(g_ring_mu);
        publish();
        did = true;
    }
    SDL_UnlockMutex(g_mu);
    return did;
}

/* The output thread's side: GRAIN frames into buf (silence where the ring is short). */
static void ring_take(int16_t *buf) {
    int got = 0;
    if (g_playing) {
        SDL_LockMutex(g_ring_mu);
        got = (int)AS_MIN(ring_count(), (unsigned)GRAIN);
        unsigned r = g_rd & (RING - 1), first = AS_MIN((unsigned)got, RING - r);
        memcpy(buf, g_ring + r * 2, first * 4);
        if ((unsigned)got > first) memcpy(buf + first * 2, g_ring, ((unsigned)got - first) * 4);
        g_rd += (unsigned)got;
        SDL_UnlockMutex(g_ring_mu);
    }
    if (got < GRAIN) memset(buf + got * 2, 0, (size_t)(GRAIN - got) * 4);
    /* the end of the track is when the decoder is done and everything it made has played;
     * try the lock only, so the output never waits behind a decode */
    if (got == 0 && g_eof && g_playing && SDL_TryLockMutex(g_mu) == 0) {
        if (g_dec && g_eof && ring_count() == 0) g_ended = true;
        SDL_UnlockMutex(g_mu);
    }
    int peak = 0;
    for (int i = 0; i < got * 2; i += 8) { int a = abs(buf[i]); if (a > peak) peak = a; }
    g_level = g_level * 0.8f + (peak / 32768.f) * 0.2f;
}
#endif

#ifdef __vita__
#include <psp2/audioout.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/processmgr.h>
static SceUID g_th = -1, g_dth = -1;
static volatile int g_want_rate = 48000;

static volatile bool g_hold;   /* back from being frozen: silent until aud_release */
static volatile bool g_prefer_bgm;   /* no plugin: the BGM port, which plays on in the background (bg.c) */
bool aud_held(void) { return g_hold; }
void aud_release(void) { g_hold = false; }
void aud_hold(void) { g_hold = true; }
void aud_prefer_bgm(bool on) { g_prefer_bgm = on; }

/* for the log: when the music ran short, and why (the decoder held up, or the ring empty) */
static volatile unsigned g_dry;          /* output grains with nothing to play while playing */
static volatile uint64_t g_dec_worst;    /* the longest one decode step took (us) */

/* decode thread: above the interface, below the output; on core 1 with the output */
static int dec_thread(SceSize args, void *argp) {
    (void)args; (void)argp;
    while (g_run) {
        uint64_t t0 = sceKernelGetProcessTimeWide();
        bool did = ring_decode();
        uint64_t dt = sceKernelGetProcessTimeWide() - t0;
        if (dt > g_dec_worst) g_dec_worst = dt;
        if (!did) sceKernelDelayThread(8000);
    }
    return 0;
}

/* (main thread, now and then) the log line about it, when something happened */
void aud_report(void) {
    static unsigned dry_seen;
    unsigned dry = g_dry;
    uint64_t worst = g_dec_worst;
    if (dry == dry_seen && worst < 300000) { g_lock_worst = g_dec_read_worst = g_frame_worst = 0; return; }
    mixtape_log("audio: ran dry for %u ms; slowest decode step %u ms (waiting for the lock %u ms, one card read %u ms); slowest frame %u ms; %u ms buffered",
            (dry - dry_seen) * GRAIN * 1000u / (unsigned)(g_want_rate ? g_want_rate : 48000),
            (unsigned)(worst / 1000), (unsigned)(g_lock_worst / 1000), (unsigned)(g_dec_read_worst / 1000), (unsigned)(g_frame_worst / 1000),
            ring_count() * 1000u / (unsigned)(g_want_rate ? g_want_rate : 48000));
    dry_seen = dry;
    g_dec_worst = g_lock_worst = g_dec_read_worst = g_frame_worst = 0;
}

static int out_thread(SceSize args, void *argp) {
    (void)args; (void)argp;
    /* The port is held only while there's music: after a second of silence it goes back, so
     * mixtapeshell (the SceShell plugin) can have the background music port. */
    int rate = 0, port = -1, idle = 0;
    static int16_t buf[2][GRAIN * 2];
    int b = 0, last_vol = -1;
    uint64_t last_out = 0;
    while (g_run) {
        if (port < 0) {
            if (!g_playing) { sceKernelDelayThread(20000); continue; }
            rate = g_want_rate;
            /* the voice port, not the BGM one: Mixtape's package sets ENABLE BGM PROXY (so mixtapeshell,
             * the plugin, can be heard while Mixtape is open), which routes an app's BGM port through
             * the home screen, where a theme's music may hold it (PORT_FULL). The voice port takes
             * the same rates and isn't involved. */
            last_out = 0;
            /* Without the plugin, the BGM port first: it's the one the system keeps playing while
             * Mixtape is in the background (bg.c). With it, the voice port, as before. */
            int bgm = -1;
            if (g_prefer_bgm) {
                bg_acquire_port();
                bgm = port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_BGM, GRAIN, rate, SCE_AUDIO_OUT_MODE_STEREO);
                if (port < 0) { bgm = -1; port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_VOICE, GRAIN, rate, SCE_AUDIO_OUT_MODE_STEREO); }
            } else {
                port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_VOICE, GRAIN, rate, SCE_AUDIO_OUT_MODE_STEREO);
                if (port < 0) bgm = port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_BGM, GRAIN, rate, SCE_AUDIO_OUT_MODE_STEREO);
            }
            static int logged;
            if (logged++ < 4) mixtape_log("audio: port 0x%08x (%s) at %d Hz", (unsigned)port, bgm == -1 ? "voice" : "bgm", rate);
            if (port < 0) { sceKernelDelayThread(200000); continue; }   /* someone else has it: try again */
            int vol[2] = { g_vol_pct * SCE_AUDIO_OUT_MAX_VOL / 100, g_vol_pct * SCE_AUDIO_OUT_MAX_VOL / 100 };
            sceAudioOutSetVolume(port, SCE_AUDIO_VOLUME_FLAG_L_CH | SCE_AUDIO_VOLUME_FLAG_R_CH, vol);
            last_vol = g_vol_pct;
            idle = 0;
        }
        if (g_want_rate != rate) {
            rate = g_want_rate;
            sceAudioOutSetConfig(port, GRAIN, rate, SCE_AUDIO_OUT_MODE_STEREO);
        }
        if (g_vol_pct != last_vol) {
            int vol[2] = { g_vol_pct * SCE_AUDIO_OUT_MAX_VOL / 100, g_vol_pct * SCE_AUDIO_OUT_MAX_VOL / 100 };
            sceAudioOutSetVolume(port, SCE_AUDIO_VOLUME_FLAG_L_CH | SCE_AUDIO_VOLUME_FLAG_R_CH, vol);
            last_vol = g_vol_pct;
        }
        /* A long gap between two outputs: Mixtape was frozen (PS, the screen locked) and is back.
         * What's buffered is from before; the music went on in the plugin meanwhile. Silence
         * until Mixtape's copy has caught up with it (pl_tick), so it never plays the stale part. */
        uint64_t now = (uint64_t)sceKernelGetSystemTimeWide();
        if (last_out && now - last_out > 250000 && g_playing) g_hold = true;
        last_out = now;
        if (g_hold) memset(buf[b], 0, sizeof buf[b]);
        else {
            if (g_playing && ring_count() == 0 && !g_eof) g_dry++;
            ring_take(buf[b]);   /* never touches the memory card */
        }
        sceAudioOutOutput(port, buf[b]);   /* blocks until the hardware wants more: paces us */
        b ^= 1;
        idle = g_playing ? 0 : idle + 1;
        if (idle > 48) {   /* about a second of silence */
            sceAudioOutOutput(port, NULL);
            sceAudioOutReleasePort(port);
            port = -1;
        }
    }
    if (port >= 0) { sceAudioOutOutput(port, NULL); sceAudioOutReleasePort(port); }
    return 0;
}
static bool out_start(void) {
    g_ring_mu = SDL_CreateMutex();
    g_run = true;
    g_th = sceKernelCreateThread("mixtape_audio", out_thread, 0x10000100 - 10, 0x10000, 0, 0x20000 /* CPU core 1 */, NULL);
    g_dth = sceKernelCreateThread("mixtape_decode", dec_thread, 0x10000100 - 5, 0x40000, 0, 0x20000, NULL);
    return g_th >= 0 && g_dth >= 0 && sceKernelStartThread(g_th, 0, NULL) >= 0 && sceKernelStartThread(g_dth, 0, NULL) >= 0;
}
static void out_stop(void) {
    g_run = false;
    if (g_dth >= 0) { sceKernelWaitThreadEnd(g_dth, NULL, NULL); sceKernelDeleteThread(g_dth); g_dth = -1; }
    if (g_th >= 0) { sceKernelWaitThreadEnd(g_th, NULL, NULL); sceKernelDeleteThread(g_th); g_th = -1; }
}
static void out_rate(int r) { g_want_rate = r; }
#elif defined(__psp__)
/* The PSP's own output, like the Vita's: threads of ours with 256 KB stacks (SDL's PSP audio
 * thread gets 32 KB, which the decoders overflow).
 *   decode thread (0x16): reads the file and decodes into the ring, up to 1.5 s ahead
 *   output thread (0x12): copies the ring to the hardware; never touches the Memory Stick
 * 44.1 kHz (nearly every MP3) plays on a plain hardware channel at the PSP's native rate; other
 * rates go through the resampling channel. Both run above the interface (0x20). */
#include <pspaudio.h>
#include <pspsdk.h>
#include <pspthreadman.h>
static SceUID g_th = -1, g_dth = -1;
static volatile int g_want_rate = 44100;

static int dec_thread(SceSize args, void *argp) {
    (void)args; (void)argp;
    pspSdkDisableFPUExceptions();   /* per thread (see as_app.c) */
    while (g_run) if (!ring_decode()) sceKernelDelayThread(8000);
    return 0;
}

static int ch_open(int rate) {   /* returns a channel (>= 0), PSP_SRC (-2) or -1 */
    if (rate == 44100) return sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL, GRAIN, PSP_AUDIO_FORMAT_STEREO);
    return sceAudioSRCChReserve(GRAIN, rate, 2) >= 0 ? -2 : -1;
}
static void ch_close(int ch) {   /* waits for what's queued to play out */
    if (ch >= 0) while (sceAudioChRelease(ch) < 0) sceKernelDelayThread(1000);
    else if (ch == -2) while (sceAudioSRCChRelease() < 0) sceKernelDelayThread(1000);
}

static int out_thread(SceSize args, void *argp) {
    (void)args; (void)argp;
    pspSdkDisableFPUExceptions();
    int rate = g_want_rate, ch = ch_open(rate);
    static int16_t buf[2][GRAIN * 2] __attribute__((aligned(64)));
    int b = 0;
    while (g_run) {
        if (g_want_rate != rate || ch == -1) {   /* a new rate: let the channel drain, then reopen it */
            ch_close(ch);
            rate = g_want_rate;
            ch = ch_open(rate);
            if (ch == -1) { sceKernelDelayThread(20000); continue; }
        }
        ring_take(buf[b]);
        if (ch >= 0) sceAudioOutputPannedBlocking(ch, PSP_AUDIO_VOLUME_MAX, PSP_AUDIO_VOLUME_MAX, buf[b]);
        else sceAudioSRCOutputBlocking(PSP_AUDIO_VOLUME_MAX, buf[b]);   /* both block until the hardware wants more */
        b ^= 1;
    }
    ch_close(ch);
    return 0;
}
static bool out_start(void) {
    g_ring_mu = SDL_CreateMutex();
    g_run = true;
    g_th = sceKernelCreateThread("mixtape_audio", out_thread, 0x12, 256 * 1024, PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU, NULL);
    g_dth = sceKernelCreateThread("mixtape_decode", dec_thread, 0x16, 256 * 1024, PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU, NULL);
    return g_th >= 0 && g_dth >= 0 && sceKernelStartThread(g_th, 0, NULL) >= 0 && sceKernelStartThread(g_dth, 0, NULL) >= 0;
}
static void out_stop(void) {
    g_run = false;
    if (g_dth >= 0) { sceKernelWaitThreadEnd(g_dth, NULL); sceKernelDeleteThread(g_dth); g_dth = -1; }
    if (g_th >= 0) { sceKernelWaitThreadEnd(g_th, NULL); sceKernelDeleteThread(g_th); g_th = -1; }
}
static void out_rate(int r) { if (r >= 8000 && r <= 48000) g_want_rate = r; }
#else
static SDL_AudioDeviceID g_dev;
static int g_dev_rate;
static void sdl_cb(void *u, Uint8 *stream, int len) { (void)u; fill((int16_t *)stream, len / 4); }
static void out_rate(int r) {
    if (g_dev && g_dev_rate == r) return;
    if (g_dev) SDL_CloseAudioDevice(g_dev);
    SDL_AudioSpec want = { 0 }, have;
    want.freq = r; want.format = AUDIO_S16SYS; want.channels = 2; want.samples = 2048; want.callback = sdl_cb;
    g_dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    g_dev_rate = r;
    if (g_dev) SDL_PauseAudioDevice(g_dev, 0);
}
static bool out_start(void) {
    if (getenv("ASTRO_SHOT")) return true;   /* screenshots: no sound */
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) return false;
    out_rate(44100);
    return g_dev != 0;
}
static void out_stop(void) { if (g_dev) SDL_CloseAudioDevice(g_dev); g_dev = 0; }
#endif

#ifndef MIXTAPE_RING
static void ring_flush(void) {}
#endif

/* ------------------------------------------------------------------ API */
bool aud_init(void) {
    dec_global_init();
    g_mu = SDL_CreateMutex();
    return out_start();
}

void aud_shutdown(void) {
    out_stop();
    aud_unload();
    SDL_DestroyMutex(g_mu);
}

void aud_unload(void) {
    SDL_LockMutex(g_mu);
    Dec *d = g_dec;
    g_dec = NULL;
    g_playing = false;
    g_ended = g_eof = false;
    g_length = 0;
    g_pos_pub = 0;
    ring_flush();
    SDL_UnlockMutex(g_mu);
    if (d) d->close(d);
}

bool aud_load(const char *path, double start, bool play, double length_hint) {
    aud_unload();
    Dec *d = dec_open(path);
    if (!d) return false;
    if (start > 0.5 && d->seek) d->seek(d, start); else start = 0;
    int out, decim;
    plan_rate(d->rate, &out, &decim);
#if defined(__vita__) || defined(__psp__)
    out_rate(out);
#else
    if (!getenv("ASTRO_SHOT")) out_rate(out);
#endif
    SDL_LockMutex(g_mu);
    g_dec = d;
    g_src_rate = d->rate;
    g_out_rate = out;
    g_decim = decim;
    g_base = start;
    g_frames = 0;
    g_length = d->length > 0 ? d->length : length_hint;
    g_ended = g_eof = false;
    g_playing = play;
    g_pos_pub = (float)start;
    ring_flush();
    SDL_UnlockMutex(g_mu);
    if (d->pause && !play) d->pause(d, true);
    return true;
}

bool aud_loaded(void) { return g_dec != NULL; }
void aud_set_volume(int pct) { if (pct < 0) pct = 0; if (pct > 100) pct = 100; g_vol_pct = pct; }
int aud_volume(void) { return g_vol_pct; }
bool aud_playing(void) { return g_dec && g_playing; }

void aud_set_playing(bool on) {
    SDL_LockMutex(g_mu);
    if (g_dec && g_playing != on) {
        g_playing = on;
        if (g_dec->pause) g_dec->pause(g_dec, !on);
    }
    SDL_UnlockMutex(g_mu);
}

#ifndef __vita__
void aud_report(void) {}
bool aud_held(void) { return false; }
void aud_release(void) {}
void aud_hold(void) {}
void aud_prefer_bgm(bool on) { (void)on; }
#endif

double aud_position(void) {
    if (!g_dec) return 0;
    /* a hardware decoder may report a new rate after open: follow it (rare, so lock only then) */
    if (g_dec->rate != g_src_rate) {
        int out = 0, decim;
        SDL_LockMutex(g_mu);
        if (g_dec && g_dec->rate != g_src_rate) {
            plan_rate(g_dec->rate, &out, &decim);
            g_src_rate = g_dec->rate; g_out_rate = out; g_decim = decim;
        }
        SDL_UnlockMutex(g_mu);
        /* outside the lock: on desktop, reopening the device waits for the callback */
#if defined(__vita__) || defined(__psp__)
        if (out) out_rate(out);
#else
        if (out && !getenv("ASTRO_SHOT")) out_rate(out);
#endif
    }
    double p = g_pos_pub;
#ifdef MIXTAPE_RING
    if (g_out_rate > 0) p -= (double)ring_count() / g_out_rate;   /* decoded ahead, not heard yet */
#endif
    if (g_length > 0 && p > g_length) p = g_length;
    return p < 0 ? 0 : p;
}

double aud_length(void) { return g_length; }

void aud_seek(double sec) {
    SDL_LockMutex(g_mu);
    if (g_dec && g_dec->seek) {
        if (g_length > 0) sec = AS_CLAMP(sec, 0.0, AS_MAX(0.0, g_length - 0.25));
        if (sec < 0) sec = 0;
        if (g_dec->seek(g_dec, sec)) { g_base = sec; g_frames = 0; g_ended = g_eof = false; g_pos_pub = (float)sec; ring_flush(); }
    }
    SDL_UnlockMutex(g_mu);
}

bool aud_take_ended(void) {
    if (!g_ended || !g_dec) return false;
    SDL_LockMutex(g_mu);
    bool e = g_ended;
    g_ended = false;
    g_playing = false;
    SDL_UnlockMutex(g_mu);
    return e;
}

float aud_level(void) { return g_level; }
