/* Mixtape - a music player for the PS Vita, built on Astro.
 *
 * Copy music anywhere under the music folder (ux0:data/music by default) and play it. Home
 * (what you played, playlists, what's new) and Library (playlists, artists, albums, songs and
 * the folders as they are). */
#include "audio.h"
#include "mixtape.h"
#include "bg.h"
#include "decoders.h"
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __vita__
#include <psp2/kernel/processmgr.h>
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/power.h>
unsigned int _newlib_heap_size_user = 64 * 1024 * 1024;
/* heap for the system's own libc, which SceAvPlayer allocates from: without this symbol no
 * SceLibc heap is set up and sceAvPlayerInit() fails on the console (Vita3K doesn't mind) */
unsigned int sceLibcHeapSize __attribute__((used)) = 16 * 1024 * 1024;
/* not ux0:music: that's the system Music app's folder, and on some boots the Vita refuses it to
 * homebrew (0x80010001), even "unsafe". Folders of our own haven't been blocked. */
#define DEFAULT_ROOT "ux0:data/music"
#elif defined(__psp__)
#include <pspkernel.h>
#include <psppower.h>
PSP_HEAP_THRESHOLD_SIZE_KB(2048);   /* the heap takes all user memory but 2 MB (thread stacks, SDL) */
#define DEFAULT_ROOT "ms0:/MUSIC"
#else
#define DEFAULT_ROOT "music"
#endif

App A;

#include <stdarg.h>
#if defined(__psp__) || defined(__vita__)
#include <malloc.h>
static char g_log[MC_PATH];
void mixtape_log(const char *fmt, ...) {
    if (!g_log[0]) return;
#ifdef __vita__
    /* the Vita keeps only the start line and the audio / playback problems: every cover
     * decode would be a memory card write */
    if (strncmp(fmt, "audio:", 6) && strncmp(fmt, "play:", 5) && strncmp(fmt, "Mixtape ", 4) && strncmp(fmt, "covers:", 7) && strncmp(fmt, "frames:", 7) && strncmp(fmt, "astro:", 6)) return;
#endif
    char line[600];
    struct mallinfo mi = mallinfo();
    int n = snprintf(line, sizeof line, "%7.2f heap %5dK  ", as_time(), (int)(mi.uordblks / 1024));
    va_list ap;
    va_start(ap, fmt);
    n += vsnprintf(line + n, sizeof line - (size_t)n - 1, fmt, ap);
    va_end(ap);
    if (n > (int)sizeof line - 2) n = (int)sizeof line - 2;
    line[n++] = '\n';
    /* stdio, not sceIo: the data path is relative, and only the C library resolves that on
     * threads other than the main one */
    FILE *f = fopen(g_log, "ab");
    if (f) { fwrite(line, 1, (size_t)n, f); fclose(f); }
}
static void log_start(void) {
    mc_data_path(g_log, sizeof g_log, "log.txt");
    FILE *f = fopen(g_log, "wb");   /* fresh each launch */
    if (f) fclose(f);
#ifdef __psp__
    mixtape_log("Mixtape %s start, %d KB free outside the heap", MIXTAPE_VERSION, (int)(sceKernelTotalFreeMemSize() / 1024));
#else
    mixtape_log("Mixtape %s start (build %s)", MIXTAPE_VERSION, MIXTAPE_BUILD);
    /* what the system lets Mixtape open (errno 1 on ux0:music has come and gone between boots): the
     * raw result of opening each folder, and of reading a file in each */
    static const char *const DIRS[] = { "ux0:", "ux0:music", "ux0:data", "ux0:data/Vpod", "ux0:video", "ux0:app/PPODV0001", "ur0:tai" };
    for (size_t i = 0; i < AS_LEN(DIRS); i++) {
        SceUID d = sceIoDopen(DIRS[i]);
        int first = -1;
        char name[96] = "";
        if (d >= 0) {
            SceIoDirent de;
            memset(&de, 0, sizeof de);
            first = sceIoDread(d, &de);
            if (first > 0) snprintf(name, sizeof name, "%s", de.d_name);
            sceIoDclose(d);
        }
        mixtape_log("Mixtape access %s: open 0x%08x, first entry %d %s", DIRS[i], (unsigned)d, first, name);
    }
    SceUID ef = sceIoOpen("app0:eboot.bin", SCE_O_RDONLY, 0);
    uint8_t hdr[136] = { 0 };
    if (ef >= 0) { sceIoRead(ef, hdr, sizeof hdr); sceIoClose(ef); }
    uint64_t authid = 0;
    memcpy(&authid, hdr + 128, 8);
    mixtape_log("Mixtape access: this eboot's authid 0x%016llx (0x...01 = unsafe, 0x...02 = safe)", (unsigned long long)authid);
#endif
}
#else
void mixtape_log(const char *fmt, ...) {
    if (!getenv("MIXTAPE_STATS")) return;   /* desktop: print the PSP log lines when asked */
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
}
static void log_start(void) {}
#endif

