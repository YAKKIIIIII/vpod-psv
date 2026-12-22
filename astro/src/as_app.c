/* Astro app shell: SDL2 window + renderer on both targets; input from sceCtrl/sceTouch on the Vita
 * (lower latency than SDL's joystick mapping) and from keyboard / game controller on desktop. */
#include "astro/as_app.h"
#include "astro/as_ui.h"
#include "astro/as_icons.h"
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define BIT(b) (1u << (b))

#ifndef __psp__   /* (the PSP has no SDL window: Astro drives the GE itself) */
static SDL_Window *g_win;
#endif
static SDL_Renderer *g_ren;
static uint64_t g_last_us;
static bool g_quit;
static int g_pace = 1;
static uint64_t g_input_us;   /* last button, stick or touch */

void as_frame_pace(int vblanks) { g_pace = AS_CLAMP(vblanks, 1, 30); }
float as_input_idle(void) { return g_input_us ? (as_ticks_us() - g_input_us) / 1e6f : 1e6f; }

#ifdef __vita__
/* ------------------------------------------------------------------ Vita */
#include <psp2/apputil.h>
#include <psp2/ctrl.h>
#include <psp2/display.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/power.h>
#include <psp2/rtc.h>
#include <psp2/system_param.h>
#include <psp2/touch.h>

static SceTouchPanelInfo g_front_info, g_rear_info;
static bool g_24h = true;

static bool plat_init(const AsAppConfig *cfg) {
    SceAppUtilInitParam init; SceAppUtilBootParam boot;
    memset(&init, 0, sizeof(init)); memset(&boot, 0, sizeof(boot));
    sceAppUtilInit(&init, &boot);
    int enter = SCE_SYSTEM_PARAM_ENTER_BUTTON_CROSS, tf = SCE_SYSTEM_PARAM_TIME_FORMAT_24HR;
    sceAppUtilSystemParamGetInt(SCE_SYSTEM_PARAM_ID_ENTER_BUTTON, &enter);
    sceAppUtilSystemParamGetInt(SCE_SYSTEM_PARAM_ID_TIME_FORMAT, &tf);
    as_set_confirm_cross(enter == SCE_SYSTEM_PARAM_ENTER_BUTTON_CROSS);
    g_24h = tf == SCE_SYSTEM_PARAM_TIME_FORMAT_24HR;
    sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG_WIDE);
    sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START);
    sceTouchSetSamplingState(SCE_TOUCH_PORT_BACK, SCE_TOUCH_SAMPLING_STATE_START);
    sceTouchGetPanelInfo(SCE_TOUCH_PORT_FRONT, &g_front_info);
    sceTouchGetPanelInfo(SCE_TOUCH_PORT_BACK, &g_rear_info);
    if (SDL_Init(SDL_INIT_VIDEO) != 0) return false;
    g_win = SDL_CreateWindow(cfg->title, 0, 0, AS_SCREEN_W, AS_SCREEN_H, 0);
    g_ren = SDL_CreateRenderer(g_win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC | SDL_RENDERER_TARGETTEXTURE);
    return g_win && g_ren;
}

static void read_touch(SceUInt32 port, const SceTouchPanelInfo *info, AsTouch *t) {
    SceTouchData d;
    static int miss[2];
    int *m = &miss[port == SCE_TOUCH_PORT_FRONT ? 0 : 1];
    bool was = t->down;
    if (sceTouchPeek(port, &d, 1) < 1 || d.reportNum < 1) {
        /* the panel can drop a single report mid-contact; one frame of grace keeps a drag
         * alive (at the cost of 16 ms on a real lift) */
        t->down = was && ++*m <= 1;
    } else {
        *m = 0;
        int x0 = info->minAaX, y0 = info->minAaY, w = info->maxAaX - info->minAaX, h = info->maxAaY - info->minAaY;
        if (w <= 0 || h <= 0) { x0 = 0; y0 = 0; w = 1920; h = port == SCE_TOUCH_PORT_FRONT ? 1088 : 890; }
        t->down = true;
        t->x = (float)(d.report[0].x - x0) * AS_SCREEN_W / w;
        t->y = (float)(d.report[0].y - y0) * AS_SCREEN_H / h;
        t->t = d.timeStamp / 1e6;   /* the panel's own sample clock: tells new samples from repeats */
    }
    t->tapped = t->down && !was;
    t->released = !t->down && was;
}

