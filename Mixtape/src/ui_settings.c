/* Settings: categories down the left (x 32..272, 48 rows), the panel on the right (x 304..928).
 * Also the music-folder picker. */
#include "mixtape.h"
#include "decoders.h"
#include "shell_link.h"
#include "netease.h"
#include <stdio.h>
#include <string.h>

static const char *const CATS[] = { "曲库", "播放", "外观", "关于" };
static const AsIcon CAT_ICONS[] = { as_icon_folder, as_icon_volume, as_icon_sun, as_icon_info };
enum { C_LIBRARY, C_PLAYBACK, C_LOOK, C_ABOUT, C_COUNT };
static struct { int cat, zone, row; } S;

void scr_settings_enter(void) {
    memset(&S, 0, sizeof S);
}

static const char *clock_name(void) { return A.clock == 0 ? "跟随系统" : A.clock == 1 ? "24 小时制" : "12 小时制"; }

static int nrows(int cat) {
    switch (cat) {
    case C_LIBRARY: return 3;
#ifdef __vita__
    case C_PLAYBACK: return 4;   /* + playing outside Mixtape (the mixtapeshell plugin) + NetEase quality */
#else
    case C_PLAYBACK: return 3;
#endif
    case C_LOOK: return 4;
    case C_ABOUT: return 4;
    default: return 0;
    }
}

/* d: -1 / +1 from left / right, or +1 with activate from confirm / tap */
static void change(int cat, int row, int d, bool activate) {
    if (cat == C_LIBRARY) {
        if (!activate) return;
        if (row == 0) push(SCR_PICKER);
        else if (row == 1) { mixtape_rescan(); as_toast_show(AS_TOAST_INFO, "正在重新扫描音乐"); }
        else {
            int removed = ns_cache_clear();
            char done[80]; snprintf(done, sizeof done, "缓存已清理 · 删除 %d 个文件", removed);
            as_toast_show(AS_TOAST_SUCCESS, done);
        }
    } else if (cat == C_PLAYBACK) {
        if (!activate && d == 0) return;
        if (row == 3) { ns_quality_cycle(d ? d : 1); mixtape_save_settings(); return; }
        if (row == 0) A.resume = !A.resume;
        else if (row == 1) A.awake = !A.awake;
        else { A.outside = !A.outside; pl_set_outside(A.outside); }
    } else if (cat == C_LOOK) {
        switch (row) {
        case 0: as_theme_set((AsMode)((as_theme_mode() + AS_MODE_COUNT + d) % AS_MODE_COUNT), as_theme_accent()); break;
        case 1: as_theme_set(as_theme_mode(), (as_theme_accent() + as_accent_count() + d) % as_accent_count()); break;
        case 2: if (activate || d) { A.motion_off = !A.motion_off; mixtape_apply_settings(); } break;
        case 3: A.clock = (A.clock + 3 + d) % 3; mixtape_apply_settings(); break;
        }
    } else return;
    mixtape_save_settings();
}

