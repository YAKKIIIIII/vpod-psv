#!/usr/bin/env python3
"""Draws the quick-menu icons (white glyphs with a soft shadow, like the system's own Music row)
as PNGs next to this script. No dependencies: shapes are rasterized here with 4x4 supersampling.

    python3 make_icons.py
"""
import math, os, struct, zlib

SS = 4  # supersampling per axis


def png(path, w, h, rgba):
    raw = b''.join(b'\0' + bytes(rgba[y * w * 4:(y + 1) * w * 4]) for y in range(h))
    def chunk(t, d): return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    data = b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6, 0, 0, 0))
    data += chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b'')
    open(path, 'wb').write(data)


def inside_poly(x, y, pts):
    c = False
    j = len(pts) - 1
    for i in range(len(pts)):
        xi, yi = pts[i]; xj, yj = pts[j]
        if (yi > y) != (yj > y) and x < (xj - xi) * (y - yi) / (yj - yi) + xi:
            c = not c
        j = i
    return c


def seg_dist(x, y, a, b):
    (ax, ay), (bx, by) = a, b
    dx, dy = bx - ax, by - ay
    t = max(0, min(1, ((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy or 1)))
    return math.hypot(x - ax - t * dx, y - ay - t * dy)


def rounded(pts, r):
    """a polygon with its corners rounded by r (approximated by arcs)"""
    out = []
    n = len(pts)
    for i in range(n):
        p0, p1, p2 = pts[i - 1], pts[i], pts[(i + 1) % n]
        v1 = (p0[0] - p1[0], p0[1] - p1[1]); v2 = (p2[0] - p1[0], p2[1] - p1[1])
        l1, l2 = math.hypot(*v1), math.hypot(*v2)
        v1 = (v1[0] / l1, v1[1] / l1); v2 = (v2[0] / l2, v2[1] / l2)
        ang = math.acos(max(-1, min(1, v1[0] * v2[0] + v1[1] * v2[1])))
        d = min(r / math.tan(ang / 2), l1 / 2, l2 / 2)
        a = (p1[0] + v1[0] * d, p1[1] + v1[1] * d); b = (p1[0] + v2[0] * d, p1[1] + v2[1] * d)
        for k in range(7):  # quadratic bezier a -> p1 -> b
            t = k / 6
            out.append(((1 - t) ** 2 * a[0] + 2 * (1 - t) * t * p1[0] + t * t * b[0],
                        (1 - t) ** 2 * a[1] + 2 * (1 - t) * t * p1[1] + t * t * b[1]))
    return out


def render(w, h, shapes):
    """shapes: ('poly', pts) | ('line', a, b, width) | ('ellipse', cx, cy, rx, ry, angle)"""
    cov = [0.0] * (w * h)
    for y in range(h):
        for x in range(w):
            hit = 0
            for sy in range(SS):
                for sx in range(SS):
                    px, py = x + (sx + 0.5) / SS, y + (sy + 0.5) / SS
                    for s in shapes:
                        if s[0] == 'poly' and inside_poly(px, py, s[1]): break
                        if s[0] == 'line' and seg_dist(px, py, s[1], s[2]) <= s[3] / 2: break
                        if s[0] == 'ellipse':
                            _, cx, cy, rx, ry, a = s
                            dx, dy = px - cx, py - cy
                            u = dx * math.cos(a) + dy * math.sin(a); v = -dx * math.sin(a) + dy * math.cos(a)
                            if (u / rx) ** 2 + (v / ry) ** 2 <= 1: break
                    else:
                        continue
                    hit += 1
            cov[y * w + x] = hit / (SS * SS)
    return cov


def icon(name, w, h, shapes):
    glyph = render(w, h, shapes)
    rgba = bytearray(w * h * 4)
    for y in range(h):
        for x in range(w):
            g = glyph[y * w + x]
            sx, sy = x - 1, y - 2  # shadow: the glyph moved down 2, right 1
            s = glyph[sy * w + sx] * 0.45 if 0 <= sx < w and 0 <= sy < h else 0
            a = g + s * (1 - g)
            c = int(round(255 * g / a)) if a else 0
            rgba[(y * w + x) * 4:(y * w + x) * 4 + 4] = bytes((c, c, c, int(round(a * 255))))
    png(os.path.join(os.path.dirname(os.path.abspath(__file__)), name + '.png'), w, h, rgba)
    print('wrote', name + '.png')


W, H = 56, 40   # button icons
cy = 19
tri = lambda x0, x1, hh: rounded([(x0, cy - hh), (x1, cy), (x0, cy + hh)], 1.6)
icon('play', W, H, [('poly', tri(20, 38, 11))])
icon('pause', W, H, [('poly', rounded([(18, 8), (25, 8), (25, 30), (18, 30)], 1.5)),
                     ('poly', rounded([(31, 8), (38, 8), (38, 30), (31, 30)], 1.5))])
icon('next', W, H, [('poly', tri(13, 27, 10)), ('poly', tri(27, 41, 10)),
                    ('poly', rounded([(41, 9), (45, 9), (45, 29), (41, 29)], 1))])
icon('prev', W, H, [('poly', [(56 - x, y) for x, y in tri(13, 27, 10)]), ('poly', [(56 - x, y) for x, y in tri(27, 41, 10)]),
                    ('poly', rounded([(11, 9), (15, 9), (15, 29), (11, 29)], 1))])
# Mixtape's mark (as on its LiveArea art): a play triangle between sound-wave bars that shorten outward
bar = lambda x, hh: ('line', (x, 24 - hh), (x, 24 + hh), 3.2)
icon('mixtape', 48, 48, [('poly', rounded([(18.5, 13), (31, 24), (18.5, 35)], 1.4)),
                         bar(13.5, 10), bar(8.5, 6.5), bar(3.5, 3.5), bar(35.5, 10), bar(40.5, 6.5), bar(45, 3.5)])
