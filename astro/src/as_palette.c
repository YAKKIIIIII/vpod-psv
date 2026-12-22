/* Astro palettes: the default colours, and reading and writing palette markdown.
 *
 * This file holds every colour a theme can change. Nothing else in a palette is read: a Astro
 * theme is colour only. themes/astro.md is this default written out by `astro_theme print`;
 * `astro_theme test` fails if the two drift apart. */
#include "astro/as_theme.h"
#include <ctype.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* ------------------------------------------------------------------ default */
#define RGB(v)  { (uint8_t)((v) >> 16), (uint8_t)((v) >> 8), (uint8_t)(v), 255 }
#define RGBA(v) { (uint8_t)((v) >> 24), (uint8_t)((v) >> 16), (uint8_t)((v) >> 8), (uint8_t)(v) }

static const AsPalette DEFAULT = {
    .name = "Astro",
    .mode = {
        [AS_MODE_DUSK] = {
            .bg_top = RGB(0x201A26), .bg_bottom = RGB(0x121016),
            .surface1 = RGB(0x27212D), .surface2 = RGB(0x312B39), .surface3 = RGB(0x3E3747),
            .well = RGB(0x18141C), .rim = RGBA(0xFFEEDD13), .hairline = RGBA(0xFFF0E616),
            .text = RGB(0xF7F1EB), .text2 = RGB(0xCBC1BC), .text3 = RGB(0xAFA4A9),
            .focus = RGB(0xFFF5E8),
            .success = RGB(0x88E4B0), .warning = RGB(0xFFCC80), .danger = RGB(0xFF9393),
            .on_danger = RGB(0x2E0B0E),
            .shadow = RGB(0x060408), .scrim = RGBA(0x0B080EA3),
            .glyph_bg = RGB(0x3B3443), .glyph_fg = RGB(0xF7F1EB),
            .lamp = RGBA(0xFFDCC00E),
        },
        [AS_MODE_DAYLIGHT] = {
            .bg_top = RGB(0xF5F2F7), .bg_bottom = RGB(0xE8E3EE),
            .surface1 = RGB(0xFFFFFF), .surface2 = RGB(0xFFFFFF), .surface3 = RGB(0xFFFFFF),
            .well = RGB(0xE5DFEA), .rim = RGBA(0xFFFFFF00), .hairline = RGBA(0x2A1A3A1A),
            .text = RGB(0x1C1722), .text2 = RGB(0x564E5E), .text3 = RGB(0x645C6D),
            .focus = RGB(0x1C1722),
            .success = RGB(0x1C7448), .warning = RGB(0x8A5200), .danger = RGB(0xBF3129),
            .on_danger = RGB(0xFFFFFF),
            .shadow = RGB(0x2B1838), .scrim = RGBA(0x1C17225C),
            .glyph_bg = RGB(0x2B2531), .glyph_fg = RGB(0xFFFFFF),
            .lamp = RGBA(0xFFDCC000),
        },
        [AS_MODE_INK] = {
            .bg_top = RGB(0x000000), .bg_bottom = RGB(0x000000),
            .surface1 = RGB(0x17141B), .surface2 = RGB(0x221E27), .surface3 = RGB(0x302A36),
            .well = RGB(0x0B090D), .rim = RGBA(0xFFEEDD13), .hairline = RGBA(0xFFF0E616),
            .text = RGB(0xF7F1EB), .text2 = RGB(0xCBC1BC), .text3 = RGB(0xAFA4A9),
            .focus = RGB(0xFFF5E8),
            .success = RGB(0x88E4B0), .warning = RGB(0xFFCC80), .danger = RGB(0xFF9393),
            .on_danger = RGB(0x2E0B0E),
            .shadow = RGB(0x060408), .scrim = RGBA(0x0B080EA3),
            .glyph_bg = RGB(0x2E2934), .glyph_fg = RGB(0xF7F1EB),
            .lamp = RGBA(0xFFDCC000),
        },
        /* pure black for OLED panels: unlit pixels everywhere but the content. Shadows can't
         * show on black, so cards are told apart by a brighter rim and hairline instead. */
        [AS_MODE_OLED] = {
            .bg_top = RGB(0x000000), .bg_bottom = RGB(0x000000),
            .surface1 = RGB(0x0B0B0B), .surface2 = RGB(0x161616), .surface3 = RGB(0x242424),
            .well = RGB(0x000000), .rim = RGBA(0xFFFFFF1A), .hairline = RGBA(0xFFFFFF21),
            .text = RGB(0xF5F5F5), .text2 = RGB(0xC4C4C4), .text3 = RGB(0xA6A6A6),
            .focus = RGB(0xFFFFFF),
            .success = RGB(0x7EE0A6), .warning = RGB(0xFFC870), .danger = RGB(0xFF8C8C),
            .on_danger = RGB(0x2A0808),
            .shadow = RGB(0x000000), .scrim = RGBA(0x000000B8),
            .glyph_bg = RGB(0x262626), .glyph_fg = RGB(0xF5F5F5),
            .lamp = RGBA(0xFFFFFF00),
        },
    },
    .accent = {
        { "Iris",  RGB(0xB4ADFF), RGB(0x19143A), RGB(0x5545D6), RGB(0xFFFFFF) },
        { "Peach", RGB(0xFFB58F), RGB(0x3A1A0B), RGB(0xA8461A), RGB(0xFFFFFF) },
        { "Mint",  RGB(0x82E2C0), RGB(0x0A2C21), RGB(0x17694C), RGB(0xFFFFFF) },
        { "Rose",  RGB(0xFFA0B7), RGB(0x3A0F1D), RGB(0xAD2D57), RGB(0xFFFFFF) },
        { "Sky",   RGB(0x8FCBFF), RGB(0x0A2238), RGB(0x1D69B0), RGB(0xFFFFFF) },
    },
    .accents = 5,
};