void scr_settings(void) {
    AsRect body = as_frame_body();
    AsRect side = as_cut_left(&body, AS_U(30));
    as_cut_left(&body, AS_U(4));
    int nr = nrows(S.cat);
    if (S.zone == 0) {
        if (as_nav(AS_UP) && S.cat > 0) S.cat--;
        if (as_nav(AS_DOWN) && S.cat < C_COUNT - 1) S.cat++;
        if (as_nav(AS_RIGHT) || as_pressed(AS_CONFIRM)) { S.zone = 1; S.row = 0; as_input_consume(); }
        if (as_pressed(AS_BACK)) { mixtape_save_settings(); pop(); return; }
    } else {
        if (as_pressed(AS_BACK)) { S.zone = 0; as_input_consume(); }
        else {
            if (as_nav(AS_UP) && S.row > 0) S.row--;
            if (as_nav(AS_DOWN) && S.row < nr - 1) S.row++;
            int d = as_nav(AS_LEFT) ? -1 : as_nav(AS_RIGHT) ? 1 : 0;
            bool act = as_pressed(AS_CONFIRM);
            if (d == -1 && !(S.cat == C_LOOK && S.row != 2) && !(S.cat == C_PLAYBACK && S.row == 3)) { S.zone = 0; d = 0; }   /* nothing to cycle: left goes back */
            if (d || act) change(S.cat, S.row, act ? 1 : d, act);
        }
    }
    as_ambient(as_hexa(0, 0));
    as_backdrop();
    mc_back_bar(NULL, "设置");

    for (int i = 0; i < C_COUNT; i++) {
        AsRowSpec r = { CAT_ICONS[i], CATS[i], NULL, NULL, AS_ACC_NONE, false, false, false, i == S.cat };
        if (as_row(as_idx(as_id("set.cat"), i), as_rect(side.x - AS_U(2), side.y + i * AS_H_ROW_DENSE, side.w + AS_U(2), AS_H_ROW_DENSE), &r, S.zone == 0 && S.cat == i) == AS_G_TAP) {
            S.cat = i; S.zone = 0; S.row = 0;
        }
    }
    as_txt(AS_T_TITLE, CATS[S.cat], body.x, body.y, TH->text, AS_AL_LEFT);
    float gy = body.y + as_txt_h(AS_T_TITLE) + AS_U(2);
    AsHit hit = { -1, AS_G_NONE };
    int focus = S.zone == 1 ? S.row : -1;
    char lib_line[96], root_line[MC_PATH], cache_line[128];
    switch (S.cat) {
    case C_LIBRARY: {
        int found;
        if (lib_scanning(&found)) snprintf(lib_line, sizeof lib_line, "正在读取音乐\xE2\x80\xA6 已找到 %d 首", found);
        else snprintf(lib_line, sizeof lib_line, "%d 首歌曲  \xC2\xB7  %d 张专辑  \xC2\xB7  %d 位作者", g_lib->ntracks, g_lib->nshown, g_lib->nartists);
        snprintf(root_line, sizeof root_line, "%s", A.root);
        int cs = 0; long long cb = 0; ns_cache_stats(&cs, &cb);
        snprintf(cache_line, sizeof cache_line, "在线音频 %d/%d 首 · 总缓存 %.1f MB · 确认清理", cs, NS_CACHE_SONG_LIMIT, (double)cb / (1024.0 * 1024.0));
        AsRowSpec rows[] = {
            { as_icon_folder, "音乐文件夹", root_line, NULL, AS_ACC_CHEVRON },
            { as_icon_refresh, "重新扫描曲库", lib_line, NULL, AS_ACC_NONE },
            { as_icon_trash, "清理缓存", cache_line, NULL, AS_ACC_NONE },
        };
        as_group(as_id("set.lib"), body.x, gy, body.w, rows, 3, focus, &hit);
        as_txt_wrap(AS_T_CALLOUT, "Vpod 读取文件标签（标题、歌手、专辑、封面）。没有标签的文件会按所在文件夹命名。",
                    body.x, gy + as_group_h(rows, 3) + AS_U(3), body.w, TH->text3, AS_AL_LEFT, 3);
        break;
    }
    case C_PLAYBACK: {
#ifdef __vita__
        /* Mixtape plays on behind PS by itself (bg.c); the plugin, when it's there, also keeps
         * it going after Mixtape is closed */
        const char *outside_line = !shell_alive() ? (A.outside ? "开：离开 Vpod 后与熄屏时继续播放"
                                                               : "关：离开 Vpod 时暂停音乐")
                                 : pl_outside() ? "开：离开或关闭 Vpod 后继续播放"
                                 : "后台播放插件正在运行；开启后由它接管";
#else
        const char *outside_line = !shell_alive() ? "需要 mixtapeshell 后台插件（当前未运行）"
                                 : pl_outside() ? "开：离开或关闭 Vpod 后继续播放"
                                 : "后台播放插件正在运行；开启后由它接管";
#endif
        AsRowSpec rows[] = {
            { as_icon_queue, "从上次进度继续", "启动时恢复上次队列（暂停状态）", NULL, AS_ACC_TOGGLE, A.resume },
            { as_icon_moon, "播放时保持系统不休眠", "熄屏后音乐继续播放", NULL, AS_ACC_TOGGLE, A.awake },
            { as_icon_music, "离开 Vpod 后继续播放", outside_line, NULL, AS_ACC_TOGGLE, A.outside },
            { as_icon_volume, "网易云播放音质", ns_quality_label(), NULL, AS_ACC_NONE },
        };
        as_group(as_id("set.play"), body.x, gy, body.w, rows, nrows(C_PLAYBACK), focus, &hit);
        break;
    }
    case C_LOOK: {
        AsRowSpec rows[] = {
            { as_icon_moon, "界面主题", NULL, as_mode_name(as_theme_mode()), AS_ACC_CYCLE },
            { as_icon_sun, "强调色", NULL, as_accent_name(as_theme_accent()), AS_ACC_CYCLE },
            { as_icon_refresh, "减少动画", "动画立即到位，不做过渡", NULL, AS_ACC_TOGGLE, A.motion_off },
            { as_icon_clock, "时钟", NULL, clock_name(), AS_ACC_CYCLE },
        };
        as_group(as_id("set.look"), body.x, gy, body.w, rows, 4, focus, &hit);
        break;
    }
    case C_ABOUT: {
        char data[MC_PATH + 16];
        snprintf(data, sizeof data, "设置、曲库缓存与播放队列保存在 %s", mc_data_dir());
        AsRowSpec rows[] = {
            { as_icon_music, "Vpod " MIXTAPE_VERSION, "Mixtape 核心 + Vpod 主题，基于 Astro \xC2\xB7 构建 " MIXTAPE_BUILD, NULL, AS_ACC_NONE },
#ifdef __vita__
            { as_icon_check, "支持格式", "MP3、FLAC、Ogg Vorbis、WAV、M4A、AAC", NULL, AS_ACC_NONE },
#else
            { as_icon_check, "支持格式", "MP3、FLAC、Ogg Vorbis、WAV", NULL, AS_ACC_NONE },
#endif
            { as_icon_folder, "数据位置", data, NULL, AS_ACC_NONE },
            { as_icon_heart, "致谢", "Mixtape、dr_libs、stb_vorbis、Figtree (OFL)、Mage Icons (Apache 2.0)", NULL, AS_ACC_NONE },
        };
        as_group(as_id("set.about"), body.x, gy, body.w, rows, 4, focus, &hit);
        break;
    }
    }
    if (hit.gesture == AS_G_TAP) { S.zone = 1; S.row = hit.index; change(S.cat, hit.index, 1, true); }

    AsHint h[4];
    int n = 0;
    if (S.zone == 0) { h[n++] = (AsHint){ AS_UP, AS_DOWN, "选择" }; h[n++] = (AsHint){ AS_CONFIRM, 0, "打开" }; }
    else if (S.cat == C_LOOK && (S.row == 0 || S.row == 1 || S.row == 3)) { h[n++] = (AsHint){ AS_LEFT, AS_RIGHT, "切换" }; }
    else if (S.cat != C_ABOUT) h[n++] = (AsHint){ AS_CONFIRM, 0, "确认" };
    h[n++] = (AsHint){ AS_BACK, 0, "返回" };
    as_hints(as_frame_hints(), h, n);
}