static void plat_poll(float dt) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {}
    SceCtrlData c;
    memset(&c, 0, sizeof(c));
    c.lx = c.ly = c.rx = c.ry = 128;
    sceCtrlPeekBufferPositive(0, &c, 1);
    static const struct { uint32_t sce; AsButton b; } map[] = {
        { SCE_CTRL_UP, AS_UP }, { SCE_CTRL_DOWN, AS_DOWN }, { SCE_CTRL_LEFT, AS_LEFT }, { SCE_CTRL_RIGHT, AS_RIGHT },
        { SCE_CTRL_CROSS, AS_CROSS }, { SCE_CTRL_CIRCLE, AS_CIRCLE }, { SCE_CTRL_SQUARE, AS_SQUARE },
        { SCE_CTRL_TRIANGLE, AS_TRIANGLE }, { SCE_CTRL_LTRIGGER, AS_L }, { SCE_CTRL_RTRIGGER, AS_R },
        { SCE_CTRL_SELECT, AS_SELECT }, { SCE_CTRL_START, AS_START },
        { SCE_CTRL_L2, AS_L2 }, { SCE_CTRL_R2, AS_R2 }, { SCE_CTRL_L3, AS_L3 }, { SCE_CTRL_R3, AS_R3 },
    };
    uint32_t h = 0;
    for (size_t i = 0; i < AS_LEN(map); i++) if (c.buttons & map[i].sce) h |= BIT(map[i].b);
    AsInput *in = as_in_mut();
    /* touch first: the gesture engine runs inside as_input_update */
    read_touch(SCE_TOUCH_PORT_FRONT, &g_front_info, &in->front);
    read_touch(SCE_TOUCH_PORT_BACK, &g_rear_info, &in->rear);
    as_input_update(in, h, (c.lx - 128) / 127.f, (c.ly - 128) / 127.f, (c.rx - 128) / 127.f, (c.ry - 128) / 127.f, dt);
}

int as_battery_percent(bool *charging) {
    if (charging) *charging = scePowerIsBatteryCharging();
    return scePowerGetBatteryLifePercent();
}
void as_local_time(int *h, int *m) { SceDateTime t; sceRtcGetCurrentClockLocalTime(&t); *h = t.hour; *m = t.minute; }
static int g_24h_override = -1;
void as_set_clock_24h(int on) { g_24h_override = on; }
bool as_clock_24h(void) { return g_24h_override >= 0 ? g_24h_override != 0 : g_24h; }
uint64_t as_ticks_us(void) { return sceKernelGetProcessTimeWide(); }

#elif defined(__psp__)
/* ------------------------------------------------------------------ PSP
 * No touchscreen: input is sceCtrl only. SDL2's PSP main sets up the HOME-button exit callback
 * and sends SDL_QUIT. The 480 x 272 panel draws Astro's 960 x 544 layout at half size (as_gfx). */
#include <pspctrl.h>
#include <pspdisplay.h>
#include <pspkernel.h>
#include <psppower.h>
#include <psprtc.h>
#include <psputility.h>
#include <pspsdk.h>

static bool g_24h = true;

static bool plat_init(const AsAppConfig *cfg) {
    /* The PSP's FPU traps on division by zero, overflow and invalid operations (sqrt of a
     * negative, 0/0), which kills the app; PPSSPP doesn't emulate the traps. Turn them off, as
     * PSP homebrew must: the setting is per thread (see mc_thread_background for workers). */
    pspSdkDisableFPUExceptions();
    int v;
    if (sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_BUTTON_SWAP, &v) == 0) as_set_confirm_cross(v != 0);
    if (sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_TIME_FORMAT, &v) == 0) g_24h = v == PSP_SYSTEMPARAM_TIME_FORMAT_24HR;
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
    /* room for threads made with SDL_CreateThread (SDL's own audio thread ignores this and gets
     * 32 KB, which is why Hum runs its own PSP audio thread) */
    SDL_SetHint("SDL_THREAD_STACK_SIZE", "262144");
    /* No SDL video: Astro drives the GE itself (as_gfx_gu.c: an 8888 double buffer, swaps at
     * vblank). SDL stays for events (HOME sends SDL_QUIT), threads, files and SDL_ttf. */
    (void)cfg;
    return SDL_Init(SDL_INIT_EVENTS) == 0;
}

