/* Decoder implementations. The single-file libraries are compiled here (with warnings off for
 * this file only, see CMakeLists.txt). */
#define DR_MP3_IMPLEMENTATION
#define DR_MP3_NO_STDIO
#include "dr_mp3.h"
#define DR_FLAC_IMPLEMENTATION
#include "dr_flac.h"
#define DR_WAV_IMPLEMENTATION
#include "dr_wav.h"
#undef STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"
#undef L
#undef C
#undef R

#include "decoders.h"
#include <errno.h>
void mixtape_log(const char *fmt, ...);   /* main.c: the PSP log */
#include "mc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __vita__
const char *const MIXTAPE_EXTS[] = { "mp3", "flac", "ogg", "oga", "wav", "m4a", "aac", "mp4", NULL };
#else
const char *const MIXTAPE_EXTS[] = { "mp3", "flac", "ogg", "oga", "wav", NULL };
#endif

static Dec *new_dec(void) { return calloc(1, sizeof(Dec)); }

/* ------------------------------------------------------------------ MP3
 * dr_mp3 seeks by decoding from the start, which takes seconds on the Vita for a long track.
 * Instead we seek by byte: estimate where the time falls (the Xing table of contents for VBR
 * files, plain proportion for CBR), restart the decoder there, and count time from the target.
 * The length comes from the Xing/Info/VBRI header or, for CBR, from the size and bitrate. */
typedef struct {
    FILE *f;
    drmp3 mp3;
    bool ok;
    long long start, end;   /* audio bytes: after the ID3v2 tag, before an ID3v1 tag */
    long long base;         /* where the current decoder instance began */
    double t0;              /* time at base */
    uint64_t frames;        /* PCM frames read since base */
    uint8_t toc[100];
    bool has_toc;
    int spf;                /* samples per frame: 1152 (MPEG-1) or 576 */
} Mp3;

/* the longest one read from the card took (us), for audio.c's log line */
volatile uint64_t g_dec_read_worst;
static size_t mp3_read_cb(void *u, void *buf, size_t n) {
    Mp3 *m = u;
    long pos = ftell(m->f);
    if (pos >= m->end) return 0;
    if (pos + (long long)n > m->end) n = (size_t)(m->end - pos);
    uint64_t t0 = as_ticks_us();
    size_t r = fread(buf, 1, n, m->f);
    uint64_t dt = as_ticks_us() - t0;
    if (dt > g_dec_read_worst) g_dec_read_worst = dt;
    return r;
}
static drmp3_bool32 mp3_seek_cb(void *u, int off, drmp3_seek_origin o) {
    Mp3 *m = u;
    return fseek(m->f, o == drmp3_seek_origin_start ? (long)(m->base + off) : off, o == drmp3_seek_origin_start ? SEEK_SET : SEEK_CUR) == 0;
}

static const int BR[2][16] = {   /* layer III kbps: MPEG-1, MPEG-2/2.5 */
    { 0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0 },
    { 0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160, 0 },
};
static const int SR[3][3] = { { 44100, 48000, 32000 }, { 22050, 24000, 16000 }, { 11025, 12000, 8000 } };

