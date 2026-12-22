#!/usr/bin/env python3
"""Build the Vpod visual identity assets for the PS Vita package.

Outputs (relative to the Mixtape source directory):
  assets/ui/vpod_wallpaper.png               960x544 in-app pastel wallpaper
  sce_sys/icon0.png                          128x128 classic iPod app icon
  sce_sys/livearea/contents/bg.png           840x500 LiveArea background
  sce_sys/livearea/contents/startup.png      280x158 launch gate splash

Run with Pillow + numpy (the workspace's bundled Python has both):
  python tools/make_vpod_branding.py
"""
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont, ImageOps

ROOT = Path(__file__).resolve().parents[1]
FONTS = ROOT.parent / "astro" / "assets" / "fonts"
UI_OUT = ROOT / "assets" / "ui"
SYS_OUT = ROOT / "sce_sys"
LIVE_OUT = SYS_OUT / "livearea" / "contents"


def gradient(size, c0, c1, diagonal=True):
    """A smooth two-colour RGB gradient as an RGBA image."""
    w, h = size
    yy, xx = np.mgrid[0:h, 0:w]
    t = (xx / max(1, w - 1) + yy / max(1, h - 1)) / 2 if diagonal else yy / max(1, h - 1)
    a = np.array(c0, dtype=float)
    b = np.array(c1, dtype=float)
    arr = a * (1 - t[..., None]) + b * t[..., None]
    return Image.fromarray(np.clip(arr, 0, 255).astype("uint8"), "RGB").convert("RGBA")


def rounded_mask(size, radius, xy=(0, 0)):
    w, h = size
    m = Image.new("L", (w, h), 0)
    x, y = xy
    ImageDraw.Draw(m).rounded_rectangle((x, y, x + w - 1, y + h - 1), radius=radius, fill=255)
    return m


def fit_font(name, px):
    return ImageFont.truetype(str(FONTS / name), px)


def mixed_width(text, px, bold=False):
    """Width of mixed Figtree (Latin) + Noto (CJK) text."""
    latin = fit_font("Figtree-600.ttf" if bold else "Figtree-500.ttf", px)
    cjk = fit_font("NotoSansCJK-Bold.otf" if bold else "NotoSansCJK-Regular.otf", px)
    return sum((latin if ord(ch) < 128 else cjk).getlength(ch) for ch in text)


def draw_mixed(draw, x, baseline, text, px, fill, bold=False):
    """Draw text with Figtree for Latin and Noto for CJK, sharing a baseline."""
    latin = fit_font("Figtree-600.ttf" if bold else "Figtree-500.ttf", px)
    cjk = fit_font("NotoSansCJK-Bold.otf" if bold else "NotoSansCJK-Regular.otf", px)
    cur = x
    for ch in text:
        f = latin if ord(ch) < 128 else cjk
        draw.text((cur, baseline), ch, font=f, fill=fill, anchor="ls")
        cur += f.getlength(ch)
    return cur


def palette_rgb(img):
    """Vita LiveArea screens require 8-bit indexed PNGs (color type 3)."""
    return img.convert("RGB").quantize(
        colors=256, method=Image.Quantize.FASTOCTREE, dither=Image.Dither.FLOYDSTEINBERG
    )


def palette_rgba(img):
    """Index an image with rounded transparency, keeping index 255 transparent.

    Pillow's RGBA Fast Octree path does not dither; quantize the RGB channels
    first and turn pixels outside the rounded mask into one transparent index.
    """
    rgb = img.convert("RGB")
    q = rgb.quantize(colors=255, method=Image.Quantize.FASTOCTREE, dither=Image.Dither.FLOYDSTEINBERG)
    pal = list(q.getpalette() or [])
    pal = pal[:255 * 3] + [0] * (255 * 3 - len(pal[:255 * 3])) + [0, 0, 0]
    q.putpalette(pal)
    src = img.convert("RGBA").load()
    dst = q.load()
    for y in range(q.height):
        for x in range(q.width):
            if src[x, y][3] < 128:
                dst[x, y] = 255
    q.info["transparency"] = 255
    return q


