/* Astro gallery: every component in context, on screens shaped like the apps Astro is for
 * (launchers and media players). Doubles as the specimen renderer for docs/DESIGN.md.
 * All titles, artists and numbers here are sample data, made up for the gallery. */
#pragma once
#include "astro/astro.h"

typedef struct Game { const char *title, *system, *played, *last; AsIcon mark; uint32_t tint; } Game;
typedef struct Album { const char *title, *artist, *year; uint32_t tint; int tracks; } Album;
typedef struct Track { const char *title; int secs; } Track;

extern const Game GAMES[];
extern const int GAME_COUNT;
extern const Album ALBUMS[];
extern const int ALBUM_COUNT;
extern const Track TRACKS[];
extern const int TRACK_COUNT;

typedef struct Scene {
    const char *name;
    void (*enter)(void);
    void (*frame)(void);   /* input + draw */
} Scene;
extern const Scene SCENES[];
extern const int SCENE_COUNT;

/* Common chrome: the hint bar along the bottom. */
void gallery_hints(const AsHint *h, int n);
AsArt game_art(int i);
AsArt album_art(int i);
