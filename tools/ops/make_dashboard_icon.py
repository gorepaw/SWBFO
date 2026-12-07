"""Draws tools/ops/dashboard.ico: the ops dashboard's hexagon sigil, gold core on dark navy.

  python -I tools/ops/make_dashboard_icon.py
"""
import math
import os

from PIL import Image, ImageDraw, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
S = 1024  # drawn large, then scaled down for each icon size
CYAN = (79, 216, 255, 255)
GOLD = (255, 194, 74, 255)


def hexagon(cx, cy, r):
    return [(cx + r * math.cos(math.radians(a)), cy + r * math.sin(math.radians(a))) for a in range(-90, 270, 60)]


def draw():
    img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    c = S / 2
    # dark rounded tile so the sigil reads on any wallpaper
    d.rounded_rectangle([24, 24, S - 24, S - 24], radius=180, fill=(8, 16, 30, 255), outline=(30, 70, 100, 255), width=10)
    glow = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    g = ImageDraw.Draw(glow)
    outer = hexagon(c, c, 400)
    g.line(outer + [outer[0]], fill=CYAN, width=44, joint="curve")
    glow = glow.filter(ImageFilter.GaussianBlur(28))
    img.alpha_composite(glow)
    d = ImageDraw.Draw(img)
    d.line(outer + [outer[0]], fill=CYAN, width=40, joint="curve")
    inner = hexagon(c, c, 290)
    d.line(inner + [inner[0]], fill=(79, 216, 255, 130), width=14, joint="curve")
    for (x0, y0), (x1, y1) in zip(outer, hexagon(c, c, 250)):  # spokes from each corner inward
        d.line([(x0, y0), (x1, y1)], fill=CYAN, width=34)
    core = [(c, c - 150), (c + 150, c), (c, c + 150), (c - 150, c)]
    halo = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    ImageDraw.Draw(halo).polygon(core, fill=GOLD)
    img.alpha_composite(halo.filter(ImageFilter.GaussianBlur(30)))
    ImageDraw.Draw(img).polygon(core, fill=GOLD)
    return img


def main():
    img = draw()
    out = os.path.join(HERE, "dashboard.ico")
    img.save(out, sizes=[(s, s) for s in (16, 24, 32, 48, 64, 128, 256)])
    print("wrote", out)


if __name__ == "__main__":
    main()