static void mp3_probe(Mp3 *m, double *length) {
    uint8_t b[4096];
    fseek(m->f, (long)m->start, SEEK_SET);
    size_t n = fread(b, 1, sizeof b, m->f);
    for (size_t i = 0; i + 4 < n; i++) {
        if (b[i] != 0xFF || (b[i + 1] & 0xE0) != 0xE0) continue;
        int ver = (b[i + 1] >> 3) & 3, layer = (b[i + 1] >> 1) & 3, bri = b[i + 2] >> 4, sri = (b[i + 2] >> 2) & 3;
        if (ver == 1 || layer != 1 || bri == 0 || bri == 15 || sri == 3) continue;   /* layer III only */
        int vi = ver == 3 ? 0 : ver == 2 ? 1 : 2, mono = (b[i + 3] >> 6) == 3;
        int rate = SR[vi][sri], kbps = BR[vi ? 1 : 0][bri], spf = vi ? 576 : 1152;
        m->start += (long long)i;   /* first real frame */
        m->spf = spf;
        size_t xo = i + 4 + (vi == 0 ? (mono ? 17 : 32) : (mono ? 9 : 17));
        if (xo + 120 < n && (!memcmp(b + xo, "Xing", 4) || !memcmp(b + xo, "Info", 4))) {
            uint32_t flags = (uint32_t)b[xo + 4] << 24 | b[xo + 5] << 16 | b[xo + 6] << 8 | b[xo + 7];
            size_t o = xo + 8;
            uint32_t frames = 0;
            if (flags & 1) { frames = (uint32_t)b[o] << 24 | b[o + 1] << 16 | b[o + 2] << 8 | b[o + 3]; o += 4; }
            if (flags & 2) o += 4;
            if ((flags & 4) && o + 100 <= n) { memcpy(m->toc, b + o, 100); m->has_toc = true; }
            if (frames) { *length = (double)frames * spf / rate; return; }
        } else if (i + 36 + 18 < n && !memcmp(b + i + 36, "VBRI", 4)) {
            const uint8_t *v = b + i + 36;
            uint32_t frames = (uint32_t)v[14] << 24 | v[15] << 16 | v[16] << 8 | v[17];
            if (frames) { *length = (double)frames * spf / rate; return; }
        }
        if (kbps) *length = (double)(m->end - m->start) * 8.0 / (kbps * 1000.0);
        return;
    }
}

static bool mp3_restart(Mp3 *m, long long at, double t) {
    if (m->ok) drmp3_uninit(&m->mp3);
    m->ok = false;
    m->base = at;
    m->t0 = t;
    m->frames = 0;
    fseek(m->f, (long)at, SEEK_SET);
    m->ok = drmp3_init(&m->mp3, mp3_read_cb, mp3_seek_cb, m, NULL);
    return m->ok;
}

static int mp3_read(Dec *d, int16_t *out, int frames) {
    Mp3 *m = d->h;
    if (!m->ok) return 0;
    drmp3_uint64 n = drmp3_read_pcm_frames_s16(&m->mp3, (drmp3_uint64)frames, out);
    m->frames += n;
    return (int)n;
}
/* Byte offset where `sec` falls: the Xing table for VBR files, plain proportion otherwise. */
static long long mp3_offset(const Mp3 *m, double length, double sec) {
    if (sec <= 0.05 || length <= 0) return m->start;
    double r = AS_CLAMP(sec / length, 0.0, 0.999);
    double frac;
    if (m->has_toc) {   /* the table maps percent of time to 1/256ths of the file */
        int p = (int)(r * 100.0);
        double a = m->toc[p], bnext = p < 99 ? m->toc[p + 1] : 256.0;
        frac = (a + (bnext - a) * (r * 100.0 - p)) / 256.0;
    } else frac = r;
    return m->start + (long long)(frac * (double)(m->end - m->start));
}
static bool mp3_seek(Dec *d, double sec) {
    Mp3 *m = d->h;
    long long at = mp3_offset(m, d->length, sec);
    return mp3_restart(m, at, sec <= 0.05 ? 0 : sec);
}
static double mp3_tell(Dec *d) { Mp3 *m = d->h; return m->t0 + (m->ok && d->rate ? (double)m->frames / d->rate : 0); }
static void mp3_close(Dec *d) { Mp3 *m = d->h; if (m->ok) drmp3_uninit(&m->mp3); if (m->f) fclose(m->f); free(m); free(d); }