const AsPalette *as_palette_default(void) { return &DEFAULT; }

/* ------------------------------------------------------------------ tokens */
typedef struct { const char *name, *role; size_t off; } Token;
#define TK(n, role) { #n, role, offsetof(AsModeColors, n) }
static const Token TOKENS[] = {
    TK(bg_top,    "Ground gradient, top (nearest the lamp)"),
    TK(bg_bottom, "Ground gradient, bottom"),
    TK(surface1,  "Cards and rows"),
    TK(surface2,  "Raised controls"),
    TK(surface3,  "Focused surface"),
    TK(well,      "Pressed-in tracks and inputs"),
    TK(rim,       "1 px lamp highlight along raised top edges"),
    TK(hairline,  "Separators"),
    TK(text,      "Primary text (7:1 on every surface)"),
    TK(text2,     "Secondary text (4.5:1)"),
    TK(text3,     "Meta text only (4.5:1)"),
    TK(focus,     "Focus edge (3:1 on the ground)"),
    TK(success,   "Success"),
    TK(warning,   "Warning"),
    TK(danger,    "Destructive actions and errors (4.5:1)"),
    TK(on_danger, "Text on danger"),
    TK(shadow,    "Shadow ink (Astro sets the strength)"),
    TK(scrim,     "Dims the screen behind dialogs and sheets"),
    TK(glyph_bg,  "Button-glyph discs in hints"),
    TK(glyph_fg,  "Glyphs on those discs"),
    TK(lamp,      "Glow of the lamp above the screen"),
};
#define NTOK ((int)(sizeof TOKENS / sizeof TOKENS[0]))

static const char *MODE_KEYS[AS_MODE_COUNT] = { "Dusk", "Daylight", "Ink", "OLED" };
static const char *MODE_ABOUT[AS_MODE_COUNT] = {
    "The default: for dim rooms and handheld play.",
    "Light: for bright places.",
    "True black ground with Dusk's warm surfaces.",
    "Pure black with neutral greys, for OLED Vitas. A palette may leave this table out and use Astro's.",
};

static AsColor *tok(AsModeColors *m, int i) { return (AsColor *)((char *)m + TOKENS[i].off); }
static const AsColor *ctok(const AsModeColors *m, int i) { return (const AsColor *)((const char *)m + TOKENS[i].off); }

/* ------------------------------------------------------------------ parse */
typedef struct { char *err; int len; int line; } Ctx;

static bool fail(Ctx *c, const char *fmt, const char *a, const char *b) {
    char msg[160];
    snprintf(msg, sizeof msg, fmt, a, b);
    if (c->err && c->len > 0) {
        if (c->line > 0) snprintf(c->err, c->len, "line %d: %s", c->line, msg);
        else snprintf(c->err, c->len, "%s", msg);
    }
    return false;
}

static int hexv(char ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    ch = (char)tolower((unsigned char)ch);
    return ch >= 'a' && ch <= 'f' ? ch - 'a' + 10 : -1;
}

