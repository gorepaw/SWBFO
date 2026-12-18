"""Draws tools/roster/roster.ico: the Roster Editor's sigil (a hexagon, three
soldiers in a rank, a gold stylus over them), in the Data Pond's style.

  python -I tools/roster/make_roster_icon.py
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

    def rank(d):
        # three figures, the middle one in front and taller
        for x, top, scale, a in ((c - 170, c - 120, 0.8, 170), (c + 170, c - 120, 0.8, 170), (c, c - 190, 1.0, 255)):
            col = CYAN[:3] + (a,)
            r = 62 * scale
            d.ellipse([x - r, top - r, x + r, top + r], fill=col)
            w, h = 110 * scale, 260 * scale
            d.rounded_rectangle([x - w, top + r + 18, x + w, top + r + 18 + h], radius=int(60 * scale), fill=col)

    def stylus(d):
        # a gold stylus, tip down to the right
        x0, y0, x1, y1 = c + 60, c + 330, c + 300, c - 20
        d.line([(x0, y0), (x1, y1)], fill=GOLD, width=46)
        d.polygon([(x0 - 30, y0 - 18), (x0 + 18, y0 + 14), (x0 - 40, y0 + 60)], fill=GOLD)

    for fn, blur in ((frame, 28), (rank, 18), (stylus, 26)):
        glow, sharp = glowing(fn, blur)
        img.alpha_composite(glow)
        img.alpha_composite(sharp)
    out = os.path.join(HERE, "roster.ico")
    img.save(out, sizes=[(s, s) for s in (16, 24, 32, 48, 64, 128, 256)])
    print("wrote", out)


if __name__ == "__main__":
    main()