# --------------------------------------------------------------------------- app icon
def make_icon_canvas():
    """512x512 classic white iPod with click wheel on an Apple-blue tile."""
    S = 4
    W = 128 * S
    bg = gradient((W, W), (92, 205, 255), (8, 112, 235))
    bloom = Image.new("RGBA", (W, W), (0, 0, 0, 0))
    d = ImageDraw.Draw(bloom)
    d.ellipse((-120, -140, 330, 300), fill=(255, 255, 255, 95))
    d.ellipse((300, 300, 650, 620), fill=(150, 120, 255, 70))
    canvas = Image.alpha_composite(bg, bloom.filter(ImageFilter.GaussianBlur(70)))
    gloss = Image.new("RGBA", (W, W), (0, 0, 0, 0))
    dg = ImageDraw.Draw(gloss)
    dg.polygon([(0, 0), (W * 0.62, 0), (W * 0.28, W), (0, W)], fill=(255, 255, 255, 28))
    dg.polygon([(W * 0.58, 0), (W * 0.70, 0), (W * 0.36, W), (W * 0.24, W)], fill=(255, 255, 255, 18))
    canvas = Image.alpha_composite(canvas, gloss.filter(ImageFilter.GaussianBlur(12)))

    shadow = Image.new("RGBA", (W, W), (0, 0, 0, 0))
    ImageDraw.Draw(shadow).rounded_rectangle((148, 58, 378, 486), radius=58, fill=(2, 44, 110, 95))
    canvas = Image.alpha_composite(canvas, shadow.filter(ImageFilter.GaussianBlur(26)))

    bw, bh = 230, 428
    bmask = Image.new("L", (bw, bh), 0)
    ImageDraw.Draw(bmask).rounded_rectangle((0, 0, bw - 1, bh - 1), radius=58, fill=255)
    body = gradient((bw, bh), (255, 255, 255), (222, 229, 241), diagonal=False)
    hi = Image.new("RGBA", (bw, bh), (255, 255, 255, 0))
    ImageDraw.Draw(hi).ellipse((10, -70, 260, 150), fill=(255, 255, 255, 70))
    body = Image.alpha_composite(body, hi.filter(ImageFilter.GaussianBlur(32)))
    canvas.paste(body, (136, 40), bmask)

    border = Image.new("RGBA", (W, W), (0, 0, 0, 0))
    ImageDraw.Draw(border).rounded_rectangle((136, 40, 365, 467), radius=58, outline=(172, 192, 219, 180), width=2)
    canvas = Image.alpha_composite(canvas, border)

    # Dark "now playing" screen.
    sx, sy, sw, sh = 160, 70, 182, 140
    smask = Image.new("L", (sw, sh), 0)
    ImageDraw.Draw(smask).rounded_rectangle((0, 0, sw - 1, sh - 1), radius=16, fill=255)
    screen = gradient((sw, sh), (20, 44, 82), (4, 14, 34))
    shl = Image.new("RGBA", (sw, sh), (0, 0, 0, 0))
    ImageDraw.Draw(shl).ellipse((10, -55, sw + 20, 70), fill=(150, 220, 255, 50))
    screen = Image.alpha_composite(screen, shl.filter(ImageFilter.GaussianBlur(20)))
    canvas.paste(screen, (sx, sy), smask)
    sb = Image.new("RGBA", (W, W), (0, 0, 0, 0))
    ImageDraw.Draw(sb).rounded_rectangle((sx, sy, sx + sw - 1, sy + sh - 1), radius=16, outline=(6, 14, 28, 230), width=4)
    canvas = Image.alpha_composite(canvas, sb)

    # Cover tile with a little music note.
    tile = gradient((54, 54), (110, 220, 255), (130, 110, 255))
    tm = Image.new("L", (54, 54), 0)
    ImageDraw.Draw(tm).rounded_rectangle((0, 0, 53, 53), radius=10, fill=255)
    canvas.paste(tile, (sx + 14, sy + 15), tm)
    nd = ImageDraw.Draw(canvas)
    nd.ellipse((sx + 24, sy + 46, sx + 38, sy + 57), fill=(255, 255, 255, 240))
    nd.ellipse((sx + 45, sy + 37, sx + 59, sy + 48), fill=(255, 255, 255, 240))
    nd.line([(sx + 36, sy + 50), (sx + 36, sy + 25)], fill=(255, 255, 255, 240), width=4)
    nd.line([(sx + 57, sy + 42), (sx + 57, sy + 22), (sx + 36, sy + 25)], fill=(255, 255, 255, 240), width=4)
    nd.rounded_rectangle((sx + 83, sy + 22, sx + 166, sy + 31), radius=4, fill=(235, 245, 255, 235))
    nd.rounded_rectangle((sx + 83, sy + 42, sx + 139, sy + 49), radius=3, fill=(150, 185, 230, 225))
    nd.rounded_rectangle((sx + 83, sy + 57, sx + 152, sy + 64), radius=3, fill=(98, 132, 180, 210))
    nd.rounded_rectangle((sx + 14, sy + 111, sx + 144, sy + 116), radius=3, fill=(54, 87, 130, 190))
    nd.rounded_rectangle((sx + 14, sy + 111, sx + 70, sy + 116), radius=3, fill=(110, 205, 255, 255))

    # Click wheel.
    cx, cy, rr = 250, 321, 98
    wd = ImageDraw.Draw(canvas)
    wd.ellipse((cx - rr - 4, cy - rr - 4, cx + rr + 4, cy + rr + 4), fill=(178, 190, 208, 220))
    wd.ellipse((cx - rr, cy - rr, cx + rr, cy + rr), fill=(241, 244, 249, 255))
    wd.ellipse((cx - rr + 5, cy - rr + 5, cx + rr - 5, cy + rr - 5), outline=(206, 214, 225, 255), width=3)
    cr = 38
    wd.ellipse((cx - cr, cy - cr, cx + cr, cy + cr), fill=(255, 255, 255, 255), outline=(184, 195, 211, 255), width=3)
    fmenu = fit_font("Figtree-700.ttf", 22)
    bb = wd.textbbox((0, 0), "MENU", font=fmenu)
    wd.text((cx - (bb[2] - bb[0]) / 2, cy - rr + 18), "MENU", font=fmenu, fill=(95, 106, 122, 255))
    px0, py0 = cx - 9, cy + rr - 36
    wd.polygon([(px0, py0), (px0, py0 + 24), (px0 + 17, py0 + 12)], fill=(105, 116, 131, 255))
    wd.rectangle((px0 + 24, py0, px0 + 30, py0 + 24), fill=(105, 116, 131, 255))
    wd.rectangle((px0 + 35, py0, px0 + 41, py0 + 24), fill=(105, 116, 131, 255))
    wd.polygon([(cx - rr + 15, cy - 8), (cx - rr + 15, cy + 8), (cx - rr + 29, cy)], fill=(115, 126, 141, 255))
    wd.polygon([(cx + rr - 15, cy - 8), (cx + rr - 15, cy + 8), (cx + rr - 29, cy)], fill=(115, 126, 141, 255))

    # Rounded-square icon mask with transparent corners.
    alpha = Image.new("L", (W, W), 0)
    ImageDraw.Draw(alpha).rounded_rectangle((0, 0, W - 1, W - 1), radius=110, fill=255)
    canvas.putalpha(alpha)
    return canvas


