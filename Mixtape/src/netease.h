/* Native NetEase Cloud Music account/playlist client for the private PocketPod build. */
#pragma once
#include <stdbool.h>

typedef struct NsPlaylist {
    long long id;
    char name[192];
    int track_count;
    bool subscribed;
    long long creator;
} NsPlaylist;

typedef struct NsTrack {
    long long id;
    char name[192], artist[192], album[128];
    int duration_ms;
    char cover_url[512];
} NsTrack;

/* The public build never contains a credential.  Each player supplies their
 * own NetEase login cookie in this UTF-8 text file on the Vita memory card;
 * it lives outside the cache directory so "清理缓存" never removes it. */
#define NS_COOKIE_PATH "ux0:/data/Vpod/cookie.txt"
#define NS_COOKIE_MAX 4096

/* 0 idle, 1 signing in, 2 playlists ready, 3 error, 4 opening playlist, 5 tracks ready */
int ns_status(void);
void ns_login_async(void);
void ns_retry_async(void);
const char *ns_message(void);
const char *ns_nickname(void);
long long ns_uid(void);
int ns_playlist_count(void);
const NsPlaylist *ns_playlist_at(int index);
void ns_playlist_open_async(int index);
void ns_back_to_playlists(void);
const char *ns_opened_playlist_name(void);
int ns_track_count(void);
const NsTrack *ns_track_at(int index);
int ns_created_count(void);
int ns_created_index(int index);
int ns_subscribed_count(void);
int ns_subscribed_index(int index);
int ns_recent_count(void);
const NsTrack *ns_recent_at(int index);
/* 0 idle, 1 resolving/downloading, 2 ready, 3 error */
int ns_play_state(void);
const char *ns_play_message(void);
void ns_track_prepare_async(int index);
void ns_recent_prepare_async(int index);
bool ns_take_play_ready(char *out, int cap);
/* Current online view (copied from a loaded playlist or recent-played list).
 * Existing queue download is cancelled when a new view opens. */
int ns_view_open(int source, int focus_index);
int ns_view_count(void);
const NsTrack *ns_view_at(int index);
void ns_view_covers_tick(void);
/* Download this view's tracks starting at index, then wrapping. Paths become
 * available through ns_queue_take_path(); main thread appends them to Mixtape's
 * queue with pl_play_next, so playback auto-advances offline/online alike. */
void ns_queue_start_async(int start_index);
void ns_queue_cancel(void);
bool ns_queue_busy(void);
const char *ns_queue_message(void);
bool ns_queue_take_path(char *out, int cap, bool *first, int *index);
/* Resolve clean metadata for a downloaded online track by its cache file
 * name (<song id>.mp3), independent of possibly missing MP3 tags. */
bool ns_online_metadata(const char *path, char *title, int tn, char *artist, int an, char *album, int aln);
void ns_online_metadata_warm(const char *path);
/* Online cache management: audio is capped at 100 tracks (oldest evicted). */
#define NS_CACHE_SONG_LIMIT 100
void ns_cache_stats(int *songs, long long *bytes);
int ns_cache_clear(void);
/* Online playback quality: 0 standard(128k), 1 higher(192k), 2 exhigh(320k), MP3. */
int ns_quality_get(void);
void ns_quality_cycle(int delta);
const char *ns_quality_label(void);
