"""Rasterise the draw calls recorded by tests/social/social_render.c into frames.

The rectangles, colours, strings, wrapping and scrolling all come out of the shipping panel
code; this script only paints them. Two things it cannot reproduce and does not pretend to:
the game's own font (Arial Bold stands in, sized so its average advance matches the column
counts the panel assumes), and the MyCareer room the panel sits over. Pad glyph tokens are
drawn as (X) and (O).

  python social_render.py <ops.txt> <outdir> [--scale 2] [--every N]

Ops: R x y w h argb | T x y argb text (centred) | L ... (left edge at x) | E ... (right edge at x)
"""
import os
import sys
from PIL import Image, ImageDraw, ImageFont

W, H = 640, 480
TARGET_ADV = 8.6                # px per character at 1x: the game font, measured in game 2026-12-12
FOOT = ("render of the game's own draw calls - the game font and the room behind "
        "the panel are not reproduced")


def argb(h):
    v = int(h, 16)
    return ((v >> 16) & 255, (v >> 8) & 255, v & 255, (v >> 24) & 255)


def pick_font(scale):
    sample = "The quick brown fox jumps over the lazy dog 0123456789"
    want = TARGET_ADV * scale
    for path in (r"C:\Windows\Fonts\arialbd.ttf", r"C:\Windows\Fonts\arial.ttf"):
        if not os.path.exists(path):
            continue
        best, bestd = None, 1e9
        for size in range(6, 80):
            f = ImageFont.truetype(path, size)
            d = abs(f.getlength(sample) / len(sample) - want)
            if d < bestd:
                best, bestd = f, d
        return best
    return ImageFont.load_default()


def frames(path):
    cur = None
    with open(path, encoding="utf-8", errors="replace") as fh:
        for ln in fh:
            ln = ln.rstrip("\r\n")
            if ln.startswith("FRAME "):
                p = ln.split(None, 3)
                cur = [int(p[1]), float(p[2]), p[3] if len(p) > 3 else "", []]
            elif ln == "END":
                if cur:
                    yield cur
                cur = None
            elif cur is not None and ln:
                cur[3].append(ln)


def glyphs(s):
    return (s.replace("|CROSS|", "(X)").replace("|CIRCLE|", "(O)")
             .replace("|SQUARE|", "[]").replace("|TRIANGLE|", "/\\"))


def paint(ops, font, foot_font, scale):
    im = Image.new("RGB", (W * scale, H * scale), (30, 32, 40))
    d = ImageDraw.Draw(im, "RGBA")
    for y in range(0, H * scale, 4 * scale):
        d.line([(0, y), (W * scale, y)], fill=(34, 36, 46), width=1)
    anchor = {"T": "mm", "L": "lm", "E": "rm"}
    for ln in ops:
        k, rest = ln[0], ln[2:]
        if k == "R":
            x, y, w, h, c = rest.split(None, 4)
            d.rectangle([float(x) * scale, float(y) * scale,
                         (float(x) + float(w)) * scale, (float(y) + float(h)) * scale], fill=argb(c))
        elif k in anchor:
            p = rest.split(None, 3)
            s = glyphs(p[3]) if len(p) > 3 else ""
            d.text((float(p[0]) * scale, float(p[1]) * scale), s, font=font, fill=argb(p[2]), anchor=anchor[k])
    d.text((W * scale / 2, (H - 12) * scale), FOOT, font=foot_font, fill=(120, 124, 136, 255), anchor="mm")
    return im


def main():
    ops_path, outdir = sys.argv[1], sys.argv[2]
    scale = int(sys.argv[sys.argv.index("--scale") + 1]) if "--scale" in sys.argv else 2
    every = int(sys.argv[sys.argv.index("--every") + 1]) if "--every" in sys.argv else 1
    os.makedirs(outdir, exist_ok=True)
    font = pick_font(scale)
    foot = ImageFont.truetype(r"C:\Windows\Fonts\arial.ttf", max(8, 7 * scale))
    n = 0
    for idx, t, phase, ops in frames(ops_path):
        if idx % every:
            continue
        paint(ops, font, foot, scale).save(os.path.join(outdir, "f%05d.png" % idx))
        n += 1
    print("%d frames -> %s (scale %d)" % (n, outdir, scale))


if __name__ == "__main__":
    main()