void scr_album_enter(void);
void scr_artist_enter(void);

void push(Screen s) {
    mixtape_log("screen %d", (int)s);
    if (A.depth < (int)AS_LEN(A.stack) - 1) A.stack[++A.depth] = s;
    else A.stack[A.depth] = s;
    switch (s) {
    case SCR_LIST: scr_list_enter(); break;
    case SCR_ALBUM: case SCR_PLAYLIST: scr_album_enter(); break;
    case SCR_ARTIST: scr_artist_enter(); break;
    case SCR_FOLDERS: scr_folders_enter(); break;
    case SCR_SETTINGS: scr_settings_enter(); break;
    case SCR_PICKER: scr_picker_enter(); break;
    case SCR_NOW: scr_now_enter(); break;
    default: break;
    }
    as_input_consume();
}
void pop(void) { if (A.depth > 0) A.depth--; as_input_consume(); }
Screen top(void) { return A.stack[A.depth]; }

void mixtape_apply_settings(void) {
    as_motion_enable(!A.motion_off);
    as_set_clock_24h(A.clock == 0 ? -1 : A.clock == 1 ? 1 : 0);
}

void mixtape_save_settings(void) {
    mc_conf_set_str("root", A.root);
    mc_conf_set_int("mode", (int)as_theme_mode());
    mc_conf_set_int("accent", as_theme_accent());
    mc_conf_set_int("reduce_motion", A.motion_off);
    mc_conf_set_int("clock", A.clock);
    mc_conf_set_int("resume", A.resume);
    mc_conf_set_int("awake", A.awake);
    mc_conf_set_int("outside", A.outside);
    mc_conf_set_int("sort", A.sort);
    mc_conf_save();
}

void mixtape_rescan(void) {
    mc_mkdirs(A.root);
    lib_scan(A.root);
}

static void load_settings(void) {
    char p[MC_PATH];
    mc_data_path(p, sizeof p, "settings.txt");
    mc_conf_load(p);
    const char *env = getenv("MIXTAPE_LIBRARY");
    snprintf(A.root, sizeof A.root, "%s", env ? env : mc_conf_str("root", DEFAULT_ROOT));
    A.motion_off = mc_conf_int("reduce_motion", 0) != 0;
    A.clock = mc_conf_int("clock", 0);
    A.resume = mc_conf_int("resume", 1) != 0;
    A.awake = mc_conf_int("awake", 1) != 0;
    A.outside = mc_conf_int("outside", 1) != 0;
    A.sort = mc_conf_int("sort", 0);
    as_theme_set((AsMode)AS_CLAMP(mc_conf_int("mode", AS_MODE_DAYLIGHT), 0, AS_MODE_COUNT - 1),
                 AS_CLAMP(mc_conf_int("accent", AS_ACCENT_SKY), 0, as_accent_count() - 1));
    A.stack[0] = SCR_BROWSE;   /* Home; the memory card's folders are in Library > Folders */
    A.zone = 1;
    A.depth = 0;
}

/* Desktop screenshots can open a screen directly:
 * MIXTAPE_SCREEN=now|settings|album|playlist|artist|list|folders|lock, MIXTAPE_TAB=0 (Home) | 1
 * (Library), MIXTAPE_LIST=0..3 (Playlists, Artists, Albums, Songs), MIXTAPE_ALBUM / _PLAYLIST /
 * _ARTIST=n */