/* Finds the audio bytes (between the ID3v2 and ID3v1 tags), the first frame and the length. */
static void mp3_scan(Mp3 *m, double *length) {
    fseek(m->f, 0, SEEK_END);
    m->end = ftell(m->f);
    uint8_t h[10];
    fseek(m->f, 0, SEEK_SET);
    if (fread(h, 1, 10, m->f) == 10 && !memcmp(h, "ID3", 3))
        m->start = 10 + ((h[6] & 127) << 21 | (h[7] & 127) << 14 | (h[8] & 127) << 7 | (h[9] & 127)) + ((h[5] & 0x10) ? 10 : 0);
    if (m->end > 128) {
        fseek(m->f, (long)(m->end - 128), SEEK_SET);
        if (fread(h, 1, 3, m->f) == 3 && !memcmp(h, "TAG", 3)) m->end -= 128;
    }
    mp3_probe(m, length);
}

static Dec *open_mp3(const char *path) {
    Mp3 *m = calloc(1, sizeof *m);
    if (!m || !(m->f = fopen(path, "rb"))) { free(m); return NULL; }
    Dec *d = new_dec();
    mp3_scan(m, &d->length);
    if (!mp3_restart(m, m->start, 0)) { fclose(m->f); free(m); free(d); return NULL; }
    d->h = m;
    d->rate = (int)m->mp3.sampleRate;
    d->channels = (int)m->mp3.channels;
    d->read = mp3_read; d->seek = mp3_seek; d->tell = mp3_tell; d->close = mp3_close;
    return d;
}

/* ------------------------------------------------------------------ FLAC */
static int flac_read(Dec *d, int16_t *out, int frames) {
    drflac *f = d->h;
    if (f->channels <= 2) return (int)drflac_read_pcm_frames_s16(f, (drflac_uint64)frames, out);
    /* more than two channels: keep front left / right */
    int16_t tmp[1024 * 8];
    int got = 0;
    while (got < frames) {
        int want = AS_MIN(frames - got, (int)(sizeof tmp / sizeof tmp[0]) / f->channels);
        int n = (int)drflac_read_pcm_frames_s16(f, (drflac_uint64)want, tmp);
        for (int i = 0; i < n; i++) { out[(got + i) * 2] = tmp[i * f->channels]; out[(got + i) * 2 + 1] = tmp[i * f->channels + 1]; }
        got += n;
        if (n < want) break;
    }
    return got;
}
static bool flac_seek(Dec *d, double s) { drflac *f = d->h; return drflac_seek_to_pcm_frame(f, (drflac_uint64)(s * f->sampleRate)); }
static void flac_close(Dec *d) { drflac_close(d->h); free(d); }
static Dec *open_flac(const char *path) {
    drflac *f = drflac_open_file(path, NULL);
    if (!f) return NULL;
    Dec *d = new_dec();
    d->h = f;
    d->rate = (int)f->sampleRate;
    d->channels = f->channels > 2 ? 2 : f->channels;
    d->length = f->sampleRate ? (double)f->totalPCMFrameCount / f->sampleRate : 0;
    d->read = flac_read; d->seek = flac_seek; d->close = flac_close;
    return d;
}

/* ------------------------------------------------------------------ WAV */
static int wav_read(Dec *d, int16_t *out, int frames) {
    drwav *w = d->h;
    if (w->channels <= 2) return (int)drwav_read_pcm_frames_s16(w, (drwav_uint64)frames, out);
    int16_t tmp[1024 * 8];
    int got = 0;
    while (got < frames) {
        int want = AS_MIN(frames - got, (int)(sizeof tmp / sizeof tmp[0]) / w->channels);
        int n = (int)drwav_read_pcm_frames_s16(w, (drwav_uint64)want, tmp);
        for (int i = 0; i < n; i++) { out[(got + i) * 2] = tmp[i * w->channels]; out[(got + i) * 2 + 1] = tmp[i * w->channels + 1]; }
        got += n;
        if (n < want) break;
    }
    return got;
}
static bool wav_seek(Dec *d, double s) { drwav *w = d->h; return drwav_seek_to_pcm_frame(w, (drwav_uint64)(s * w->sampleRate)); }
static void wav_close(Dec *d) { drwav_uninit(d->h); free(d->h); free(d); }
static Dec *open_wav(const char *path) {
    drwav *w = calloc(1, sizeof *w);
    if (!w || !drwav_init_file(w, path, NULL)) { free(w); return NULL; }
    Dec *d = new_dec();
    d->h = w;
    d->rate = (int)w->sampleRate;
    d->channels = w->channels > 2 ? 2 : w->channels;
    d->length = w->sampleRate ? (double)w->totalPCMFrameCount / w->sampleRate : 0;
    d->read = wav_read; d->seek = wav_seek; d->close = wav_close;
    return d;
}