static void plat_poll(float dt) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) if (e.type == SDL_QUIT) g_quit = true;
    SceCtrlData c;
    memset(&c, 0, sizeof(c));
    c.Lx = c.Ly = 128;
    sceCtrlPeekBufferPositive(&c, 1);
    static const struct { unsigned int psp; AsButton b; } map[] = {
        { PSP_CTRL_UP, AS_UP }, { PSP_CTRL_DOWN, AS_DOWN }, { PSP_CTRL_LEFT, AS_LEFT }, { PSP_CTRL_RIGHT, AS_RIGHT },
        { PSP_CTRL_CROSS, AS_CROSS }, { PSP_CTRL_CIRCLE, AS_CIRCLE }, { PSP_CTRL_SQUARE, AS_SQUARE },
        { PSP_CTRL_TRIANGLE, AS_TRIANGLE }, { PSP_CTRL_LTRIGGER, AS_L }, { PSP_CTRL_RTRIGGER, AS_R },
        { PSP_CTRL_SELECT, AS_SELECT }, { PSP_CTRL_START, AS_START },
    };
    uint32_t h = 0;
    for (size_t i = 0; i < AS_LEN(map); i++) if (c.Buttons & map[i].psp) h |= BIT(map[i].b);
    AsInput *in = as_in_mut();
    in->front.down = in->rear.down = false;
    in->front.tapped = in->rear.tapped = in->front.released = in->rear.released = false;
    as_input_update(in, h, (c.Lx - 128) / 127.f, (c.Ly - 128) / 127.f, 0, 0, dt);
}

int as_battery_percent(bool *charging) {
    if (charging) *charging = scePowerIsBatteryCharging() == 1;
    int p = scePowerGetBatteryLifePercent();
    return p < 0 ? 100 : p;   /* no battery (running on AC, PSP Go dock): show full */
}
void as_local_time(int *h, int *m) { ScePspDateTime t; sceRtcGetCurrentClockLocalTime(&t); *h = t.hour; *m = t.minute; }
static int g_24h_override = -1;
void as_set_clock_24h(int on) { g_24h_override = on; }
bool as_clock_24h(void) { return g_24h_override >= 0 ? g_24h_override != 0 : g_24h; }
uint64_t as_ticks_us(void) { return sceKernelGetSystemTimeWide(); }

#else
/* ------------------------------------------------------------------ desktop */
static SDL_GameController *g_pad;

static bool plat_init(const AsAppConfig *cfg) {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0) { fprintf(stderr, "SDL_Init: %s\n", SDL_GetError()); return false; }
    int s = cfg->window_scale > 0 ? cfg->window_scale : 1;
    bool headless = getenv("ASTRO_SHOT") != NULL;
    g_win = SDL_CreateWindow(cfg->title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, AS_SCREEN_W * s, AS_SCREEN_H * s,
                             headless ? SDL_WINDOW_HIDDEN : SDL_WINDOW_ALLOW_HIGHDPI);
    if (!g_win) return false;
    /* Screenshots render on the GPU too: SDL's software rasteriser snaps geometry to whole pixels,
     * which breaks Astro's 1 px antialiasing and would misrepresent how the Vita draws. */
    g_ren = SDL_CreateRenderer(g_win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_TARGETTEXTURE | (headless ? 0 : SDL_RENDERER_PRESENTVSYNC));
    if (!g_ren) g_ren = SDL_CreateRenderer(g_win, -1, SDL_RENDERER_SOFTWARE | SDL_RENDERER_TARGETTEXTURE);
    if (!g_ren) return false;
#ifdef AS_PSP_SCALE
    SDL_RenderSetLogicalSize(g_ren, AS_SCREEN_W / 2, AS_SCREEN_H / 2);   /* PSP preview: as_gfx draws device pixels */
#else
    SDL_RenderSetLogicalSize(g_ren, AS_SCREEN_W, AS_SCREEN_H);
#endif
    for (int i = 0; i < SDL_NumJoysticks(); i++) if (SDL_IsGameController(i)) { g_pad = SDL_GameControllerOpen(i); break; }
    return true;
}

