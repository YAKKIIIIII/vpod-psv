/* Playing in the background without a plugin (Vita).
 *
 * The package's ATTRIBUTE 0x88008 (CMakeLists.txt) keeps Mixtape running when you go to LiveArea
 * or another app (0x8) and turns off system suspend (0x80000), so the music goes on behind PS and
 * through the power button. The method follows ABSvita by DarthTigerson (MIT), which follows
 * ElevenMPV-A. With system suspend off, standby is ours: after IDLE_STANDBY_S with nothing playing
 * and no input, Mixtape asks for it.
 *
 * The system talks to us through SceAppMgr's queues: leaving (deactivate), coming back (activate,
 * resume: the system may also have turned the display back on), and closing from LiveArea, which
 * we must act on or the shell waits for us forever. */
#include "bg.h"

#ifdef __vita__
#include "mixtape.h"
#include <psp2/appmgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/power.h>
#include <string.h>

#define IDLE_STANDBY_S (10 * 60)

/* SceAppMgr's application event queue (not in the SDK's headers) */
typedef struct { int event; SceUID app_id; char param[56]; } AppMgrEvent;
int sceAppMgrReceiveEventNum(int *num);
int sceAppMgrReceiveEvent(AppMgrEvent *ev);

static volatile bool g_fg = true, g_quit, g_awake;
static volatile unsigned g_last_active;   /* seconds; 32 bits, so the power thread never reads it torn */
static bool g_resumed;

static unsigned now_s(void) { return (unsigned)(sceKernelGetProcessTimeWide() / 1000000); }

/* its own thread: the frame loop slows right down in the background */
static int power_thread(SceSize args, void *argp) {
    (void)args; (void)argp;
    for (;;) {
        if (g_awake) sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);
        else if (now_s() - g_last_active > IDLE_STANDBY_S) {
            mixtape_log("play: idle %d min, nothing playing: standby", IDLE_STANDBY_S / 60);
            g_last_active = now_s();
            scePowerRequestSuspend();
        }
        sceKernelDelayThread(1000 * 1000);
    }
    return 0;
}

void bg_init(void) {
    g_last_active = now_s();
    SceUID th = sceKernelCreateThread("mixtape_power", power_thread, 0x10000100, 0x2000, 0, 0, NULL);
    if (th >= 0) sceKernelStartThread(th, 0, NULL);
}

/* deactivate 0x10000002, activate 0x10000001, resume 0x10000003 (on both queues; the SDK names only some), close 0x20000001 */
static void on_event(int e) {
    if (e == 0x20000001) { g_quit = true; mixtape_log("play: closed from LiveArea"); }
    else if (e == 0x10000002) { if (g_fg) mixtape_log("play: in the background"); g_fg = false; }
    else if (e == 0x10000001 || e == 0x10000003) {
        if (!g_fg) mixtape_log("play: back in front");
        g_fg = true;
        g_resumed = true;
    }
}

void bg_poll(bool playing, bool input) {
    g_awake = playing;
    if (playing || input) g_last_active = now_s();
    static uint64_t next;
    uint64_t t = sceKernelGetProcessTimeWide();
    if (t < next) return;
    next = t + 50 * 1000;
    int n = 0;
    if (sceAppMgrReceiveEventNum(&n) == 0)
        while (n-- > 0) {
            AppMgrEvent ev;
            if (sceAppMgrReceiveEvent(&ev) < 0) break;
            on_event(ev.event);
        }
    SceAppMgrAppState st;
    memset(&st, 0, sizeof st);
    if (_sceAppMgrGetAppState(&st, sizeof st, 0x03570011) < 0) return;
    while (st.systemEventNum-- > 0) {
        SceAppMgrSystemEvent ev;
        if (sceAppMgrReceiveSystemEvent(&ev) < 0) break;
        on_event(ev.systemEvent);
    }
}

bool bg_foreground(void) { return g_fg; }
bool bg_quit(void) { return g_quit; }
bool bg_take_resumed(void) { bool r = g_resumed; g_resumed = false; return r; }
void bg_acquire_port(void) {
    static bool done;
    if (done) return;
    done = true;
    int r = sceAppMgrAcquireBgmPort();
    mixtape_log("audio: BGM port for the background: %08x", (unsigned)r);
}
#else
void bg_init(void) {}
void bg_poll(bool playing, bool input) { (void)playing; (void)input; }
bool bg_foreground(void) { return true; }
bool bg_quit(void) { return false; }
bool bg_take_resumed(void) { return false; }
void bg_acquire_port(void) {}
#endif