/* ------------------------------------------------------------------ Ogg Vorbis */
static int ogg_read(Dec *d, int16_t *out, int frames) {
    return stb_vorbis_get_samples_short_interleaved(d->h, d->channels, out, frames * d->channels);
}
static bool ogg_seek(Dec *d, double s) { return stb_vorbis_seek(d->h, (unsigned)(s * d->rate)) != 0; }
static void ogg_close(Dec *d) { stb_vorbis_close(d->h); free(d); }
static Dec *open_ogg(const char *path) {
    int err = 0;
    stb_vorbis *v = stb_vorbis_open_filename(path, &err, NULL);
    if (!v) return NULL;
    stb_vorbis_info in = stb_vorbis_get_info(v);
    Dec *d = new_dec();
    d->h = v;
    d->rate = (int)in.sample_rate;
    d->channels = in.channels >= 2 ? 2 : 1;   /* stb_vorbis mixes down for us */
    d->length = stb_vorbis_stream_length_in_seconds(v);
    d->read = ogg_read; d->seek = ogg_seek; d->close = ogg_close;
    return d;
}

/* ------------------------------------------------------------------ M4A / AAC (Vita) */
#ifdef __vita__
#include <malloc.h>
#include <psp2/avplayer.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/sysmodule.h>

typedef struct {
    SceAvPlayerHandle h;
    int16_t buf[4096 * 2];
    int have, used;       /* frames in buf, frames consumed */
    int waited;           /* read() calls with nothing ready before playback started */
    bool started;
} Av;

static void *av_alloc(void *a, uint32_t align, uint32_t size) { (void)a; return memalign(align < 16 ? 16 : align, size); }
static void av_free(void *a, void *p) { (void)a; free(p); }

static int av_read(Dec *d, int16_t *out, int frames) {
    Av *a = d->h;
    int got = 0;
    while (got < frames) {
        if (a->used >= a->have) {
            if (!sceAvPlayerIsActive(a->h)) {
                if (a->started || ++a->waited > 400) return got ? got : 0;   /* finished (or never started) */
                return got ? got : -1;
            }
            SceAvPlayerFrameInfo fr;
            memset(&fr, 0, sizeof fr);
            if (!sceAvPlayerGetAudioData(a->h, &fr) || !fr.pData) return got ? got : -1;
            a->started = true;
            int ch = fr.details.audio.channelCount, n = (int)(fr.details.audio.size / (2 * (ch ? ch : 1)));
            if (ch < 1 || ch > 2 || n <= 0) continue;
            if ((int)fr.details.audio.sampleRate != d->rate && fr.details.audio.sampleRate) d->rate = (int)fr.details.audio.sampleRate;
            n = AS_MIN(n, 4096);
            const int16_t *s = (const int16_t *)fr.pData;
            for (int i = 0; i < n; i++) {   /* always hand out stereo */
                a->buf[i * 2] = s[i * ch];
                a->buf[i * 2 + 1] = s[i * ch + (ch - 1)];
            }
            a->have = n; a->used = 0;
        }
        int take = AS_MIN(frames - got, a->have - a->used);
        memcpy(out + got * 2, a->buf + a->used * 2, (size_t)take * 4);
        a->used += take;
        got += take;
    }
    return got;
}
static bool av_seek(Dec *d, double s) { Av *a = d->h; a->have = a->used = 0; return sceAvPlayerJumpToTime(a->h, (uint64_t)(s * 1000)) >= 0; }
static double av_tell(Dec *d) { Av *a = d->h; return sceAvPlayerCurrentTime(a->h) / 1000.0; }
static void av_pause(Dec *d, bool p) { Av *a = d->h; if (p) sceAvPlayerPause(a->h); else sceAvPlayerResume(a->h); }
static void av_close(Dec *d) { Av *a = d->h; sceAvPlayerStop(a->h); sceAvPlayerClose(a->h); free(a); free(d); }