static void plat_poll(float dt) {
    AsInput *in = as_in_mut();
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_QUIT) g_quit = true;
        if (e.type == SDL_CONTROLLERDEVICEADDED && !g_pad) g_pad = SDL_GameControllerOpen(e.cdevice.which);
    }
    const Uint8 *k = SDL_GetKeyboardState(NULL);
    uint32_t h = 0;
    static const struct { SDL_Scancode sc; AsButton b; } keys[] = {
        { SDL_SCANCODE_UP, AS_UP }, { SDL_SCANCODE_DOWN, AS_DOWN }, { SDL_SCANCODE_LEFT, AS_LEFT }, { SDL_SCANCODE_RIGHT, AS_RIGHT },
        { SDL_SCANCODE_X, AS_CROSS }, { SDL_SCANCODE_Z, AS_CIRCLE }, { SDL_SCANCODE_ESCAPE, AS_CIRCLE },
        { SDL_SCANCODE_A, AS_SQUARE }, { SDL_SCANCODE_S, AS_TRIANGLE }, { SDL_SCANCODE_Q, AS_L }, { SDL_SCANCODE_W, AS_R },
        { SDL_SCANCODE_BACKSPACE, AS_SELECT }, { SDL_SCANCODE_RETURN, AS_START },
    };
    for (size_t i = 0; i < AS_LEN(keys); i++) if (k[keys[i].sc]) h |= BIT(keys[i].b);
    float lx = 0, ly = 0, rx = 0, ry = 0;
    if (g_pad) {
        static const struct { SDL_GameControllerButton b; AsButton v; } map[] = {
            { SDL_CONTROLLER_BUTTON_DPAD_UP, AS_UP }, { SDL_CONTROLLER_BUTTON_DPAD_DOWN, AS_DOWN },
            { SDL_CONTROLLER_BUTTON_DPAD_LEFT, AS_LEFT }, { SDL_CONTROLLER_BUTTON_DPAD_RIGHT, AS_RIGHT },
            { SDL_CONTROLLER_BUTTON_A, AS_CROSS }, { SDL_CONTROLLER_BUTTON_B, AS_CIRCLE },
            { SDL_CONTROLLER_BUTTON_X, AS_SQUARE }, { SDL_CONTROLLER_BUTTON_Y, AS_TRIANGLE },
            { SDL_CONTROLLER_BUTTON_LEFTSHOULDER, AS_L }, { SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, AS_R },
            { SDL_CONTROLLER_BUTTON_BACK, AS_SELECT }, { SDL_CONTROLLER_BUTTON_START, AS_START },
            { SDL_CONTROLLER_BUTTON_LEFTSTICK, AS_L3 }, { SDL_CONTROLLER_BUTTON_RIGHTSTICK, AS_R3 },
        };
        for (size_t i = 0; i < AS_LEN(map); i++) if (SDL_GameControllerGetButton(g_pad, map[i].b)) h |= BIT(map[i].v);
        lx = SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_LEFTX) / 32767.f;
        ly = SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_LEFTY) / 32767.f;
        rx = SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_RIGHTX) / 32767.f;
        ry = SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_RIGHTY) / 32767.f;
    }
    /* mouse = front touch, right button = rear touch; read before as_input_update, which runs
     * the gesture engine */
    int mx, my, ww, wh;
    Uint32 mb = SDL_GetMouseState(&mx, &my);
    SDL_GetWindowSize(g_win, &ww, &wh);
    bool fd = in->front.down, rd = in->rear.down;
    in->front.down = (mb & SDL_BUTTON_LMASK) != 0;
    in->rear.down = (mb & SDL_BUTTON_RMASK) != 0;
    in->front.x = in->rear.x = (float)mx * AS_SCREEN_W / AS_MAX(ww, 1);
    in->front.y = in->rear.y = (float)my * AS_SCREEN_H / AS_MAX(wh, 1);
    /* test hook: ASTRO_TAP=frame:x:y holds a finger down at x, y for 3 frames from that frame */
    static int tap_frame;
    const char *tap = getenv("ASTRO_TAP");
    if (tap) {
        int f0; float tx, ty;
        tap_frame++;
        if (sscanf(tap, "%d:%f:%f", &f0, &tx, &ty) == 3 && tap_frame >= f0 && tap_frame < f0 + 3) {
            in->front.down = true; in->front.x = tx; in->front.y = ty;
        }
    }
    in->front.tapped = in->front.down && !fd; in->front.released = !in->front.down && fd;
    in->rear.tapped = in->rear.down && !rd; in->rear.released = !in->rear.down && rd;
    as_input_update(in, h, lx, ly, rx, ry, dt);
}

