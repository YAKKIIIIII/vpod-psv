/* The playback engine: one track at a time, pulled by the audio output (an SceAudioOut thread
 * on the Vita, the SDL audio callback on desktop). Thread-safe; call from the main thread. */
#pragma once
#include <stdbool.h>

bool   aud_init(void);
void   aud_shutdown(void);
/* Opens a track (stopping the current one). start: seconds to begin at. false = can't play it. */
bool   aud_load(const char *path, double start, bool play, double length_hint);
void   aud_unload(void);
bool   aud_loaded(void);
void   aud_set_playing(bool on);
bool   aud_playing(void);
/* PocketPod UI: per-output mixer volume, percent 0..100. */
void   aud_set_volume(int pct);
int    aud_volume(void);
double aud_position(void);
double aud_length(void);
void   aud_seek(double sec);
/* True once, the frame after the track runs out. */
bool   aud_take_ended(void);
void   aud_report(void);
/* (Vita) Mixtape is back from being frozen behind PS: output is silent until aud_release, so the
 * player can put its copy back in step first */
bool   aud_held(void);
void   aud_hold(void);      /* (Vita) silent until aud_release: Mixtape went behind PS while the plugin plays */
void   aud_prefer_bgm(bool on);   /* (Vita) open the BGM port first (no plugin: it plays on in the background) */
void   aud_release(void);   /* (Vita) a log line when the music ran short; call now and then */
/* Recent output level, 0..1, for a little life in the UI. */
float  aud_level(void);