# ----------------------------------------------------------------------- wallpaper
def make_wallpaper():
    """High-key pastel Apple-like mesh gradient with soft glass ribbons."""
    W, H = 960, 544
    yy = np.linspace(0, 1, H)[:, None, None]
    xx = np.linspace(0, 1, W)[None, :, None]
    top = np.array([247, 251, 255.0])
    bot = np.array([237, 242, 255.0])
    base = top * (1 - yy) + bot * yy
    base = base * (1 - 0.3 * yy * xx) + np.array([255, 234, 244.0]) * 0.3 * yy * xx
    img = Image.fromarray(np.clip(base, 0, 255).astype("uint8"), "RGB").convert("RGBA")

    blobs = [
        (20, 20, 530, 330, (70, 172, 255), 0.54),
        (930, -10, 440, 300, (150, 129, 255), 0.52),
        (980, 330, 400, 360, (255, 128, 178), 0.42),
        (70, 560, 480, 300, (60, 205, 255), 0.40),
        (500, 600, 420, 240, (255, 196, 122), 0.34),
        (390, 230, 430, 330, (255, 255, 255), 0.50),
    ]
    lay = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    for cx, cy, rx, ry, c, a in blobs:
        t = Image.new("RGBA", (W, H), (0, 0, 0, 0))
        ImageDraw.Draw(t).ellipse((cx - rx, cy - ry, cx + rx, cy + ry), fill=c + (int(a * 255),))
        lay = Image.alpha_composite(lay, t.filter(ImageFilter.GaussianBlur(105)))
    img = Image.alpha_composite(img, lay)
    arr = np.array(img.convert("RGB"), dtype=np.float32)
    X, Y = np.meshgrid(np.linspace(0, 1, W), np.linspace(0, 1, H))

    def ribbon(yc, thick, color, opacity, soft):
        nonlocal arr
        d = np.abs(Y - yc)
        a = np.clip((thick - d) / soft, 0, 1)
        a = a * a * (3 - 2 * a) * opacity
        for i in range(3):
            arr[:, :, i] = arr[:, :, i] * (1 - a) + color[i] * a

    # Broad blue-lilac ribbon across the middle, a bright glass highlight on top,
    # and a pink-violet ribbon rolling in from the bottom-right.
    ribbon(0.74 - 0.20 * X + 0.06 * np.sin(X * 6.3 + 0.7), 0.105, (121, 157, 255), 0.17, 0.045)
    ribbon(0.705 - 0.20 * X + 0.06 * np.sin(X * 6.3 + 0.7), 0.022, (255, 255, 255), 0.30, 0.02)
    ribbon(0.96 - 0.30 * X * X + 0.035 * np.sin(X * 8.0 + 2.1), 0.085, (255, 137, 203), 0.16, 0.045)
    ribbon(0.948 - 0.30 * X * X + 0.035 * np.sin(X * 8.0 + 2.1), 0.014, (255, 255, 255), 0.25, 0.015)

    img = Image.fromarray(np.clip(arr, 0, 255).astype("uint8"), "RGB").convert("RGBA")
    img = Image.alpha_composite(img, Image.new("RGBA", (W, H), (255, 255, 255, 70)))
    return img.convert("RGB")


