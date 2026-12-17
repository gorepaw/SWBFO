"""Draws launcher/swbfo.ico: the site's mark (web/site/emblem.svg) as a Windows icon.

The game gets the same: game/swbfo.ico (project.godot's windows_native_icon,
the window's and taskbar button's icon; stage.py also writes it into the
staged SWBFO.exe with set_exe_icon.py) and game/icon.png (application/config/icon,
for other platforms and the project manager).

  python -I tools/release/make_icon.py

The mark is the kyber core: a dark hexagon plate, a gold hexagon ring with a
spoke in from each corner, a thin cyan ring inside, and a faceted cyan
crystal glowing at the middle (the ops dashboard's sigil, made the game's).
Its geometry is emblem.svg's 64-unit box, shared with the launcher's
theme::emblem. Pillow has no SVG reader, so the shapes are redrawn here,
large, and scaled down for each size Windows asks for. 16 to 24 px get a
simpler drawing (a heavier ring and crystal, no inner ring or spokes), as
the full one turns to mush there.
"""
import math
import os

from PIL import Image, ImageDraw, ImageFilter

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT = os.path.join(ROOT, "launcher", "swbfo.ico")
GAME_ICO = os.path.join(ROOT, "game", "swbfo.ico")
GAME_PNG = os.path.join(ROOT, "game", "icon.png")

BIG = 1024
PLATE = (6, 11, 22, 255)
PLATE_EDGE = (34, 52, 78, 255)
GOLD_STOPS = [(0.0, (255, 232, 160)), (0.5, (247, 190, 70)), (1.0, (196, 120, 24))]
CYAN = (79, 216, 255)
INNER = (120, 220, 255, 170)
# The crystal's facets, top-left, top-right, bottom-right, bottom-left, and its table.
FACETS = [(220, 250, 255), (120, 226, 255), (24, 120, 170), (60, 176, 226)]
TABLE = (170, 238, 255)


def hexagon(k, r):
    """A pointy-topped hexagon of radius r (64-unit box) at size k px per unit."""
    return [(k * (32 + r * math.cos(math.radians(a))), k * (32 + r * math.sin(math.radians(a))))
            for a in range(-90, 270, 60)]


def gold(size):
    col = Image.new("RGBA", (1, size))
    px = col.load()
    for y in range(size):
        t = y / (size - 1)
        for (t0, c0), (t1, c1) in zip(GOLD_STOPS, GOLD_STOPS[1:]):
            if t0 <= t <= t1:
                f = (t - t0) / (t1 - t0)
                px[0, y] = tuple(round(a + (b - a) * f) for a, b in zip(c0, c1)) + (255,)
                break
    return col.resize((size, size))


def draw(size, simple=False):
    k = size / 64.0
    img = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    fill_gold = gold(size)

    def mask():
        m = Image.new("L", (size, size), 0)
        return m, ImageDraw.Draw(m)

    def paint(m, fill):
        src = fill if isinstance(fill, Image.Image) else Image.new("RGBA", (size, size), fill)
        layer = Image.new("RGBA", (size, size), (0, 0, 0, 0))
        layer.paste(src, (0, 0), m)
        img.alpha_composite(layer)

    def glow(m, rgb, blur, strength):
        g = m.filter(ImageFilter.GaussianBlur(blur * k)).point(lambda v: min(255, int(v * strength)))
        layer = Image.new("RGBA", (size, size), rgb + (255,))
        layer.putalpha(g)
        img.alpha_composite(layer)

    def ring(d, r, width):
        poly = hexagon(k, r)
        d.line(poly + poly[:2], fill=255, width=max(1, round(width * k)), joint="curve")

    # The plate and its edge.
    m, d = mask()
    d.polygon(hexagon(k, 31), fill=255)
    paint(m, PLATE)
    m, d = mask()
    ring(d, 30.5, 0.9)
    paint(m, PLATE_EDGE)

    # The gold ring, glowing.
    m, d = mask()
    ring(d, 24.5 if not simple else 23.5, 2.9 if not simple else 5.5)
    if not simple:
        glow(m, (255, 170, 40), 1.9, 0.9)
    paint(m, fill_gold)
    if not simple:
        # A bevel along its inside edge.
        m, d = mask()
        ring(d, 23.4, 0.4)
        paint(m, (255, 248, 220, 150))
        # The thin cyan ring.
        m, d = mask()
        ring(d, 17.9, 0.9)
        paint(m, INNER)
        # Spokes in from each corner.
        m, d = mask()
        for a, b in zip(hexagon(k, 24.5), hexagon(k, 15.5)):
            d.line([a, b], fill=255, width=round(2.1 * k))
        paint(m, fill_gold)
        # A tick across the cyan ring at each spoke.
        m, d = mask()
        for ang in range(-90, 270, 60):
            ux, uy = math.cos(math.radians(ang)), math.sin(math.radians(ang))
            mx, my = 32 + ux * 17.9, 32 + uy * 17.9
            d.line([(k * (mx + uy * 2.75), k * (my - ux * 2.75)), (k * (mx - uy * 2.75), k * (my + ux * 2.75))],
                   fill=255, width=round(1.0 * k))
        paint(m, INNER)

    # The crystal: its glow, four facets around a raised table, a glint on the upper-left edge.
    r = 10.0 if not simple else 13.0
    m, d = mask()
    d.polygon([(k * 32, k * (32 - r - 0.6)), (k * (32 + r + 0.6), k * 32), (k * 32, k * (32 + r + 0.6)),
               (k * (32 - r - 0.6), k * 32)], fill=255)
    glow(m, CYAN, 3.1 if not simple else 2.0, 1.6)
    top, right, bot, left = (32, 32 - r), (32 + r, 32), (32, 32 + r), (32 - r, 32)
    t = r * 0.42
    ttop, tright, tbot, tleft = (32, 32 - t), (32 + t, 32), (32, 32 + t), (32 - t, 32)
    d = ImageDraw.Draw(img)
    P = lambda *pts: [(k * x, k * y) for x, y in pts]  # noqa: E731
    d.polygon(P(left, top, ttop, tleft), fill=FACETS[0] + (255,))
    d.polygon(P(top, right, tright, ttop), fill=FACETS[1] + (255,))
    d.polygon(P(right, bot, tbot, tright), fill=FACETS[2] + (255,))
    d.polygon(P(bot, left, tleft, tbot), fill=FACETS[3] + (255,))
    d.polygon(P(ttop, tright, tbot, tleft), fill=TABLE + (255,))
    d.line(P(left, top), fill=(255, 255, 255, 200), width=max(1, round(0.5 * k)))
    return img


def main():
    big = draw(BIG)
    small = draw(BIG, simple=True)
    # Each size from its drawing; the ico keeps them all.
    sizes = [16, 20, 24, 32, 40, 48, 64, 128, 256]
    frames = [(small if s <= 24 else big).resize((s, s), Image.LANCZOS) for s in sizes]
    for out in (OUT, GAME_ICO):
        frames[-1].save(out, format="ICO", sizes=[(s, s) for s in sizes], append_images=frames[:-1])
        print("wrote", out)
    big.resize((256, 256), Image.LANCZOS).save(GAME_PNG)
    print("wrote", GAME_PNG)


if __name__ == "__main__":
    main()