static Dec *open_av(const char *path) {
    SceAvPlayerInitData init;
    memset(&init, 0, sizeof init);
    init.memoryReplacement.allocate = av_alloc;
    init.memoryReplacement.deallocate = av_free;
    init.memoryReplacement.allocateTexture = av_alloc;
    init.memoryReplacement.deallocateTexture = av_free;
    init.basePriority = 0xA0;
    init.numOutputVideoFrameBuffers = 2;
    init.autoStart = SCE_TRUE;
    SceAvPlayerHandle h = sceAvPlayerInit(&init);
    if (h == 0 || ((unsigned)h >> 24) == 0x80) return NULL;
    if (sceAvPlayerAddSource(h, path) < 0) { sceAvPlayerClose(h); return NULL; }
    Av *a = calloc(1, sizeof *a);
    a->h = h;
    Dec *d = new_dec();
    d->h = a;
    d->rate = 48000;   /* corrected by the first decoded frame */
    d->channels = 2;
    d->read = av_read; d->seek = av_seek; d->tell = av_tell; d->pause = av_pause; d->close = av_close;
    return d;
}
void dec_global_init(void) { sceSysmoduleLoadModule(SCE_SYSMODULE_AVPLAYER); }
#elif !defined(__psp__)
void dec_global_init(void) {}
#endif

/* ------------------------------------------------------------------ MP3 on the Media Engine (PSP)
 * The PSP decodes MP3 on its second processor (sceMp3), the way the system's own music player
 * does: the main CPU only copies file bytes in, so playback costs little battery and leaves the
 * CPU to the interface. Seeking restarts the decoder at a frame found near mp3_offset(). If the
 * modules don't load or a file won't initialise, dr_mp3 above plays it instead. */
#ifdef __psp__
#include <malloc.h>
#include <pspkerneltypes.h>   /* SceOff, which pspmp3.h uses without including */
#include <pspmp3.h>
#include <psputility.h>
#define ME_MP3BUF (32 * 1024)
#define ME_PCMBUF (16 * 1152 / 2)   /* two frames of 1152 stereo samples */
static bool g_me_ok;

typedef struct {
    Mp3 m;                  /* file, bounds, Xing table: shared with the software path */
    int handle;
    uint8_t *mp3buf, *pcmbuf;
    double t0;              /* time at the restart point */
    uint64_t frames;
    const int16_t *pend;    /* decoded but not yet handed out */
    int pend_n, pend_ch;
    bool eof;
} MeMp3;

/* Tops up the stream buffer from the file once at least `min` bytes of it are free, so the
 * Memory Stick sees a few large reads instead of one small read per frame. */
static void me_feed(MeMp3 *e, int min) {
    SceUChar8 *dst;
    SceInt32 want = 0, pos = 0;
    if (sceMp3GetInfoToAddStreamData(e->handle, &dst, &want, &pos) < 0 || want <= 0 || want < min) return;
    if (pos >= e->m.end) return;
    if (pos + want > e->m.end) want = (SceInt32)(e->m.end - pos);
    fseek(e->m.f, (long)pos, SEEK_SET);
    size_t n = fread(dst, 1, (size_t)want, e->m.f);
    sceMp3NotifyAddStreamData(e->handle, (SceInt32)n);
}

/* The next frame header at or after `at` whose successor is a header too (so a stray 0xFFE in
 * the audio data isn't mistaken for one). */