/* "#RRGGBB" or "#RRGGBBAA", nothing else */
static bool parse_color(const char *s, AsColor *out) {
    if (*s++ != '#') return false;
    int n = 0, v[8];
    while (n < 8 && hexv(s[n]) >= 0) { v[n] = hexv(s[n]); n++; }
    if ((n != 6 && n != 8) || s[n]) return false;
    out->r = (uint8_t)(v[0] * 16 + v[1]);
    out->g = (uint8_t)(v[2] * 16 + v[3]);
    out->b = (uint8_t)(v[4] * 16 + v[5]);
    out->a = n == 8 ? (uint8_t)(v[6] * 16 + v[7]) : 255;
    return true;
}

/* Trim spaces and surrounding backticks in place. */
static char *clean(char *s) {
    while (*s == ' ' || *s == '\t' || *s == '`') s++;
    char *e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '`' || e[-1] == '\r')) e--;
    *e = 0;
    return s;
}

/* Split a table row into cells. Returns the cell count. */
static int cells(char *row, char **out, int max) {
    int n = 0;
    char *p = row;
    if (*p == '|') p++;
    while (*p && n < max) {
        char *bar = strchr(p, '|');
        if (bar) *bar = 0;
        out[n++] = clean(p);
        if (!bar) break;
        p = bar + 1;
    }
    if (n && !*out[n - 1]) n--;   /* trailing bar */
    return n;
}

static bool is_divider(char **c, int n) {
    for (int i = 0; i < n; i++)
        for (const char *s = c[i]; *s; s++)
            if (*s != '-' && *s != ':') return false;
    return n > 0;
}

enum { SEC_NONE = -1, SEC_ACCENTS = AS_MODE_COUNT };

bool as_palette_parse(const char *md, AsPalette *out, char *err, int err_len) {
    Ctx c = { err, err_len, 0 };
    if (err && err_len) err[0] = 0;
    AsPalette p;
    memset(&p, 0, sizeof p);
    bool seen[AS_MODE_COUNT][NTOK];
    memset(seen, 0, sizeof seen);
    int sec = SEC_NONE;
    bool accent_header = true;

    const char *s = md;
    char line[512];
    while (*s) {
        const char *nl = strchr(s, '\n');
        size_t n = nl ? (size_t)(nl - s) : strlen(s);
        c.line++;
        if (n >= sizeof line) return fail(&c, "line is too long", "", "");
        memcpy(line, s, n);
        line[n] = 0;
        s += n + (nl ? 1 : 0);
        char *l = clean(line);

        if (l[0] == '#' && l[1] == ' ') {                    /* # Palette name */
            snprintf(p.name, sizeof p.name, "%s", clean(l + 2));
            continue;
        }
        if (l[0] == '#' && l[1] == '#' && l[2] == ' ') {     /* ## Section */
            char *h = clean(l + 3);
            sec = SEC_NONE;
            for (int m = 0; m < AS_MODE_COUNT; m++)
                if (!strcasecmp(h, MODE_KEYS[m])) sec = m;
            if (!strcasecmp(h, "Accents")) { sec = SEC_ACCENTS; accent_header = true; }
            continue;
        }
        if (l[0] != '|' || sec == SEC_NONE) continue;         /* prose: ignored */

        char *cl[8];
        int nc = cells(l, cl, 8);
        if (is_divider(cl, nc)) continue;

        if (sec == SEC_ACCENTS) {
            if (accent_header) { accent_header = false; continue; }
            if (nc < 5) return fail(&c, "an accent needs a name and four colours", "", "");
            if (p.accents == AS_ACCENT_MAX) return fail(&c, "too many accents (the most is 8)", "", "");
            AsAccentColors *a = &p.accent[p.accents];
            if (!*cl[0]) return fail(&c, "accent has no name", "", "");
            snprintf(a->name, sizeof a->name, "%s", cl[0]);
            AsColor *dst[4] = { &a->dark, &a->on_dark, &a->light, &a->on_light };
            for (int i = 0; i < 4; i++)
                if (!parse_color(cl[1 + i], dst[i]))
                    return fail(&c, "'%s' is not a colour (use #RRGGBB) for accent %s", cl[1 + i], cl[0]);
            p.accents++;
            continue;
        }

        /* mode table: | token | colour | ... */
        if (nc < 2) continue;
        if (cl[1][0] != '#') {
            if (!strcasecmp(cl[0], "token")) continue;        /* header row */
            return fail(&c, "'%s' is not a colour. A Astro theme holds colour only (%s)", cl[1], cl[0]);
        }
        int t = -1;
        for (int i = 0; i < NTOK; i++)
            if (!strcmp(cl[0], TOKENS[i].name)) t = i;
        if (t < 0) return fail(&c, "unknown token '%s' in %s", cl[0], MODE_KEYS[sec]);
        if (!parse_color(cl[1], tok(&p.mode[sec], t)))
            return fail(&c, "'%s' is not a colour (use #RRGGBB or #RRGGBBAA)", cl[1], "");
        seen[sec][t] = true;
    }

    c.line = 0;
    for (int m = 0; m < AS_MODE_COUNT; m++) {
        int have = 0;
        for (int i = 0; i < NTOK; i++) have += seen[m][i];
        /* OLED came later: palettes written before it fall back to Astro's (it is neutral) */
        if (!have && m == AS_MODE_OLED) { p.mode[m] = DEFAULT.mode[m]; continue; }
        if (!have) return fail(&c, "no %s table: add a '## %s' section", MODE_KEYS[m], MODE_KEYS[m]);
        for (int i = 0; i < NTOK; i++)
            if (!seen[m][i]) return fail(&c, "%s is missing '%s'", MODE_KEYS[m], TOKENS[i].name);
    }
    if (!p.accents) return fail(&c, "no accents: add an Accents table", "", "");
    if (!p.name[0]) snprintf(p.name, sizeof p.name, "Untitled");
    *out = p;
    return true;
}

