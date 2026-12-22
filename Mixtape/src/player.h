/* The play queue on top of the audio engine: what's playing, what's next, shuffle and repeat,
 * and the details shown on screen for the current track. The queue survives a restart. */
#pragma once
#include <stdbool.h>

enum { REPEAT_OFF, REPEAT_ALL, REPEAT_ONE };

typedef struct NowInfo {
    char path[512];
    char title[192], artist[160], album[192];
    int year;
    char art_key[520];     /* "<size>|<path>" minus the size: see art_key() */
} NowInfo;

void pl_init(void);
void pl_shutdown(void);
/* Replace the queue with these files and start at `start`. shuffle: play in shuffled order
 * (start still plays first unless start < 0). */
void pl_play(const char *const *paths, int n, int start, bool shuffle);
void pl_play_next(const char *path);      /* insert after the current track */
void pl_add(const char *path);            /* append */
void pl_jump(int queue_index);            /* play the n-th track in play order */
void pl_toggle(void);
void pl_next(void);
void pl_prev(void);                       /* restarts the track if more than 3 s in */
void pl_seek(double sec);
void pl_set_shuffle(bool on);
void pl_cycle_repeat(void);
void pl_tick(void);                       /* once per frame: advances at the end of a track */

bool  pl_active(void);                    /* something is loaded */
bool  pl_playing(void);
bool  pl_shuffle(void);
int   pl_repeat(void);
double pl_pos(void);
double pl_len(void);
const NowInfo *pl_now(void);
int   pl_count(void);
int   pl_index(void);                     /* position of the current track in play order */
const char *pl_path_at(int play_order_index);
void  pl_info_at(int play_order_index, char *title, int tn, char *artist, int an);
bool  pl_take_changed(void);              /* the current track changed since last asked */
void  pl_refresh_info(void);             /* after a rescan: re-read titles from the library */
void  pl_save(void);
void  pl_save_pos(void);                 /* cheap: position only, unless the queue changed */
void  pl_restore(bool start_playing);
/* Play through mixtapeshell (the SceShell plugin) when it's running, so music keeps going outside Mixtape */
void  pl_set_outside(bool on);
void  pl_background(bool bg);   /* Mixtape went behind PS / came back (bg.c) */
bool  pl_outside(void);                  /* the plugin is playing for us right now */
