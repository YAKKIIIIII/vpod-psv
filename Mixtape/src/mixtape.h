/* Mixtape: app state shared by the screens. */
#pragma once
#include "mc.h"
#include "library.h"
#include "player.h"

#ifndef MIXTAPE_VERSION
#define MIXTAPE_VERSION "dev"   /* set by CMakeLists.txt (APP_VERSION) */
#endif
#define MIXTAPE_BUILD __DATE__ " " __TIME__   /* shown in Settings > About and the log, to tell builds apart */
#define TH (as_theme())

typedef enum { SCR_BROWSE, SCR_LIST, SCR_ALBUM, SCR_PLAYLIST, SCR_ARTIST, SCR_FOLDERS, SCR_NOW, SCR_SETTINGS, SCR_PICKER } Screen;
/* Home: shelves of what you played, your playlists and what's new. Library: a menu of lists. */
enum { TAB_HOME, TAB_LIBRARY, TAB_COUNT };
/* The Library menu, in order; each opens SCR_LIST (Folders opens SCR_FOLDERS) */
enum { LIST_PLAYLISTS, LIST_ARTISTS, LIST_ALBUMS, LIST_SONGS, LIST_FOLDERS, LIST_COUNT };
extern const char *const LIST_NAMES[LIST_COUNT];

typedef struct App {
    Screen stack[8];
    int depth;
    char root[MC_PATH];
    /* settings */
    bool resume, awake, motion_off;
    bool outside;          /* play through mixtapeshell (the SceShell plugin) when it's running */
    int clock;                /* 0 system, 1 24-hour, 2 12-hour */
    /* browsing */
    int tab, zone, sort;      /* sort: 0 A-Z, 1 recently added (albums) */
    int list;                 /* the list SCR_LIST shows (LIST_...) */
    AsList libmenu;           /* the Library menu */
    AsGrid albums, playlists;
    AsList songs, artists;
    int album, artist, playlist;   /* open in the detail screens */
    /* folders */
    McBrowser br;
    McMenu menu;
    bool quit;
} App;
extern App A;

void push(Screen s);
void pop(void);
Screen top(void);
void mixtape_save_settings(void);
void mixtape_apply_settings(void);
void mixtape_rescan(void);
/* PSP only (a no-op elsewhere): appends a line to <data>/log.txt, closing the file each time so
 * it survives a crash. Lets a hardware crash say what Mixtape was doing. */
void mixtape_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/* art.c: keys are "<size>|<track path>"; sizes: s = grid cover, m = mini player, l = now playing,
 * d = album page */
void art_init(void);
void art_prebuild(void);   /* after the library loads or changes: build every grid cover in the background */
const AsImage *art_get(char size, const char *track_path);
const uint8_t *art_rgba(char size, const char *track_path, int *w, int *h);
const char *album_art_path(int album);   /* the track whose art stands for the album */
/* A playlist's cover: four of its albums' covers in a square (one cover when it has fewer than
 * four albums). size 's' = 136 (grids, shelves) or 'd' = 232 (the playlist page). */
const AsImage *art_playlist(char size, int playlist);

/* shared pieces (ui_common.c) */
bool mixtape_mini(AsRect r, bool focused);              /* mini player; true = open Now Playing */
extern bool g_mini_fade;                            /* fade the ground under it (scrolling screens) */
float mixtape_mini_top(void);                           /* y where content must stop (mini or hints) */
void mixtape_row_number(int n);                         /* the next as_row's icon slot shows n */
void mixtape_row_number_icon(float cx, float cy, float s, AsColor c);
void mixtape_track_menu(int track, bool from_album);
int  mixtape_track_menu_result(int choice);             /* acts on a menu choice; returns 1 if handled */
void mixtape_open_player(void);                         /* show Now Playing (after starting playback) */
void mixtape_play_album(int album, int start, bool shuffle);
void mixtape_play_artist(int artist, bool shuffle);
void mixtape_play_playlist(int playlist, int start, bool shuffle);
int  mixtape_artist_tracks(int artist, int *out, int cap);   /* its songs in album order */
const char *mixtape_back_label(void);                   /* names the screen under this one */
const char *mixtape_count(int n, const char *one);      /* "1 song", "12 songs" (a static buffer) */

/* Play history (history.txt): what you started, newest first, for Home's "Jump back in" */
enum { HIST_ALBUM, HIST_PLAYLIST, HIST_ARTIST };
typedef struct { int kind, index; } HistItem;
void mixtape_history_add(int kind, int index);
int  mixtape_history(HistItem *out, int cap);           /* resolved against the library now */

/* lock.c: screen off + Mixtape's lock screen */
void mixtape_lock(void);
bool mixtape_locked(void);
bool mixtape_lock_dark(void);
void mixtape_unlock(void);   /* the system lit the screen itself: back to the app */   /* locked with the screen blank (not the lock screen) */
void mixtape_lock_frame(void);
void mixtape_lock_wake(void);   /* dark -> lock screen */
void mixtape_lock_settle(void); /* each frame: swallows input still held from the press that woke it */

/* screens */
void scr_library(void);   /* the Home and Library tabs */
void scr_home(AsRect body, float bottom, bool menu);   /* ui_home.c: the Home tab's body */
void scr_list(void);
void scr_list_enter(void);
void scr_folders_enter(void);
void mixtape_album_menu(int album);                    /* options for an album (ui_library.c) */
void mixtape_menu_frame(void);                         /* draws the open menu, acts on its result */
float mixtape_cover_h(void);                           /* a 136 cover with its caption */
void mixtape_empty_or_scanning(AsRect body);
AsColor mixtape_home_ambient(void);
void scr_album(void);
void scr_artist(void);
void scr_folders(void);
void scr_now(void);
void scr_settings(void);
void scr_picker(void);
void scr_settings_enter(void);
void scr_picker_enter(void);
/* ui_pocketpod.c: PocketPod-styled Browse and Now Playing screens on the Mixtape core. */
void pp_browse(void);
void pp_now(void);
void pp_download_tick(void);   /* completion toast + rescan after a local save */
void scr_now_enter(void);
void scr_album_enter(void);
void scr_artist_enter(void);
void mixtape_settings_button(void);   /* gear in the top bar: opens Settings */