/* ------------------------------------------------------------------ folder picker */
static McBrowser P;

void scr_picker_enter(void) {
    mc_browser_init(&P, A.root, NULL, as_icon_folder);
    P.dirs_only = true;
    mc_browser_go(&P, mc_is_dir(A.root) ? A.root : "");
}

void scr_picker(void) {
    as_ambient(as_hexa(0, 0));
    as_backdrop();
    bool roots = P.at_roots;
    if (as_pressed(AS_SQUARE) && !roots) {
        snprintf(A.root, sizeof A.root, "%s", P.cwd);
        mc_browser_init(&A.br, A.root, MIXTAPE_EXTS, as_icon_music);
        A.br.hide_ext = true;
        mc_browser_go(&A.br, A.root);
        mixtape_save_settings();
        mixtape_rescan();
        as_toast_show(AS_TOAST_SUCCESS, "音乐文件夹已切换");
        pop();
        return;
    }
    AsRect bar = as_frame_top();
    mc_back_bar(NULL, NULL);
    char crumb[MC_PATH + 64];
    mc_browser_crumb(&P, crumb, sizeof crumb, bar.w - AS_U(30));
    as_txt_fit(AS_T_HEADING, crumb, bar.x + AS_GLYPH + AS_U(2), as_cy(bar) - as_txt_h(AS_T_HEADING) * 0.5f, bar.w - AS_U(30), TH->text, AS_AL_LEFT);
    AsRect body = as_frame_body();
    as_txt(AS_T_CALLOUT, "选择 Vpod 扫描音乐的文件夹。", body.x, body.y, TH->text2, AS_AL_LEFT);
    AsRect area = as_rect(body.x, body.y + AS_U(5), body.w, body.h - AS_U(5));
    McBrowserEvent ev = mc_browser_frame(&P, area, true, NULL);
    if (ev == MC_BR_LEAVE) { pop(); return; }
    AsHint h[4];
    int n = 0;
    if (P.list.count) h[n++] = (AsHint){ AS_CONFIRM, 0, "打开" };
    if (!roots) h[n++] = (AsHint){ AS_SQUARE, 0, "使用此文件夹" };
    h[n++] = (AsHint){ AS_BACK, 0, roots ? "取消" : "上一级" };
    as_hints(as_frame_hints(), h, n);
}