static int env_int(const char *name) { const char *v = getenv(name); return v ? atoi(v) : 0; }
static void shot_setup(void) {
    const char *s = getenv("MIXTAPE_SCREEN");
    const char *t = getenv("MIXTAPE_TAB");
    if (t) A.tab = atoi(t);
    if (!s) return;
    if (!strcmp(s, "lock")) { mixtape_lock(); mixtape_lock_wake(); return; }
    A.stack[0] = SCR_BROWSE;
    if (!strcmp(s, "now")) push(SCR_NOW);
    else if (!strcmp(s, "settings")) push(SCR_SETTINGS);
    else if (!strcmp(s, "album")) { A.album = env_int("MIXTAPE_ALBUM"); push(SCR_ALBUM); }
    else if (!strcmp(s, "playlist")) { A.playlist = env_int("MIXTAPE_PLAYLIST"); push(SCR_PLAYLIST); }
    else if (!strcmp(s, "artist")) { A.artist = env_int("MIXTAPE_ARTIST"); push(SCR_ARTIST); }
    else if (!strcmp(s, "list")) { A.tab = TAB_LIBRARY; A.list = env_int("MIXTAPE_LIST"); push(SCR_LIST); }
    else if (!strcmp(s, "folders")) { A.tab = TAB_LIBRARY; A.list = LIST_FOLDERS; push(SCR_FOLDERS); }
}

#ifdef AS_PSP_SCALE
/* L + R together opens Now Playing from anywhere, and plays / pauses on Now Playing and the lock
 * screen. The PSP has no touchscreen to tap the mini player with, and the shoulders are the only
 * buttons a PSP Go leaves uncovered when it's closed (L / R alone skip tracks on Now Playing).
 * Alone, L and R switch tabs, so a single shoulder waits up to 80 ms for its partner before it
 * acts (a quick tap acts on release): pressing both never flips a tab on the way. Runs before the
 * screens and works on the physical buttons, so its own re-injected press passes through. */
static void shoulder_chord(void) {
    const uint32_t LB = 1u << AS_L, RB = 1u << AS_R;
    AsInput *in = as_in_mut();
    static uint32_t prev;
    static int pend = -1;
    static float wait;
    static bool chord;
    uint32_t phys = in->buttons & (LB | RB), fresh = phys & ~prev;
    prev = phys;
    if (phys == (LB | RB) && !chord) {
        chord = true;
        pend = -1;
        if (pl_active() && !mc_menu_active(&A.menu)) {
            if (mixtape_locked() || top() == SCR_NOW) pl_toggle();
            else push(SCR_NOW);
        }
    }
    if (!phys) chord = false;
    if (chord || fresh) { in->pressed &= ~(LB | RB); in->nav &= ~(LB | RB); }
    if (chord) return;
    if (fresh) {
        /* a shoulder that only woke the dark screen does nothing else (lock.c) */
        if (mixtape_lock_dark()) { pend = -1; return; }
        pend = (fresh & LB) ? AS_L : AS_R;
        wait = 0;
        return;
    }
    if (pend >= 0) {
        in->nav &= ~(LB | RB);   /* no auto-repeat while deciding */
        wait += as_dt();
        if (!(phys & (1u << pend)) || wait >= 0.08f) { as_input_inject((AsButton)pend); pend = -1; }
    }
}
#endif

volatile uint64_t g_frame_worst;   /* the longest frame lately (us), for audio.c's log line */

/* Idle costs. A reporter saw one core at 55-68 % with Mixtape sitting still: every frame was drawn
 * at 60 fps at 333 MHz, and kept being drawn with the screen off. Now: 60 fps while something
 * moves or for a second after input, 30 fps when the screen is still, 10 fps with the screen off
 * (only the dark lock screen, for a system wake: lock.c); 222 MHz unless something moves. The
 * decoder runs on its own thread and buffers seconds ahead, so neither touches the music. */
static void set_mhz(int want) {
#ifdef __vita__
    static int mhz = 333;
    if (want != mhz) { scePowerSetArmClockFrequency(want); mhz = want; }
#else
    (void)want;
#endif
}
static int g_busy_motion, g_busy_input;   /* frames at full speed, and why (for the frames log) */
static AsId g_busy_id;
static void idle_pace(void) {
    bool dark = mixtape_lock_dark(), busy = as_motion_active() || as_input_idle() < 1.0f;
    if (as_motion_active()) { g_busy_motion++; g_busy_id = as_motion_culprit(); }
    else if (busy) g_busy_input++;
    as_frame_pace(dark ? 6 : busy ? 1 : 2);
    set_mhz(busy && !dark ? 333 : 222);
}

