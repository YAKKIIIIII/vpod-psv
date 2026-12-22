#!/usr/bin/env python3
"""Writes sce_sys/icon0.png (128x128, 8-bit palette PNG as the Vita shell requires).
The Astro mark: a raised iris keycap on a plum-ink ground, lit from above. Standard library only."""
import struct, zlib, sys, math

W = H = 128
BG_TOP, BG_BOT = (40, 32, 48), (18, 16, 22)
KEY_TOP, KEY_BOT = (196, 189, 255), (150, 141, 240)
SHADOW = (10, 8, 14)

def mix(a, b, t): return tuple(int(round(x + (y - x) * t)) for x, y in zip(a, b))

def rrect_cov(x, y, x0, y0, x1, y1, r):
    cov = 0
    for sx in (0.25, 0.75):
        for sy in (0.25, 0.75):
            px, py = x + sx, y + sy
            cx = min(max(px, x0 + r), x1 - r); cy = min(max(py, y0 + r), y1 - r)
            if x0 <= px <= x1 and y0 <= py <= y1 and (px - cx) ** 2 + (py - cy) ** 2 <= r * r: cov += 1
    return cov / 4

rgb = []
for y in range(H):
    for x in range(W):
        c = mix(BG_TOP, BG_BOT, y / (H - 1))
        # soft shadow under the keycap
        d = rrect_cov(x, y, 30, 40, 98, 106, 22)
        c = mix(c, SHADOW, d * 0.55)
        k = rrect_cov(x, y, 30, 30, 98, 98, 22)
        if k:
            kc = mix(KEY_TOP, KEY_BOT, (y - 30) / 68)
            if y < 33: kc = mix(kc, (255, 255, 255), 0.35)
            c = mix(c, kc, k)
        rgb.append(c)

# quantize to <=256 colours by rounding, then index
pal, idx, lut = [], [], {}
for c in rgb:
    q = tuple((v // 4) * 4 for v in c)
    if q not in lut:
        lut[q] = len(pal); pal.append(q)
    idx.append(lut[q])
assert len(pal) <= 256, len(pal)

def chunk(t, d): return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
raw = b"".join(b"\x00" + bytes(idx[y * W:(y + 1) * W]) for y in range(H))
png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", W, H, 8, 3, 0, 0, 0))
png += chunk(b"PLTE", b"".join(bytes(c) for c in pal)) + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")
out = sys.argv[1] if len(sys.argv) > 1 else "sce_sys/icon0.png"
open(out, "wb").write(png)
print("wrote", out, len(pal), "colours")
