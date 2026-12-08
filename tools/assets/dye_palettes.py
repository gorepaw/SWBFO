"""Write game/items/dye_palettes.ini: which dye color each palette entry is.

  python -I tools/assets/dye_palettes.py [--root <repo>]

Run from the repository root after exporting the catalog's armor and clothing
(swgtool export-items, in rebuild_imported_assets.py's swg phase), and again
when game/items/dyes.ini's colors or the catalog's dyeable items change.

Dyes (docs/CRAFTING.md): a Tailor or Armorsmith dyes a piece with its model's
own palettes, the Dye tab offering each palette's first 96 entries. Each entry
counts as one [dye] of game/items/dyes.ini, by its hue and lightness
(classify), and a dyer may use it once they know that color. This writes, for the server and
the client alike (neither reads the palettes themselves):

  [dye_palette]  Path = palette/<name>.pal, Colors = its entries' dye ids, in order
  [dye_item]     Item = <catalog id>, Variable = <variable> <palette> <default index>
                 (each of its model's own colors, as the Dye tab lists them)

Only names and indices: no palette's colors are written, so the file is safe
to commit like the rest of the data.
"""
import argparse
import colorsys
import glob
import json
import os
import re

SWATCHES = 96  # the Dye tab's entries a palette (workbench_screen.gd DYE_SWATCHES)
DYEABLE = {"armor", "clothing", "bodysuit"}


def sections(path):
    cur = None
    for raw in open(path, encoding="utf-8"):
        line = raw.split(";", 1)[0].strip()
        if not line:
            continue
        m = re.match(r"^\[(\w+)\]$", line)
        if m:
            if cur:
                yield cur
            cur = {"_sec": m.group(1)}
            continue
        if cur is None or "=" not in line:
            continue
        k, v = line.split("=", 1)
        cur.setdefault(k.strip(), v.strip())
    if cur:
        yield cur


def classify(rgb, known):
    """The dye an entry counts as. Galaxies' palettes are tinted greys in rows
    of a hue (5-35% saturation), so: barely tinted, a neutral by lightness (the
    warm ones the browns, the yellow-green ones olive); tinted, its hue's color,
    lighter or darker by lightness."""
    h, l, s = colorsys.rgb_to_hls(*(c / 255.0 for c in rgb))
    h *= 360.0
    warm = 15 <= h < 62
    if s < 0.07 or l > 0.93 or l < 0.08 or (warm and s < 0.24 and not (35 <= h < 62 and s >= 0.17 and l >= 0.5)):
        if s >= 0.07 and l <= 0.93 and l >= 0.08:
            if 50 <= h < 62 and l < 0.5:
                return "olive"
            return "bone" if l >= 0.68 else "sand" if l >= 0.52 else "brown" if l >= 0.34 else "umber"
        if s >= 0.05 and 62 <= h < 100 and 0.25 <= l < 0.6:
            return "olive"
        return ("white" if l >= 0.8 else "ash" if l >= 0.6 else "slate" if l >= 0.4
                else "charcoal" if l >= 0.18 else "black")
    if h >= 345 or h < 15:
        pick = "rose" if l >= 0.62 else "crimson" if l < 0.4 else "red"
    elif h < 35:
        pick = "orange" if l >= 0.5 else "rust"
    elif h < 52:
        pick = "gold"
    elif h < 75:
        pick = "yellow" if l >= 0.5 else "olive"
    elif h < 100:
        pick = "lime"
    elif h < 150:
        pick = "green" if l >= 0.42 else "forest"
    elif h < 195:
        pick = "teal"
    elif h < 215:
        pick = "sky" if l >= 0.5 else "blue"
    elif h < 250:
        pick = "sky" if l >= 0.68 else "blue" if l >= 0.3 else "navy"
    elif h < 290:
        pick = "violet"
    elif h < 320:
        pick = "plum" if l < 0.45 else "violet"
    else:
        pick = "rose" if l >= 0.62 else "plum" if l < 0.42 else "magenta"
    if pick not in known:
        raise SystemExit(f"classify gave {pick}, no [dye] of that Id in dyes.ini")
    return pick


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", default=".")
    args = ap.parse_args()
    items_dir = os.path.join(args.root, "game", "items")
    assets = os.path.join(args.root, "game", "imported_assets")

    dyes = []
    for s in sections(os.path.join(items_dir, "dyes.ini")):
        if s["_sec"] == "dye":
            dyes.append(s["Id"])
    if not dyes:
        raise SystemExit("no [dye] in dyes.ini")

    palettes = {}  # path -> hex
    items = []     # (id, [(variable, palette, default)])
    missing = 0
    for f in sorted(glob.glob(os.path.join(items_dir, "*.ini"))):
        if os.path.basename(f) == "dye_palettes.ini":
            continue
        for s in sections(f):
            if s["_sec"] != "item" or s.get("Kind") not in DYEABLE or not s.get("Model"):
                continue
            model = s["Model"].split(",")[0].strip().replace("{g}", "m")
            colors = os.path.join(assets, os.path.splitext(model)[0] + ".colors.json")
            if not os.path.exists(colors):
                missing += 1
                continue
            data = json.load(open(colors, encoding="utf-8"))
            seen, variables = set(), []
            # As the Dye tab lists them (workbench_screen.gd _dye_variables).
            for entry in data.get("materials", {}).values():
                for key in ("MAIN", "HUEB"):
                    fa = entry.get(key)
                    if not isinstance(fa, dict) or fa.get("shared") or fa["variable"] in seen:
                        continue
                    seen.add(fa["variable"])
                    variables.append((fa["variable"], fa["palette"], int(fa.get("index", 0))))
                    palettes.setdefault(fa["palette"], data.get("palettes", {}).get(fa["palette"], ""))
            if variables:
                items.append((s["Id"], variables))

    out = ["; Written by tools/assets/dye_palettes.py: don't edit by hand (see its docstring).",
           "; Which dye color (game/items/dyes.ini) each palette entry is, and each dyeable",
           "; item's own colors: Variable = <variable> <palette> <default index>.", ""]
    for path in sorted(palettes):
        raw = bytes.fromhex(palettes[path])
        n = min(len(raw) // 3, SWATCHES)
        ids = [classify(raw[3 * i:3 * i + 3], set(dyes)) for i in range(n)]
        if not ids:
            continue
        out += ["[dye_palette]", f"Path = {path}", "Colors = " + " ".join(ids), ""]
    for item_id, variables in items:
        out += ["[dye_item]", f"Item = {item_id}"]
        out += [f"Variable = {v} {p} {d}" for v, p, d in variables]
        out.append("")
    with open(os.path.join(items_dir, "dye_palettes.ini"), "w", encoding="utf-8", newline="\n") as fh:
        fh.write("\n".join(out))
    print(f"{len(palettes)} palettes, {len(items)} dyeable items; {missing} items' models not exported")


if __name__ == "__main__":
    main()
