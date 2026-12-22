/* Audio decoders behind one small interface. Software: MP3 (dr_mp3), FLAC (dr_flac), WAV (dr_wav),
 * Ogg Vorbis (stb_vorbis), on every platform. On the Vita, M4A / AAC / MP4 audio also plays
 * through the system's hardware decoder (SceAvPlayer). */
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct Dec Dec;
struct Dec {
    int rate, channels;   /* channels as read() delivers them (1 or 2; more are folded to 2) */
    double length;        /* seconds; 0 = unknown */
    /* Interleaved s16. Returns frames read; 0 = end of stream; -1 = nothing ready yet. */
    int    (*read)(Dec *d, int16_t *out, int frames);
    bool   (*seek)(Dec *d, double sec);
    double (*tell)(Dec *d);           /* NULL: the engine counts frames */
    void   (*pause)(Dec *d, bool p);  /* NULL: nothing to do */
    void   (*close)(Dec *d);
    void *h;
};

extern const char *const MIXTAPE_EXTS[];   /* NULL-terminated, for scanning and the browser */
Dec *dec_open(const char *path);
void dec_global_init(void);