int as_battery_percent(bool *charging) {
    int secs, pct;
    SDL_PowerState st = SDL_GetPowerInfo(&secs, &pct);
    if (charging) *charging = st == SDL_POWERSTATE_CHARGING || st == SDL_POWERSTATE_CHARGED;
    if (getenv("ASTRO_SHOT")) { if (charging) *charging = false; return 76; }   /* stable screenshots */
    return pct;
}
void as_local_time(int *h, int *m) {
    if (getenv("ASTRO_SHOT")) { *h = 21; *m = 40; return; }
    time_t t = time(NULL); struct tm *lt = localtime(&t); *h = lt->tm_hour; *m = lt->tm_min;
}
static int g_24h_override = -1;
void as_set_clock_24h(int on) { g_24h_override = on; }
bool as_clock_24h(void) { return g_24h_override != 0; }
uint64_t as_ticks_us(void) { return SDL_GetPerformanceCounter() * 1000000ull / SDL_GetPerformanceFrequency(); }
#endif

/* ------------------------------------------------------------------ shared */
/* A palette that fails to load falls back to the default, so a bad theme never stops an app. */
static void load_theme(const AsAppConfig *c) {
    const char *file = c->theme;
    char path[512];
#ifndef __vita__
    if (getenv("ASTRO_THEME")) file = getenv("ASTRO_THEME");
    else
#endif
    if (file && !strchr(file, ':') && file[0] != '/') {
        snprintf(path, sizeof path, "%s/%s", c->asset_root, file);
        file = path;
    }
    if (!file) return;
    static AsPalette p;
    char err[200];
    if (as_palette_load(file, &p, err, sizeof err)) as_palette_use(&p);
    else fprintf(stderr, "astro: theme not used, %s\n", err);
}

bool as_app_init(const AsAppConfig *cfg) {
    AsAppConfig c = *cfg;
    if (!c.title) c.title = "Astro";
#ifdef __vita__
    if (!c.asset_root) c.asset_root = "app0:";
#elif defined(__psp__)
    if (!c.asset_root) c.asset_root = ".";   /* the folder EBOOT.PBP runs from */
#else
    if (!c.asset_root) c.asset_root = getenv("ASTRO_ASSETS") ? getenv("ASTRO_ASSETS") : ".";
#endif
    if (!plat_init(&c)) { fprintf(stderr, "astro: platform init failed: %s\n", SDL_GetError()); return false; }
    load_theme(&c);
    as_theme_set(c.mode, c.accent);
    if (!as_gfx_init(g_ren, c.asset_root)) { fprintf(stderr, "astro: fonts not found under %s/assets/fonts\n", c.asset_root); return false; }
    g_last_us = as_ticks_us();
    return true;
}

void as_app_shutdown(void) {
    as_icons_free();
    as_gfx_shutdown();
#ifndef __psp__
    if (g_ren) SDL_DestroyRenderer(g_ren);
    if (g_win) SDL_DestroyWindow(g_win);
#endif
    SDL_Quit();
}

bool as_frame_begin(void) {
    uint64_t now = as_ticks_us();
    float dt = (now - g_last_us) / 1e6f;
#ifndef __vita__
    if (getenv("ASTRO_SHOT")) dt = 1.f / 60;   /* headless captures: every run settles the same way */
#endif
    g_last_us = now;
    plat_poll(dt);
    {
        const AsInput *in = as_in();
        if (in->buttons || in->front.down || in->rear.down || in->lx || in->ly || in->rx || in->ry) g_input_us = now;
    }
    as_motion_begin_frame(dt);
    as_gfx_begin_frame();
    return !g_quit;
}

void as_frame_end(void) {
    as_toast_draw();
    as_gfx_end_frame();   /* on the PSP this also swaps */
#ifndef __psp__   /* (not even referenced there: SDL's PSP renderer would bring a 1 MB list along) */
    SDL_RenderPresent(g_ren);
#endif
    /* Idle paces: wait, refresh by refresh, until this frame has had its share of time since the
     * last one ended. By the clock, not a count of extra refreshes: on the Vita the present only
     * queues the frame and returns, so "one refresh more" still came out at 60 fps. */
    static uint64_t last_end;
    uint64_t now = as_ticks_us();
    if (g_pace > 1 && last_end) {
        uint64_t due = last_end + (uint64_t)g_pace * 16683 - 4000;   /* (4 ms early: land on the refresh) */
#if defined(__vita__)
        while (now < due) { sceDisplayWaitVblankStart(); now = as_ticks_us(); }
#elif defined(__psp__)
        while (now < due) { sceDisplayWaitVblankStart(); now = as_ticks_us(); }
#else
        if (now < due) { SDL_Delay((uint32_t)((due - now) / 1000)); now = as_ticks_us(); }
#endif
    }
    last_end = now;
}
