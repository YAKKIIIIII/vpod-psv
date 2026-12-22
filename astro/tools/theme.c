/* astro_theme: palette tool.
 *
 *   astro_theme check [file.md]   parse a palette and check every text/surface pairing in every
 *                                mode and accent against WCAG (default palette if no file).
 *                                Exit status 1 on any failure, so it can gate CI.
 *   astro_theme print [file.md]   write the palette as markdown (normalised), default if no file.
 *   astro_theme test [astro.md]    self-test the reader and writer; with a path, also check that
 *                                the file matches the built-in default exactly. */
#include "astro/astro.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { const char *fg_name, *bg_name; AsColor fg, bg; float min; } Pair;

static bool load(const char *path, AsPalette *p) {
    if (!path) { *p = *as_palette_default(); return true; }
    char err[200];
    if (as_palette_load(path, p, err, sizeof err)) return true;
    fprintf(stderr, "%s: %s\n", path, err);
    return false;
}

static int check(const AsPalette *pal, bool verbose) {
    as_palette_use(pal);
    int fails = 0;
    for (int m = 0; m < AS_MODE_COUNT; m++)
        for (int a = 0; a < as_accent_count(); a++) {
            as_theme_set((AsMode)m, a);
            const AsTheme *t = as_theme();
            AsColor sfc[] = { t->bg_top, t->bg_bottom, t->surface1, t->surface2, t->surface3 };
            const char *sn[] = { "bg_top", "bg_bottom", "surface1", "surface2", "surface3" };
            Pair p[64];
            int n = 0;
            for (int s = 0; s < 5; s++) {
                p[n++] = (Pair){ "text", sn[s], t->text, sfc[s], 7.0f };
                p[n++] = (Pair){ "text2", sn[s], t->text2, sfc[s], 4.5f };
                p[n++] = (Pair){ "text3", sn[s], t->text3, sfc[s], 4.5f };
                p[n++] = (Pair){ "accent_text", sn[s], t->accent_text, sfc[s], 4.5f };
                p[n++] = (Pair){ "danger", sn[s], t->danger, sfc[s], 4.5f };
            }
            p[n++] = (Pair){ "on_accent", "accent", t->on_accent, t->accent, 4.5f };
            p[n++] = (Pair){ "on_danger", "danger", t->on_danger, t->danger, 4.5f };
            p[n++] = (Pair){ "focus", "bg_top", t->focus, t->bg_top, 3.0f };
            p[n++] = (Pair){ "glyph_fg", "glyph_bg", t->glyph_fg, t->glyph_bg, 4.5f };
            for (int i = 0; i < n; i++) {
                float c = as_contrast(p[i].fg, p[i].bg);
                bool ok = c >= p[i].min;
                if (!ok) fails++;
                if (!ok || (verbose && a == 0))
                    printf("%-8s %-8s %-12s on %-9s %5.2f  %s (needs %.1f)\n", as_mode_name((AsMode)m),
                           as_accent_name(a), p[i].fg_name, p[i].bg_name, c, ok ? "ok" : "FAIL", p[i].min);
            }
        }
    printf("%s: %d failing pairs\n", pal->name, fails);
    return fails;
}

static char *format(const AsPalette *p) {
    int n = as_palette_format(p, NULL, 0);
    char *buf = malloc((size_t)n + 1);
    as_palette_format(p, buf, n + 1);
    return buf;
}

/* ------------------------------------------------------------------ self-test */
static int g_fail, g_pass;
static void expect(bool ok, const char *what) {
    if (ok) g_pass++;
    else { g_fail++; printf("FAIL  %s\n", what); }
}

static bool same(const AsPalette *a, const AsPalette *b) {
    if (strcmp(a->name, b->name) || a->accents != b->accents) return false;
    if (memcmp(a->mode, b->mode, sizeof a->mode)) return false;
    for (int i = 0; i < a->accents; i++) {
        const AsAccentColors *x = &a->accent[i], *y = &b->accent[i];
        if (strcmp(x->name, y->name) || memcmp(&x->dark, &y->dark, sizeof(AsColor) * 4)) return false;
    }
    return true;
}

/* Replace the first occurrence of `from` in md with `to` and expect parsing to fail with a
 * message containing `want`. */
static void expect_error(const char *md, const char *from, const char *to, const char *want) {
    const char *at = strstr(md, from);
    if (!at) { expect(false, from); return; }
    size_t n = strlen(md) + strlen(to) + 1;
    char *bad = malloc(n);
    snprintf(bad, n, "%.*s%s%s", (int)(at - md), md, to, at + strlen(from));
    AsPalette p;
    char err[200] = "";
    bool ok = as_palette_parse(bad, &p, err, sizeof err);
    char what[300];
    snprintf(what, sizeof what, "'%s' -> '%s' gives an error with \"%s\" (got: %s)", from, to, want, ok ? "parsed" : err);
    expect(!ok && strstr(err, want), what);
    free(bad);
}