/* Behind PS, or another app in front: nothing is drawn (the GPU isn't ours to use), the player
 * moves on to the next song by itself, and the system's events are read (bg.c). */
static void background_frame(void) {
    set_mhz(222);
    pl_tick();
#ifdef __vita__
    sceKernelDelayThread(50 * 1000);
#else
    SDL_Delay(50);
#endif
}

static void run_screen(void) {
    switch (top()) {
    case SCR_BROWSE: pp_browse(); break;
    case SCR_LIST: scr_list(); break;
    case SCR_ALBUM: case SCR_PLAYLIST: scr_album(); break;
    case SCR_FOLDERS: scr_folders(); break;
    case SCR_ARTIST: scr_artist(); break;
    case SCR_NOW: pp_now(); break;
    case SCR_SETTINGS: scr_settings(); break;
    case SCR_PICKER: scr_picker(); break;
    }
}

static void astro_log(const char *line) { mixtape_log("astro: %s", line); }

int main(int argc, char **argv) {
    (void)argc; (void)argv;
    mc_set_data_dir("Vpod");
#ifdef __psp__
    /* full speed while the screen is on (the interface draws at 60 fps); lock.c drops to 222 MHz
     * while the screen is off, when the Media Engine does the decoding */
    scePowerSetClockFrequency(333, 333, 166);
#endif
    AsAppConfig cfg = { .title = "Vpod", .mode = AS_MODE_DAYLIGHT, .accent = AS_ACCENT_SKY };
    as_set_log(astro_log);   /* Astro's font loads and failures, in our log */
    if (!as_app_init(&cfg)) return 1;
    mc_shot_init();
    log_start();
    load_settings();
    mixtape_apply_settings();
    mc_browser_init(&A.br, A.root, MIXTAPE_EXTS, as_icon_music);
    A.br.hide_ext = true;
    mc_browser_go(&A.br, A.root);
    if (!A.br.dir.n && !mc_is_dir(A.root)) { mc_mkdirs(A.root); mc_browser_go(&A.br, A.root); }
    art_init();
    lib_init(A.root);
    art_prebuild();
    pl_init();
    pl_set_outside(A.outside);
    mixtape_rescan();
    bool shot = mc_shot_active();
    if (shot) {   /* screenshots wait for the library so every screen has content */
        int found;
        while (lib_scanning(&found)) SDL_Delay(10);
        lib_poll();
    }
    if (A.resume || shot) pl_restore(false);
    if (shot) {
        if (!pl_active() && g_lib->nalbums > 0) {   /* something in the mini player and Now Playing */
            mixtape_play_album(g_lib->nalbums > 2 ? 2 : 0, 1, false);
            A.depth = 0;   /* stay on the screen being shot */
            pl_seek(12);
        }
        shot_setup();
    }

    double last_save = 0;
    /* frame timing for the PSP log: CPU time per frame (begin to end) and the frame rate */
    uint64_t ft_mark = as_ticks_us(), ft_sum = 0, ft_max = 0;
    int ft_n = 0;
    bg_init();
    bool front = true;
    for (;;) {
        /* the Vita sleeps by itself only while nothing plays (and the setting allows it): bg.c */
        bg_poll(pl_playing() && A.awake, as_input_idle() < 1.0f);
        if (A.quit || bg_quit()) break;
        if (bg_foreground() != front) { front = !front; pl_background(!front); }
        if (!front) { background_frame(); continue; }
        if (bg_take_resumed() && mixtape_locked()) mixtape_unlock();
        if (!as_frame_begin()) break;
        uint64_t ft0 = as_ticks_us();
        mc_art_pump();
        {   /* what the cover cache did, every 5 s while it's busy (for the Vita log) */
            static double at;
            static unsigned last_req = ~0u;
            if (as_time() - at > 5) {
                at = as_time();
                unsigned rq, ev, up, slow;
                mc_art_stats(&rq, &ev, &up, &slow);
                if (rq != last_req) mixtape_log("covers: %u asked for, %u dropped for room, %u shown, %u slow loads", rq, ev, up, slow);
                aud_report();
                last_req = rq;
            }
        }
        if (lib_poll()) {
            mixtape_log("library: %d songs, %d albums, %d artists", g_lib->ntracks, g_lib->nalbums, g_lib->nartists);
            pl_refresh_info();
            art_prebuild();
            A.albums.count = g_lib->nshown;
            A.artists.count = g_lib->nartists;
            A.songs.count = g_lib->ntracks;
            A.albums.index = AS_CLAMP(A.albums.index, 0, AS_MAX(0, g_lib->nshown - 1));
            A.artists.index = AS_CLAMP(A.artists.index, 0, AS_MAX(0, g_lib->nartists - 1));
            A.songs.index = AS_CLAMP(A.songs.index, 0, AS_MAX(0, g_lib->ntracks - 1));
            if (A.album >= g_lib->nalbums || A.artist >= g_lib->nartists || A.playlist >= g_lib->nplaylists) { A.depth = 0; }
            /* art is keyed by file path, so what's already loaded stays valid */
            if (!shot && g_lib->ntracks) {
                char m[64];
                snprintf(m, sizeof m, "Library updated: %d songs", g_lib->ntracks);
                as_toast_show(AS_TOAST_INFO, m);
            }
        }
        pl_tick();
        pp_download_tick();
        {   /* tab changes go in the PSP log too */
            static int last_tab = -1;
            if (A.tab != last_tab) { mixtape_log("tab %d", A.tab); last_tab = A.tab; }
        }
#ifdef __vita__
        /* while music plays the screen may dim, but the Vita must not go to sleep */
        if (pl_playing() && A.awake) sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);
#elif defined(__psp__)
        if (pl_playing() && A.awake) scePowerTick(PSP_POWER_TICK_SUSPEND);
#endif
        /* a screen that pushes or pops returns early; draw the new one this same frame so a
         * change of screen never shows an empty frame */
#ifdef AS_PSP_SCALE
        shoulder_chord();
#endif
        mixtape_lock_settle();
        if (mixtape_locked()) mixtape_lock_frame();
        else {
            /* SELECT turns the screen off and keeps the music going (the power button would
             * put the whole Vita to sleep) */
            if (as_pressed(AS_SELECT) && pl_active() && !mc_menu_active(&A.menu)) mixtape_lock();
            if (mixtape_locked()) mixtape_lock_frame();
            else for (int pass = 0; pass < 2; pass++) {
                Screen before = top();
                int depth = A.depth;
                run_screen();
                if (top() == before && A.depth == depth) break;
            }
        }
        if (as_time() - last_save > 20 && pl_active()) { last_save = as_time(); pl_save_pos(); }
        if (!mc_shot_tick()) break;
        idle_pace();
        uint64_t ft1 = as_ticks_us();   /* before present: the vsync wait isn't work */
        as_frame_end();
        {
            uint64_t now = as_ticks_us(), d = ft1 - ft0;
            if (now - ft0 > g_frame_worst) g_frame_worst = now - ft0;
            ft_sum += d; if (d > ft_max) ft_max = d; ft_n++;
            if (now - ft_mark >= (shot ? 300000u : 5000000u)) {   /* screenshots: often, they're short */
                const AsGfxStats *gs = as_gfx_stats();
                mixtape_log("frames: %.1f fps, work %.1f ms avg, %.1f ms worst (screen %d, tab %d) | %d draws, %d tris, %d texts, %d new texts, %d images, %d dropped | full speed for motion %d (spring %08x), input %d",
                        ft_n * 1e6 / (double)(now - ft_mark), ft_sum / 1000.0 / ft_n, ft_max / 1000.0, (int)top(), A.tab,
                        gs->geometry_calls, gs->indices / 3, gs->text_draws, gs->text_renders, gs->image_draws, gs->list_skips,
                        g_busy_motion, (unsigned)g_busy_id, g_busy_input);
                g_busy_motion = g_busy_input = 0; g_busy_id = 0;
                ft_mark = now; ft_sum = ft_max = 0; ft_n = 0;
            }
        }
    }
    pl_shutdown();
    mixtape_save_settings();
    mc_art_shutdown();
    as_app_shutdown();
    return 0;
}