static long long me_sync(MeMp3 *e, long long at) {
    if (at <= e->m.start) return e->m.start;
    uint8_t b[4096];
    fseek(e->m.f, (long)at, SEEK_SET);
    size_t n = fread(b, 1, sizeof b, e->m.f);
    for (size_t i = 0; i + 4 < n; i++) {
        if (b[i] != 0xFF || (b[i + 1] & 0xE0) != 0xE0) continue;
        int ver = (b[i + 1] >> 3) & 3, layer = (b[i + 1] >> 1) & 3, bri = b[i + 2] >> 4, sri = (b[i + 2] >> 2) & 3;
        if (ver == 1 || layer != 1 || bri == 0 || bri == 15 || sri == 3) continue;
        int vi = ver == 3 ? 0 : ver == 2 ? 1 : 2, pad = (b[i + 2] >> 1) & 1;
        int len = (vi ? 72 : 144) * BR[vi ? 1 : 0][bri] * 1000 / SR[vi][sri] + pad;
        size_t j = i + (size_t)len;
        if (len < 24 || j + 2 > n) continue;
        if (b[j] == 0xFF && (b[j + 1] & 0xE0) == 0xE0) return at + (long long)i;
    }
    return at;
}

static bool me_restart(MeMp3 *e, long long at, double t) {
    if (e->handle >= 0) { sceMp3ReleaseMp3Handle(e->handle); e->handle = -1; }
    at = me_sync(e, at);
    SceMp3InitArg a;
    memset(&a, 0, sizeof a);
    a.mp3StreamStart = at;
    a.mp3StreamEnd = e->m.end;
    a.mp3Buf = e->mp3buf; a.mp3BufSize = ME_MP3BUF;
    a.pcmBuf = e->pcmbuf; a.pcmBufSize = ME_PCMBUF;
    e->handle = sceMp3ReserveMp3Handle(&a);
    if (e->handle < 0) { mixtape_log("media engine: reserve %08x", (unsigned)e->handle); return false; }
    me_feed(e, 1);
    int ir = sceMp3Init(e->handle);
    if (ir < 0) { mixtape_log("media engine: init %08x at byte %lld", (unsigned)ir, at); sceMp3ReleaseMp3Handle(e->handle); e->handle = -1; return false; }
    sceMp3SetLoopNum(e->handle, 0);
    e->t0 = t;
    e->frames = 0;
    e->pend_n = 0;
    e->eof = false;
    return true;
}

static int me_read(Dec *d, int16_t *out, int frames) {
    MeMp3 *e = d->h;
    if (e->handle < 0) return 0;
    int got = 0, tries = 0;
    while (got < frames) {
        if (e->pend_n > 0) {
            int k = AS_MIN(e->pend_n, frames - got);
            if (e->pend_ch == 2) memcpy(out + got * 2, e->pend, (size_t)k * 4);
            else for (int i = 0; i < k; i++) out[(got + i) * 2] = out[(got + i) * 2 + 1] = e->pend[i];
            e->pend += k * e->pend_ch;
            e->pend_n -= k;
            got += k;
            continue;
        }
        if (e->eof) break;
        if (sceMp3CheckStreamDataNeeded(e->handle) > 0) me_feed(e, 8 * 1024);
        SceShort16 *pcm = NULL;
        int bytes = sceMp3Decode(e->handle, &pcm);
        if (bytes <= 0 || !pcm) {
            /* starved (feed whatever fits and try again, once) or the end of the stream */
            if (tries++ < 1 && sceMp3CheckStreamDataNeeded(e->handle) > 0) { me_feed(e, 1); continue; }
            e->eof = true;
            break;
        }
        /* a frame is spf samples; mono files may come out mono */
        e->pend_ch = e->m.spf && bytes <= e->m.spf * 2 ? 1 : 2;
        e->pend = pcm;
        e->pend_n = bytes / (2 * e->pend_ch);
    }
    e->frames += (uint64_t)got;
    return got;
}
static bool me_seek(Dec *d, double sec) {
    MeMp3 *e = d->h;
    long long at = mp3_offset(&e->m, d->length, sec);
    return me_restart(e, at, sec <= 0.05 ? 0 : sec);
}
static double me_tell(Dec *d) { MeMp3 *e = d->h; return e->t0 + (d->rate ? (double)e->frames / d->rate : 0); }
static void me_free(MeMp3 *e) {
    if (e->handle >= 0) sceMp3ReleaseMp3Handle(e->handle);
    if (e->m.f) fclose(e->m.f);
    free(e->mp3buf);
    free(e->pcmbuf);
    free(e);
}
static void me_close(Dec *d) { me_free(d->h); free(d); }