bool as_palette_load(const char *path, AsPalette *out, char *err, int err_len) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        if (err && err_len) snprintf(err, err_len, "can't open %s", path);
        return false;
    }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n < 0 || n > 256 * 1024) {
        fclose(f);
        if (err && err_len) snprintf(err, err_len, "%s is not a palette file", path);
        return false;
    }
    char *buf = malloc((size_t)n + 1);
    if (!buf) { fclose(f); return false; }
    size_t got = fread(buf, 1, (size_t)n, f);
    fclose(f);
    buf[got] = 0;
    bool ok = as_palette_parse(buf, out, err, err_len);
    free(buf);
    return ok;
}

/* ------------------------------------------------------------------ format */
typedef struct { char *buf; int len, at; } Out;

static void put(Out *o, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void put(Out *o, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int room = o->at < o->len ? o->len - o->at : 0;
    int n = vsnprintf(room ? o->buf + o->at : NULL, (size_t)room, fmt, ap);
    va_end(ap);
    if (n > 0) o->at += n;
}

static void put_color(Out *o, AsColor c) {
    if (c.a == 255) put(o, "#%02X%02X%02X", c.r, c.g, c.b);
    else put(o, "#%02X%02X%02X%02X", c.r, c.g, c.b, c.a);
}

int as_palette_format(const AsPalette *p, char *buf, int len) {
    Out o = { buf, len, 0 };
    if (buf && len) buf[0] = 0;
    put(&o, "# %s\n\n", p->name);
    put(&o, "A Astro palette. A theme is colour only: spacing, sizes, type and motion are fixed by\n"
            "Astro and nothing in this file can change them.\n\n"
            "Colours are `#RRGGBB`, or `#RRGGBBAA` for tokens drawn see-through. Every mode needs\n"
            "every token. Check this file with `astro_theme check <file>`: it must pass the contrast\n"
            "rules noted beside each token.\n");
    for (int m = 0; m < AS_MODE_COUNT; m++) {
        put(&o, "\n## %s\n\n%s\n\n", MODE_KEYS[m], MODE_ABOUT[m]);
        put(&o, "| Token | Colour | Used for |\n|---|---|---|\n");
        for (int i = 0; i < NTOK; i++) {
            put(&o, "| `%s` | ", TOKENS[i].name);
            put_color(&o, *ctok(&p->mode[m], i));
            put(&o, " | %s |\n", TOKENS[i].role);
        }
    }
    put(&o, "\n## Accents\n\n"
            "One accent per app; the first is the default. Dark is used in Dusk and Ink, light in\n"
            "Daylight. The \"on\" colours are text drawn on the accent (4.5:1).\n\n");
    put(&o, "| Accent | Dark | On dark | Light | On light |\n|---|---|---|---|---|\n");
    for (int i = 0; i < p->accents; i++) {
        const AsAccentColors *a = &p->accent[i];
        put(&o, "| %s | ", a->name);
        put_color(&o, a->dark); put(&o, " | ");
        put_color(&o, a->on_dark); put(&o, " | ");
        put_color(&o, a->light); put(&o, " | ");
        put_color(&o, a->on_light); put(&o, " |\n");
    }
    return o.at;
}
