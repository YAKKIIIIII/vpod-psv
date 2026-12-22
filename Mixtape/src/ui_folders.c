/* Folders view: the memory card as it is. Top bar: where you are + settings + status; the
 * browser fills the body; the mini player floats at y 416 while something plays.
 * ✕ plays a file (and the rest of its folder after it), □ shuffles the folder you're in
 * (sub-folders too), △ / long press offers more. */
#include "mixtape.h"
#include "decoders.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { FM_NONE, FM_FILE, FM_FOLDER };
static int g_fmenu = FM_NONE;
static char g_ftarget[MC_PATH];
static int g_zone;

typedef struct { char **p; int n, cap; } Paths;
static void paths_add(Paths *ps, const char *p) {
    if (ps->n == ps->cap) { ps->cap = ps->cap ? ps->cap * 2 : 256; ps->p = realloc(ps->p, sizeof(char *) * (size_t)ps->cap); }
    ps->p[ps->n++] = strdup(p);
}
static void paths_free(Paths *ps) { for (int i = 0; i < ps->n; i++) free(ps->p[i]); free(ps->p); memset(ps, 0, sizeof *ps); }

static void collect(Paths *ps, const char *dir, int depth, bool recurse) {
    if (depth > 6 || ps->n >= 5000) return;
    McDir d;
    if (!mc_dir_read(dir, &d, MIXTAPE_EXTS, false)) return;
    for (int i = 0; i < d.n; i++) {   /* files first (they sort after folders, so two passes) */
        if (d.e[i].dir) continue;
        char p[MC_PATH];
        mc_path_join(p, sizeof p, dir, d.e[i].name);
        paths_add(ps, p);
    }
    if (recurse)
        for (int i = 0; i < d.n; i++) {
            if (!d.e[i].dir) continue;
            char p[MC_PATH];
            mc_path_join(p, sizeof p, dir, d.e[i].name);
            collect(ps, p, depth + 1, true);
        }
    mc_dir_free(&d);
}

static void play_folder(const char *dir, bool shuffle) {
    Paths ps = { 0 };
    collect(&ps, dir, 0, true);
    if (!ps.n) { as_toast_show(AS_TOAST_INFO, "No music in this folder"); return; }
    pl_play((const char *const *)ps.p, ps.n, shuffle ? -1 : 0, shuffle);
    paths_free(&ps);
    push(SCR_NOW);
}

/* Plays the files of the current folder, starting at `file`. */
static void play_from(const char *file) {
    Paths ps = { 0 };
    collect(&ps, A.br.cwd, 0, false);
    int start = 0;
    for (int i = 0; i < ps.n; i++) if (!strcmp(ps.p[i], file)) start = i;
    if (ps.n) pl_play((const char *const *)ps.p, ps.n, start, false);
    paths_free(&ps);
    push(SCR_NOW);
}

static void row_fn(McBrowser *b, const char *path, const McEntry *e, char *detail, size_t dn, char *value, size_t vn,
                   AsIcon *icon, bool *selected, void *user) {
    (void)b; (void)e; (void)detail; (void)dn; (void)user;
    if (pl_active() && !strcmp(pl_now()->path, path)) {
        *selected = true;
        *icon = pl_playing() ? as_icon_volume : as_icon_pause;
    }
    const char *ext = mc_ext(path);
    char up[8];
    snprintf(up, sizeof up, "%s", ext);
    for (char *c = up; *c; c++) if (*c >= 'a' && *c <= 'z') *c = (char)(*c - 32);
    char size[24];
    snprintf(size, sizeof size, "%s", value);
    snprintf(value, vn, "%s  \xC2\xB7  %s", up, size);
}

void scr_folders_enter(void) {
    g_zone = 0;
    mc_browser_go(&A.br, A.root);
}