static int selftest(const char *path) {
    const AsPalette *def = as_palette_default();
    char *md = format(def);
    AsPalette p;
    char err[200] = "";
    expect(as_palette_parse(md, &p, err, sizeof err), "the default palette's markdown parses");
    expect(same(&p, def), "markdown round-trips to the same palette");

    /* applying the parsed palette gives the same live theme */
    as_palette_use(NULL);
    as_theme_set(AS_MODE_DUSK, AS_ACCENT_IRIS);
    AsTheme a = *as_theme();
    as_palette_use(&p);
    as_theme_set(AS_MODE_DUSK, AS_ACCENT_IRIS);
    expect(!memcmp(&a, as_theme(), sizeof a), "a parsed palette builds the same theme");

    /* the lamp and see-through tokens keep their alpha */
    expect(def->mode[AS_MODE_DUSK].lamp.a == 14 && def->mode[AS_MODE_INK].lamp.a == 0, "lamp glow alpha");

    /* errors */
    expect_error(md, "| `scrim` |", "| `scrimm` |", "unknown token 'scrimm'");
    expect_error(md, "| `well` | #18141C |", "| `well` | 8px |", "colour only");
    expect_error(md, "| `well` | #18141C |", "| `well` | #18141 |", "not a colour");
    expect_error(md, "| `text3` | #AFA4A9 | Meta text only (4.5:1) |\n", "", "Dusk is missing 'text3'");
    expect_error(md, "| Iris | #B4ADFF |", "| Iris | blue |", "not a colour");
    expect_error(md, "## Accents", "## Notes", "no accents");
    expect_error(md, "## Ink", "## Inky", "no Ink table");
    /* palettes from before OLED existed still load, using Astro's OLED */
    {
        const char *cut = strstr(md, "\n## OLED"), *acc = strstr(md, "\n## Accents");
        size_t n = strlen(md) + 1;
        char *old = malloc(n);
        snprintf(old, n, "%.*s%s", (int)(cut - md), md, acc);
        expect(as_palette_parse(old, &p, err, sizeof err) && same(&p, def), "a palette without an OLED table uses Astro's OLED");
        free(old);
    }

    /* prose and unknown sections are ignored, so a palette can carry notes */
    {
        size_t n = strlen(md) + 200;
        char *extra = malloc(n);
        snprintf(extra, n, "%s\n## Spacing\n\n| gap | 99px |\n\nSome notes.\n", md);
        expect(as_palette_parse(extra, &p, err, sizeof err) && same(&p, def), "unknown sections are ignored");
        free(extra);
    }
    /* a user palette with fewer accents and a new name */
    {
        AsPalette q = *def;
        snprintf(q.name, sizeof q.name, "Moss");
        q.accents = 2;
        snprintf(q.accent[1].name, sizeof q.accent[1].name, "Lichen");
        q.mode[AS_MODE_DUSK].text2 = (AsColor){ 0xab, 0xcd, 0xef, 0x80 };
        char *m2 = format(&q);
        AsPalette r;
        expect(as_palette_parse(m2, &r, err, sizeof err) && same(&r, &q), "custom palette round-trips");
        as_palette_use(&r);
        expect(as_accent_count() == 2 && !strcmp(as_accent_name(1), "Lichen"), "accents come from the palette");
        as_theme_set(AS_MODE_DUSK, 7);
        expect(as_theme_accent() == 1, "accent index clamps to the palette");
        free(m2);
    }
    as_palette_use(NULL);

    if (path) {
        AsPalette f;
        bool ok = as_palette_load(path, &f, err, sizeof err);
        expect(ok, "the default palette file loads");
        expect(ok && same(&f, def), "the default palette file matches the built-in default");
        FILE *fp = fopen(path, "rb");
        if (fp) {
            static char buf[64 * 1024];
            size_t n = fread(buf, 1, sizeof buf - 1, fp);
            buf[n] = 0;
            fclose(fp);
            expect(!strcmp(buf, md), "the default palette file is exactly `astro_theme print` (rerun it)");
        }
    }
    free(md);
    printf("%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}

int main(int argc, char **argv) {
    const char *cmd = argc > 1 ? argv[1] : "check";
    const char *file = argc > 2 ? argv[2] : NULL;
    AsPalette p;
    if (!strcmp(cmd, "check")) {
        if (!load(file, &p)) return 1;
        return check(&p, false) ? 1 : 0;
    }
    if (!strcmp(cmd, "print")) {
        if (!load(file, &p)) return 1;
        char *md = format(&p);
        fputs(md, stdout);
        free(md);
        return 0;
    }
    if (!strcmp(cmd, "test")) return selftest(file);
    fprintf(stderr, "usage: astro_theme check|print [file.md] | test [themes/astro.md]\n");
    return 2;
}
