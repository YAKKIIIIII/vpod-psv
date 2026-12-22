/* seek: Seek bar with elapsed / remaining time.
 * Needs: slider. */
#include "as_ui_int.h"

void as_format_time(char *out, size_t n, float s) {
    int t = (int)AS_MAX(0.f, s);
    if (t >= 3600) snprintf(out, n, "%d:%02d:%02d", t / 3600, (t / 60) % 60, t % 60);
    else snprintf(out, n, "%d:%02d", t / 60, t % 60);
}

/* Seek: 24 px slider band, then elapsed / remaining on a 20 px meta line. */
float as_seek(AsId id, AsRect r, float pos, float len, bool focused) {
    const AsTheme *t = T;
    AsRect bar = as_cut_top(&r, AS_U(3));
    if (len > 0) pos = as_slider(id, bar, pos / len, focused) * len;
    else as_slider(id, bar, 0, focused);
    char a[16], b[20], rem[16];
    as_format_time(a, sizeof(a), pos);
    as_format_time(rem, sizeof(rem), len - pos);
    snprintf(b, sizeof(b), "-%s", rem);
    as_txt(AS_T_META, a, r.x, r.y, t->text2, AS_AL_LEFT);
    as_txt(AS_T_META, b, as_right(r), r.y, t->text2, AS_AL_RIGHT);
    return pos;
}