void scr_folders(void) {
    bool menu = mc_menu_active(&A.menu);
    bool mini = pl_active();
    if (!mini) g_zone = 0;
    A.br.row_fn = row_fn;
    bool at_top = !A.br.at_roots && !mc_strcasecmp(A.br.cwd, A.root);   /* the music folder: ○ goes back to Library */
    if (!menu) {
        if (as_pressed(AS_START)) { push(SCR_SETTINGS); return; }
        if (at_top && g_zone == 0 && as_pressed(AS_BACK)) { pop(); return; }
        if (g_zone == 1) {
            if (as_nav(AS_UP)) g_zone = 0;
            else if (as_pressed(AS_CONFIRM)) { push(SCR_NOW); return; }
        } else if (mini && as_nav(AS_DOWN) && A.br.list.index >= A.br.list.count - 1) { g_zone = 1; as_input_consume(); }
    }
    as_ambient(as_hexa(0, 0));
    as_backdrop();
    AsRect bar = as_frame_top();
    char crumb[MC_PATH + 64];
    mc_browser_crumb(&A.br, crumb, sizeof crumb, bar.w - AS_U(30));
    mc_back_bar(at_top ? "Library" : NULL, at_top ? "Folders" : crumb);
    mixtape_settings_button();

    AsRect body = as_frame_body();
    float bottom = mini ? AS_U(51) : as_bottom(body);
    int idx = 0;
    McBrowserEvent ev = mc_browser_frame(&A.br, as_rect(body.x, body.y, body.w, bottom - body.y), !menu && g_zone == 0, &idx);
    char path[MC_PATH];
    if (ev != MC_BR_NONE && ev != MC_BR_LEAVE) mc_browser_path(&A.br, idx, path, sizeof path);
    switch (ev) {
    case MC_BR_OPEN: play_from(path); return;
    case MC_BR_SECONDARY: play_folder(A.br.at_roots ? path : A.br.cwd, true); return;
    case MC_BR_OPTIONS: {
        snprintf(g_ftarget, sizeof g_ftarget, "%s", path);
        bool dir = A.br.at_roots || (idx < A.br.dir.n && A.br.dir.e[idx].dir);
        if (dir) {
            McMenuItem it[] = { { as_icon_play, "Play folder", NULL, false }, { as_icon_shuffle, "Shuffle folder", "Includes the folders inside it", false } };
            g_fmenu = FM_FOLDER;
            mc_menu_open(&A.menu, mc_basename(path)[0] ? mc_basename(path) : path, it, 2);
        } else {
            McMenuItem it[] = { { as_icon_play, "Play", NULL, false }, { as_icon_queue, "Play next", NULL, false }, { as_icon_plus, "Add to queue", NULL, false } };
            g_fmenu = FM_FILE;
            char name[256];
            mc_pretty_name(path, name, sizeof name, false);
            mc_menu_open(&A.menu, name, it, 3);
        }
        break;
    }
    case MC_BR_LEAVE: pop(); return;
    default: break;
    }

    if (mini && mixtape_mini(as_rect(body.x, AS_U(52), body.w, AS_H_MINI), !menu && g_zone == 1)) { push(SCR_NOW); return; }

    if (!menu) {
        AsHint h[5];
        int n = 0;
        if (g_zone == 1) h[n++] = (AsHint){ AS_CONFIRM, 0, "Now Playing" };
        else if (A.br.list.count) h[n++] = (AsHint){ AS_CONFIRM, 0, "Open" };
        if (g_zone == 0) h[n++] = (AsHint){ AS_BACK, 0, at_top || A.br.at_roots ? "Back" : "Up" };
        if (g_zone == 0 && A.br.list.count) h[n++] = (AsHint){ AS_TRIANGLE, 0, "Options" };
        if (!A.br.at_roots) h[n++] = (AsHint){ AS_SQUARE, 0, "Shuffle folder" };
        h[n++] = (AsHint){ AS_START, 0, "Settings" };
        as_hints(as_frame_hints(), h, n);
    }

    int c = mc_menu_frame(&A.menu);
    if (c >= 0) {
        if (g_fmenu == FM_FOLDER) play_folder(g_ftarget, c == 1);
        else if (g_fmenu == FM_FILE) {
            if (c == 0) play_from(g_ftarget);
            else if (c == 1) { pl_play_next(g_ftarget); as_toast_show(AS_TOAST_SUCCESS, "Playing next"); }
            else { pl_add(g_ftarget); as_toast_show(AS_TOAST_SUCCESS, "Added to the queue"); }
        }
        g_fmenu = FM_NONE;
    } else if (c == -2) g_fmenu = FM_NONE;
}
