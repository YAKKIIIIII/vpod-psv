/* progress: Progress bar (determinate or indeterminate) and the three-dot spinner.
 * Needs: material. */
#include "as_ui_int.h"

void as_progress(AsId id, AsRect r, float v) {
    const AsTheme *t = T;
    float rad = r.h * 0.5f;
    as__sunken(r, rad);
    if (v >= 0) {
        float vv = as_spring(ON(id, 0x9a), clamp01(v), AS_SPRING_GLIDE);
        if (vv > 0.001f) as_fill(as_rect(r.x, r.y, AS_MAX(r.h, roundf(r.w * vv)), r.h), rad, t->accent);
    } else {
        float ph = fmodf(as_time() * 0.7f, 1.f);
        float w = roundf(r.w * 0.32f), x = r.x - w + (r.w + w) * as_ease_in_out(ph);
        as_clip_push(r);
        as_fill(as_rect(x, r.y, w, r.h), rad, t->accent);
        as_clip_pop();
    }
}

/* Three 8 px dots, 8 apart, breathing in sequence. */
void as_spinner(float cx, float cy, float size, AsColor c) {
    float d = roundf(size / 4.f), gap = d;
    for (int i = 0; i < 3; i++) {
        float ph = as_motion_enabled() ? fmodf(as_time() * 1.4f - i * 0.18f, 1.f) : 0.5f;
        float k = 0.5f - 0.5f * cosf(ph * 6.2831853f);
        float x = roundf(cx) + (i - 1) * (d + gap);
        as_circle(x, roundf(cy) - k * d * 0.5f, d * 0.5f * (0.8f + 0.2f * k), as_alpha(c, 0.35f + 0.65f * k));
    }
}
