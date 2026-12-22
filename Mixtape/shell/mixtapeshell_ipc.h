/* What mixtapeshell (the plugin inside SceShell) and Mixtape send each other.
 *
 *   Mixtape -> plugin: two small files Mixtape writes in ux0:data/Mixtape/shell/ (list.txt, want.txt; see
 *   shell/main.c). Only Mixtape writes them, and Mixtape never runs while VitaShell lends the memory card
 *   to a computer (one game-type app at a time), so they're safe.
 *
 *   plugin -> Mixtape: a message pipe in memory. The plugin never writes to the memory card: it runs
 *   all the time, including while the card is mounted on a computer over USB, and two writers on
 *   one card corrupt it. */
#pragma once
#include <stdint.h>

#define MIXTAPESHELL_PIPE    "MixtapeShell::Status"
#define MIXTAPESHELL_MAGIC   0x4D554853u   /* "SHUM" */
#define MIXTAPESHELL_VERSION 2   /* 2: at_lo / at_hi */

typedef struct MixtapeShellStatus {
    uint32_t magic, version;
    uint32_t list_id;        /* the play order it has */
    int32_t index;           /* the song in it (-1: none) */
    int32_t state;           /* 0 stopped, 1 playing, 2 paused */
    int32_t pos_ms, len_ms;  /* len 0: not known (MP3) */
    uint32_t seq;            /* the last command it acted on */
    uint32_t beat;           /* goes up with every message, at least once a second */
    uint32_t at_lo, at_hi;   /* when pos_ms was true: sceKernelGetSystemTimeWide (us since boot, the
                              * same clock in every process), so Mixtape can tell exactly where it is now */
    char path[512];
} MixtapeShellStatus;
