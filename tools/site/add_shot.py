#!/usr/bin/env python3
"""Puts a screenshot on the website: its two sizes in web/site/shots, a tile
for it on the front page and the media page, a commit of just those two
pages, and (with --deploy) the site deployed from what's committed.

    python tools/site/add_shot.py <image> <slug> --kind "In battle" --place "Theed, Naboo" --alt "..."
        [--style ""|calm|game] [--retire <slug> ...] [--media-only] [--commit] [--deploy]

<image>: any size and kind Pillow reads (F11's WebPs, site_screens.gd's PNGs);
cut to 16:9 from its middle if it isn't, then saved as <slug>.webp (at most
1920 wide) and <slug>-s.webp (960 wide). web/site/shots is gitignored: the
games' art never goes into the public repo, only up to the site.

--kind and --style: the caption's first line and its color, as the gallery
has them: "In battle" (gold, style ""), "On the planets" (calm), "In game"
(game: the HUD in the picture). --place: its second line.
--retire: tiles to take off the front page (the media page keeps every one).
--commit: commits web/site/index.html and media.html as HEAD has them plus
this change only (a peer's edits to them stay uncommitted in the working
tree, which gets the same change).
--deploy: `npx wrangler deploy` from a copy of the committed web/ with the
working tree's ignored files (shots, the download, the wiki's data) added,
so nobody's unfinished page goes live.
"""
import argparse
import html
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

from PIL import Image

REPO = Path(__file__).resolve().parents[2]
SITE = REPO / "web" / "site"
SHOTS = SITE / "shots"
PAGES = ["web/site/index.html", "web/site/media.html"]
DEPLOY_DIR = Path("E:/swbfo_build/site_deploy")
# The site's files git ignores but the deploy needs (made by tools, or games' art).
IGNORED = ["web/site/shots", "web/site/download", "web/site/wiki/changes.json", "web/site/wiki/data.json"]


def git(*args: str, input: bytes | None = None, env: dict | None = None) -> bytes:
    return subprocess.run(["git", "-C", str(REPO), *args], input=input, env=env, check=True,
                          capture_output=True).stdout


