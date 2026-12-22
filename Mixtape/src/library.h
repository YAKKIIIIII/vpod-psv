/* The music library: every audio file under the music folder, read once (tags cached in
 * library.tsv, keyed by path + size + time) and grouped into albums and artists. Scanning runs
 * on a worker thread; the main thread adopts the finished library with lib_poll(). */
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct Track {
    char *path, *title, *artist, *album, *albumartist, *genre;
    int track, disc, year, dur_ms;
    long long size, mtime;
    long long art_off;    /* embedded art (0 none, -1 inside an un-synchronised ID3 tag) */
    int art_len;
    int alb;              /* index into Library.albums */
    bool mix;             /* in a folder playlist (set when grouping) */
} Track;

typedef struct Album {
    char *title, *artist;
    char *folder;         /* folder of the first track (for cover.jpg & co.) */
    int *tracks, ntracks; /* disc / track order */
    int year;
    int art_track;        /* a track with embedded art, or -1 */
    long long added;      /* newest file time, for "Recently added" */
    int artist_idx;       /* -1 for an album that only lives in playlist folders */
    bool mix;             /* a copy: every song is in a folder playlist and the album is also there in full */
} Album;

typedef struct Artist {
    char *name;
    int *albums, nalbums;
    int ntracks;
} Artist;

/* A playlist is a folder whose songs come from more than one album (a mix you made by copying
 * files together), or an .m3u / .m3u8 file. A folder holding one album stays an album. */
typedef struct Playlist {
    char *name;
    char *path;           /* the folder, or the .m3u file */
    int *tracks, ntracks; /* play order: file names (folders) or the list's order (.m3u) */
    bool m3u;
    long long added;      /* newest file time */
} Playlist;

typedef struct Library {
    Track *tracks; int ntracks;
    Album *albums; int nalbums;      /* sorted by artist, then year, then title */
    int nshown;                      /* albums[0..nshown) are the browsable ones; after them come
                                      * albums that are only copies inside playlist folders, kept so
                                      * those songs still have art */
    Artist *artists; int nartists;   /* sorted by name */
    int *songs;                      /* track indices sorted by title */
    int *recent;                     /* the shown albums' indices, newest first (nshown of them) */
    Playlist *playlists; int nplaylists;   /* sorted by name */
    char **m3u; int nm3u;            /* every .m3u found, kept in library.tsv so a cached start has them */
    int *hash; int hcap;             /* path -> track, open addressing */
} Library;

extern Library *g_lib;               /* never NULL after lib_init */

void lib_init(const char *root);   /* loads library.tsv; root's own loose files never make a playlist */
void lib_scan(const char *root);     /* starts a background scan (cached tags make it quick) */
bool lib_poll(void);                 /* adopts a finished scan; true when g_lib changed */
bool lib_scanning(int *found);
bool lib_root_blocked(void);          /* the last scan was refused the music folder by the system */
int  lib_find(const char *path);     /* track index or -1 */
const char *lib_album_artist(const Album *a);
