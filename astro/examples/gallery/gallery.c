/* Astro gallery.
 *   Select / tap the rear touchpad   next screen      Start   cycle Dusk / Daylight / Ink
 *   every screen is fully usable by touch too (mouse on desktop)
 *   everything else is handled by the screen (each follows the Astro button grammar)
 *
 * Specimens:  ASTRO_SHOT=<dir> ./astro_gallery   renders every screen in Dusk, Daylight and OLED. */
#include "gallery.h"
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_scene;

void gallery_hints(const AsHint *h, int n) { as_hints(as_frame_hints(), h, n); }

/* ASTRO_GRID=1: overlay the 8 px grid (faint), the 32 px margins and the frame bands, for
 * auditing alignment. Every edge in a Astro screen should land on one of these lines. */
static void grid_overlay(void) {
    if (!getenv("ASTRO_GRID")) return;
    AsColor g = as_hexa(0xFF3B6B, 0.10f), m = as_hexa(0x00D1FF, 0.45f);
    for (int x = 0; x < AS_SCREEN_W; x += 8) as_fill(as_rect((float)x, 0, 1, AS_SCREEN_H), 0, g);
    for (int y = 0; y < AS_SCREEN_H; y += 8) as_fill(as_rect(0, (float)y, AS_SCREEN_W, 1), 0, g);
    AsRect bands[] = { as_frame_top(), as_frame_body(), as_frame_hints() };
    for (int i = 0; i < 3; i++) as_stroke(bands[i], 0, 1, m);
}

static void shots(const char *dir) {
    static const AsMode modes[] = { AS_MODE_DUSK, AS_MODE_DAYLIGHT, AS_MODE_OLED };
    for (size_t m = 0; m < AS_LEN(modes); m++) {
        as_theme_set(modes[m], AS_ACCENT_IRIS);
        for (int s = 0; s < SCENE_COUNT; s++) {
            as_ambient(as_hexa(0, 0));
            SCENES[s].enter();
            for (int f = 0; f < 150; f++) {   /* let every spring settle */
                as_input_update(as_in_mut(), 0, 0, 0, 0, 0, 1.f / 60);
                as_motion_begin_frame(1.f / 60);
                as_gfx_begin_frame();
                SCENES[s].frame();
                as_toast_draw();
                grid_overlay();
                as_gfx_end_frame();
                if (f == 149) {
                    char p[512];
                    snprintf(p, sizeof(p), "%s/%s_%02d_%s.png", dir, m == 2 ? "oled" : m ? "daylight" : "dusk", s + 1, SCENES[s].name);
                    printf("%s %s\n", as_screenshot(p) ? "wrote" : "FAILED", p);
                }
                SDL_RenderPresent(as_gfx_renderer());
            }
        }
    }
}

int main(int argc, char **argv) {
    (void)argc; (void)argv;
    AsAppConfig cfg = { .title = "Astro Gallery", .mode = AS_MODE_DUSK, .accent = AS_ACCENT_IRIS };
    if (!as_app_init(&cfg)) return 1;
    const char *shot = getenv("ASTRO_SHOT");
    if (shot) { shots(shot); as_app_shutdown(); return 0; }

    SCENES[g_scene].enter();
    while (as_frame_begin()) {
        /* Select, or a tap on the rear touchpad (right mouse on desktop), moves to the next screen */
        if (as_pressed(AS_SELECT) || as_in()->rear.tapped) {
            g_scene = (g_scene + 1) % SCENE_COUNT;
            as_ambient(as_hexa(0, 0));
            SCENES[g_scene].enter();
            as_input_consume();
        }
        if (as_pressed(AS_START)) {
            AsMode m = (AsMode)((as_theme_mode() + 1) % AS_MODE_COUNT);
            as_theme_set(m, as_theme_accent());
            char msg[48];
            snprintf(msg, sizeof(msg), "%s theme", as_mode_name(m));
            as_toast_show(AS_TOAST_INFO, msg);
        }
        SCENES[g_scene].frame();
        grid_overlay();
        as_frame_end();
    }
    as_app_shutdown();
    return 0;
}
