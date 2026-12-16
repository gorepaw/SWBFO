"""Draws launcher/swbfo.ico: the site's mark (web/site/emblem.svg) as a Windows icon.

The game gets the same: game/swbfo.ico (project.godot's windows_native_icon,
the window's and taskbar button's icon; stage.py also writes it into the
staged SWBFO.exe with set_exe_icon.py) and game/icon.png (application/config/icon,
for other platforms and the project manager).

  python -I tools/release/make_icon.py

The emblem's shapes are redrawn here (Pillow has no SVG reader) on a filled
dark octagon, so the gold reads on light and dark desktops alike. Drawn large
and scaled down for each size Windows asks for (16 to 256 px).
"""
import os

from PIL import Image, ImageDraw

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT = os.path.join(ROOT, "launcher", "swbfo.ico")
GAME_ICO = os.path.join(ROOT, "game", "swbfo.ico")
GAME_PNG = os.path.join(ROOT, "game", "icon.png")

BIG = 1024
SPACE = (3, 5, 11, 255)
GOLD_TOP = (255, 224, 138)
GOLD_BOTTOM = (240, 169, 46)


def gold_fill(size):
    """emblem.svg's vertical gradient."""
    grad = Image.new("RGBA", (size, size))
    px = grad.load()
    for y in range(size):
        t = y / (size - 1)
        c = tuple(round(a + (b - a) * t) for a, b in zip(GOLD_TOP, GOLD_BOTTOM)) + (255,)
        for x in range(size):
            px[x, y] = c
    return grad


def draw(size):
    k = size / 64.0

    def pts(*xy):
        return [(x * k, y * k) for x, y in zip(xy[::2], xy[1::2])]

    octagon = pts(22, 2, 42, 2, 62, 22, 62, 42, 42, 62, 22, 62, 2, 42, 2, 22)
    inner = pts(23.7, 6, 40.3, 6, 58, 23.7, 58, 40.3, 40.3, 58, 23.7, 58, 6, 40.3, 6, 23.7)  # 4 units in
    star = pts(32, 11, 36.6, 27.4, 53, 32, 36.6, 36.6, 32, 53, 27.4, 36.6, 11, 32, 27.4, 27.4)

    img = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    ImageDraw.Draw(img).polygon(octagon, fill=SPACE)
    # Gold: the ring (outer octagon less the inner) and the star, through the gradient.
    mask = Image.new("L", (size, size), 0)
    m = ImageDraw.Draw(mask)
    m.polygon(octagon, fill=255)
    m.polygon(inner, fill=0)
    m.polygon(star, fill=255)
    r = 3.2 * k
    m.ellipse((32 * k - r, 32 * k - r, 32 * k + r, 32 * k + r), fill=0)
    img.paste(gold_fill(size), (0, 0), mask)
    return img


def main():
    big = draw(BIG)
    sizes = [16, 20, 24, 32, 40, 48, 64, 128, 256]
    for out in (OUT, GAME_ICO):
        big.save(out, sizes=[(s, s) for s in sizes])
        print("wrote", out)
    big.resize((256, 256), Image.LANCZOS).save(GAME_PNG)
    print("wrote", GAME_PNG)


if __name__ == "__main__":
    main()