static Dec *open_me_mp3(const char *path) {
    if (!g_me_ok) return NULL;
    MeMp3 *e = calloc(1, sizeof *e);
    if (!e) return NULL;
    e->handle = -1;
    e->mp3buf = memalign(64, ME_MP3BUF);
    e->pcmbuf = memalign(64, ME_PCMBUF);
    if (!e->mp3buf || !e->pcmbuf || !(e->m.f = fopen(path, "rb"))) { me_free(e); return NULL; }
    double length = 0;
    mp3_scan(&e->m, &length);
    if (!e->m.spf || !me_restart(e, e->m.start, 0)) { me_free(e); return NULL; }
    int rate = sceMp3GetSamplingRate(e->handle);
    if (rate <= 0) { me_free(e); return NULL; }
    Dec *d = new_dec();
    d->h = e;
    d->rate = rate;
    d->channels = 2;   /* mono is widened in me_read */
    d->length = length;
    d->read = me_read; d->seek = me_seek; d->tell = me_tell; d->close = me_close;
    return d;
}

void dec_global_init(void) {
    int a = sceUtilityLoadModule(PSP_MODULE_AV_AVCODEC), b = sceUtilityLoadModule(PSP_MODULE_AV_MP3);
    /* 0x80020139: already loaded (by the system or a plugin), which is fine */
    bool la = a >= 0 || (unsigned)a == 0x80020139u, lb = b >= 0 || (unsigned)b == 0x80020139u;
    int r = la && lb ? sceMp3InitResource() : -1;
    g_me_ok = la && lb && r >= 0;
    mixtape_log("media engine: avcodec %08x, mp3 %08x, init %08x -> %s", (unsigned)a, (unsigned)b, (unsigned)r, g_me_ok ? "on" : "off");
}
#endif

/* ------------------------------------------------------------------ dispatch by content */
Dec *dec_open(const char *path) {
    uint8_t m[12] = { 0 };
    FILE *f = fopen(path, "rb");
    if (!f) { mixtape_log("play: can't open %s (errno %d)", path, errno); return NULL; }
    size_t n = fread(m, 1, sizeof m, f);
    fclose(f);
    if (n >= 4 && !memcmp(m, "fLaC", 4)) return open_flac(path);
    if (n >= 4 && !memcmp(m, "OggS", 4)) return open_ogg(path);
    if (n >= 12 && !memcmp(m, "RIFF", 4) && !memcmp(m + 8, "WAVE", 4)) return open_wav(path);
#ifdef __vita__
    if (n >= 8 && !memcmp(m + 4, "ftyp", 4)) return open_av(path);
    const char *e = mc_ext(path);
    if (!mc_strcasecmp(e, "aac") || !mc_strcasecmp(e, "m4a")) return open_av(path);
#endif
    /* FLAC behind an ID3 tag, or MP3 */
    const char *e2 = mc_ext(path);
    if (!mc_strcasecmp(e2, "flac")) return open_flac(path);
#ifdef __psp__
    Dec *me = open_me_mp3(path);
    if (me) { mixtape_log("decoder: media engine mp3, %d Hz", me->rate); return me; }
    Dec *sw = open_mp3(path);
    mixtape_log("decoder: software mp3%s", sw ? "" : " failed too");
    return sw;
#else
    Dec *d = open_mp3(path);
    if (!d) mixtape_log("play: not an MP3 the decoder can read: %s (starts %02x %02x %02x %02x)", path, m[0], m[1], m[2], m[3]);
    return d;
#endif
}