# ---------------------------------------------------------------- LiveArea + startup
def make_livearea(wallpaper, icon_hi):
    W, H = 840, 500
    bg = ImageOps.fit(wallpaper, (W, H), method=Image.Resampling.LANCZOS, centering=(0.5, 0.5)).convert("RGBA")
    d = ImageDraw.Draw(bg)
    d.text((52, 56), "Vpod", font=fit_font("Figtree-800.ttf", 144), fill=(17, 30, 53, 255))
    d.text((60, 254), "音乐，回到最简单的方式。", font=fit_font("NotoSansCJK-Bold.otf", 27), fill=(34, 52, 78, 255))

    features = "网易云音乐  ·  本地音乐  ·  Cover Flow"
    tw = mixed_width(features, 19, False)
    px, py, pw, ph = 54, 325, int(tw) + 46, 42
    layer = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    ImageDraw.Draw(layer).rounded_rectangle((px, py, px + pw, py + ph), radius=21,
                                             fill=(255, 255, 255, 110), outline=(255, 255, 255, 190), width=2)
    bg = Image.alpha_composite(bg, layer)
    d = ImageDraw.Draw(bg)
    draw_mixed(d, px + 23, py + 29, features, 19, (24, 42, 70, 255))
    draw_mixed(d, 60, 462, "PS Vita 原生音乐播放器  ·  Mixtape 0.9.2 底座", 18, (57, 79, 108, 230))

    iconbig = icon_hi.resize((236, 236), Image.Resampling.LANCZOS)
    ix, iy = 572, 132
    sh = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    ImageDraw.Draw(sh).rounded_rectangle((ix + 19, iy + 26, ix + 236 - 5, iy + 236 + 22), radius=52, fill=(29, 62, 122, 85))
    bg = Image.alpha_composite(bg, sh.filter(ImageFilter.GaussianBlur(18)))
    halo = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    ImageDraw.Draw(halo).ellipse((ix - 55, iy - 25, ix + 236 + 55, iy + 236 + 55), fill=(190, 225, 255, 60))
    bg = Image.alpha_composite(bg, halo.filter(ImageFilter.GaussianBlur(48)))
    bg.alpha_composite(iconbig, (ix, iy))
    return bg.convert("RGB")


