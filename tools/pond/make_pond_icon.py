"""Draws tools/pond/pond.ico: the Data Pond's sigil (a hexagon, ripples, a gold diamond above them).

  python -I tools/pond/make_pond_icon.py
"""
import math
import os

from PIL import Image, ImageDraw, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
S = 1024
CYAN = (79, 216, 255, 255)
GOLD = (255, 194, 74, 255)


def hexagon(cx, cy, r):
    return [(cx + r * math.cos(math.radians(a)), cy + r * math.sin(math.radians(a))) for a in range(-90, 270, 60)]


def glowing(draw_fn, blur):
    layer = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    draw_fn(ImageDraw.Draw(layer))
    return layer.filter(ImageFilter.GaussianBlur(blur)), layer


def main():
    img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    ImageDraw.Draw(img).rounded_rectangle([24, 24, S - 24, S - 24], radius=180, fill=(8, 16, 30, 255),
                                          outline=(30, 70, 100, 255), width=10)
    c = S / 2
    outer = hexagon(c, c, 400)

    def frame(d):
        d.line(outer + [outer[0]], fill=CYAN, width=40, joint="curve")

    def ripples(d):
        for rx, ry, w, a in ((300, 120, 22, 150), (190, 76, 26, 230), (90, 36, 26, 255)):
            d.ellipse([c - rx, c + 110 - ry, c + rx, c + 110 + ry], outline=CYAN[:3] + (a,), width=w)

    def drop(d):
        d.polygon([(c, c - 300), (c + 120, c - 150), (c, c), (c - 120, c - 150)], fill=GOLD)

    for fn, blur in ((frame, 28), (ripples, 18), (drop, 30)):
        glow, sharp = glowing(fn, blur)
        img.alpha_composite(glow)
        img.alpha_composite(sharp)
    out = os.path.join(HERE, "pond.ico")
    img.save(out, sizes=[(s, s) for s in (16, 24, 32, 48, 64, 128, 256)])
    print("wrote", out)


if __name__ == "__main__":
    main()