def save_sizes(source: Path, slug: str) -> None:
    image = Image.open(source).convert("RGB")
    w, h = image.size
    if abs(w / h - 16 / 9) > 0.01:  # 16:9 from the middle, as every tile is
        if w / h > 16 / 9:
            cw = round(h * 16 / 9)
            image = image.crop(((w - cw) // 2, 0, (w - cw) // 2 + cw, h))
        else:
            ch = round(w * 9 / 16)
            image = image.crop((0, (h - ch) // 2, w, (h - ch) // 2 + ch))
    SHOTS.mkdir(parents=True, exist_ok=True)
    big = image.resize((1920, 1080), Image.LANCZOS) if image.width > 1920 else image
    big.save(SHOTS / f"{slug}.webp", quality=86, method=6)
    image.resize((960, 540), Image.LANCZOS).save(SHOTS / f"{slug}-s.webp", quality=80, method=6)
    print(f"wrote shots/{slug}.webp {big.size} and shots/{slug}-s.webp")


def figure(slug: str, kind: str, style: str, place: str, alt: str) -> str:
    cls = f' class="{style}"' if style else ""
    return (f'<figure class="shot"><a href="/shots/{slug}.webp"><img src="/shots/{slug}-s.webp" '
            f'alt="{html.escape(alt, quote=True)}" width="960" height="540" loading="lazy"></a>'
            f'<figcaption><b{cls}>{html.escape(kind)}</b>{html.escape(place)}</figcaption></figure>')


def edit(text: bytes, tile: str, slug: str, retire: list[str]) -> bytes:
    """The page with the tile put right after the gallery's first (wide) one,
    and the retired tiles taken off; in the page's own line endings."""
    newline = b"\r\n" if b"\r\n" in text else b"\n"
    lines = text.split(newline)
    if any(f'href="/shots/{slug}.webp"'.encode() in line for line in lines):
        raise SystemExit(f"{slug} is on the page already")
    first = next((i for i, line in enumerate(lines) if b'<figure class="shot wide' in line), None)
    if first is None:
        raise SystemExit("no gallery on the page")
    indent = re.match(rb"\s*", lines[first]).group(0)
    lines.insert(first + 1, indent + tile.encode())
    for gone in retire:
        mark = f'href="/shots/{gone}.webp"'.encode()
        kept = [line for line in lines if mark not in line]
        if len(kept) != len(lines) - 1:
            raise SystemExit(f"no single tile for {gone} to retire")
        lines = kept
    return newline.join(lines)


def commit(changes: dict[str, bytes], message: str) -> str:
    base = git("rev-parse", "HEAD").decode().strip()
    env = dict(os.environ, GIT_INDEX_FILE=str(REPO / ".git" / "add_shot.index"))
    git("read-tree", base, env=env)
    for path, data in changes.items():
        blob = git("hash-object", "-w", "--no-filters", "--stdin", input=data).decode().strip()
        git("update-index", "--cacheinfo", f"100644,{blob},{path}", env=env)
    tree = git("write-tree", env=env).decode().strip()
    os.remove(env["GIT_INDEX_FILE"])
    sha = git("commit-tree", tree, "-p", base, "-F", "-", input=message.encode()).decode().strip()
    git("update-ref", "refs/heads/main", sha, base)  # (fails if HEAD moved: nothing of a peer's reverted)
    git("reset", "-q", "HEAD", "--", *changes)  # (the shared index in step)
    stat = git("diff", "--stat", "HEAD~1", "HEAD").decode()
    print(stat)
    if any(p not in changes for p in re.findall(r"^\s(\S+)\s+\|", stat, re.M)):
        raise SystemExit("the commit holds more than the pages: check it")
    return sha


def deploy() -> None:
    if DEPLOY_DIR.exists():
        modules = DEPLOY_DIR / "web" / "api" / "node_modules"
        if modules.exists():
            os.rmdir(modules)  # (the junction itself, never what it points at)
        shutil.rmtree(DEPLOY_DIR)
    DEPLOY_DIR.mkdir(parents=True)
    archive = git("archive", "--format=tar", "HEAD", "web/site", "web/api")
    subprocess.run(["tar", "-x", "-C", str(DEPLOY_DIR)], input=archive, check=True)
    for path in IGNORED:
        source = REPO / path
        target = DEPLOY_DIR / path
        if source.is_dir():
            shutil.copytree(source, target, dirs_exist_ok=True)
        elif source.is_file():
            shutil.copy2(source, target)
        else:
            print(f"warning: {path} missing from the working tree (left out)")
    subprocess.run(["cmd", "/c", "mklink", "/J", str(DEPLOY_DIR / "web/api/node_modules"),
                    str(REPO / "web/api/node_modules")], check=True, capture_output=True)
    try:
        subprocess.run("npx wrangler deploy", shell=True, cwd=DEPLOY_DIR / "web" / "api", check=True)
    finally:
        os.rmdir(DEPLOY_DIR / "web" / "api" / "node_modules")


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("image", nargs="?")
    p.add_argument("slug", nargs="?")
    p.add_argument("--kind", default="In game")
    p.add_argument("--style", default="game", choices=["", "calm", "game"])
    p.add_argument("--place", default="")
    p.add_argument("--alt", default="")
    p.add_argument("--retire", nargs="*", default=[])
    p.add_argument("--media-only", action="store_true", help="the media page only, not the front page")
    p.add_argument("--commit", action="store_true")
    p.add_argument("--deploy", action="store_true")
    p.add_argument("--deploy-only", action="store_true", help="just deploy what's committed")
    a = p.parse_args()
    if a.deploy_only:
        deploy()
        return
    if not (a.image and a.slug and a.place and a.alt) or not re.fullmatch(r"[a-z0-9-]+", a.slug):
        p.error("image, a slug of a-z 0-9 -, --place and --alt are needed")
    save_sizes(Path(a.image), a.slug)
    tile = figure(a.slug, a.kind, a.style, a.place, a.alt)
    changes = {}
    for page in PAGES:
        front = page.endswith("index.html")
        if front and a.media_only:
            continue
        retire = a.retire if front else []
        working = REPO / page
        working.write_bytes(edit(working.read_bytes(), tile, a.slug, retire))
        changes[page] = edit(git("show", f"HEAD:{page}"), tile, a.slug, retire)
    print(tile)
    if a.commit:
        place = a.place if a.kind == "In game" else f"{a.kind.lower()}, {a.place}"
        message = (f"Website: a new screenshot, {place}"
                   + (f" (off the front page: {', '.join(a.retire)})" if a.retire else "")
                   + ".\n\nCo-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>\n")
        print("committed", commit(changes, message))
    if a.deploy:
        deploy()


if __name__ == "__main__":
    main()