def make_startup(wallpaper, icon_hi):
    W, H = 280, 158
    bg = ImageOps.fit(wallpaper, (W, H), method=Image.Resampling.LANCZOS, centering=(0.5, 0.5)).convert("RGBA")
    bg = Image.alpha_composite(bg, Image.new("RGBA", (W, H), (255, 255, 255, 40)))
    icon = icon_hi.resize((92, 92), Image.Resampling.LANCZOS)
    sh = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    ImageDraw.Draw(sh).rounded_rectangle((14 + 5, 31 + 8, 14 + 92 + 5, 31 + 92 + 8), radius=22, fill=(23, 56, 112, 70))
    bg = Image.alpha_composite(bg, sh.filter(ImageFilter.GaussianBlur(7)))
    bg.alpha_composite(icon, (14, 31))
    d = ImageDraw.Draw(bg)
    d.text((119, 20), "Vpod", font=fit_font("Figtree-700.ttf", 52), fill=(17, 30, 53, 255))
    d.text((123, 90), "音乐，一触即播。", font=fit_font("NotoSansCJK-Bold.otf", 16), fill=(44, 64, 92, 245))
    d.text((123, 118), "for PS Vita", font=fit_font("Figtree-600.ttf", 13), fill=(74, 96, 126, 230))
    m = Image.new("L", (W, H), 0)
    ImageDraw.Draw(m).rounded_rectangle((0, 0, W - 1, H - 1), radius=22, fill=255)
    bg.putalpha(m)
    return bg


def main():
    UI_OUT.mkdir(parents=True, exist_ok=True)
    LIVE_OUT.mkdir(parents=True, exist_ok=True)

    wallpaper = make_wallpaper()
    wallpaper.save(UI_OUT / "vpod_wallpaper.png", optimize=True)

    icon_hi = make_icon_canvas()
    icon = icon_hi.resize((128, 128), Image.Resampling.LANCZOS)
    palette_rgba(icon).save(SYS_OUT / "icon0.png", optimize=True)

    palette_rgb(make_livearea(wallpaper, icon_hi)).save(LIVE_OUT / "bg.png", optimize=True)
    palette_rgba(make_startup(wallpaper, icon_hi)).save(LIVE_OUT / "startup.png", optimize=True)

    for p in [UI_OUT / "vpod_wallpaper.png", SYS_OUT / "icon0.png", LIVE_OUT / "bg.png", LIVE_OUT / "startup.png"]:
        print(p.relative_to(ROOT), p.stat().st_size)


if __name__ == "__main__":
    main()
