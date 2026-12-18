"""What a bot's body can be, per species and gender, read from the exported
species (game/imported_assets/species/<species>_<gender>/), as the character
creator (game/ui/character_creator_screen.gd) offers it to players: height,
shape sliders, styles (age, beard, freckles: numbered choices), colors (each
a palette's swatches) and hair styles (each with its own colors).

A bot's body in the roster file (core/include/swbfo/core/bot_roster.h):
  Height = 0..100                 the height slider
  Shape  = <slider> <0..100>, ... the creator's sliders (unlisted: 50)
  Colors = <variable> <index>, ... colors and styles (unlisted: the model's own)
  Hair   = <hair id>              (empty: bald, or the model's own)
"""
import json
import os
import random

SWATCH_LIMIT = 32  # the creator offers (and randomizes over) this many swatches


def _load(path):
    try:
        with open(path, encoding="utf-8") as f:
            return json.load(f)
    except (OSError, ValueError):
        return {}


def _factors(colors):
    """Every color factor in a colors file: {variable, palette, index}."""
    out = []
    for entry in (colors.get("materials") or {}).values():
        if not isinstance(entry, dict):
            continue
        for key, f in entry.items():
            if isinstance(f, dict) and f.get("variable") and f.get("palette"):
                out.append((key, f))
        for layer in entry.get("layers") or []:
            f = layer.get("color")
            if isinstance(f, dict) and f.get("variable") and f.get("palette"):
                out.append(("layer", f))
    return out


def _swatches(colors, palette):
    data = (colors.get("palettes") or {}).get(palette) or ""
    if isinstance(data, list):
        data = "".join("%02x" % b for b in data)
    return ["#" + data[i:i + 6] for i in range(0, min(len(data), SWATCH_LIMIT * 6), 6) if len(data[i:i + 6]) == 6]


def _choice_count(colors, variable):
    most = 0
    for entry in (colors.get("materials") or {}).values():
        if not isinstance(entry, dict):
            continue
        swap = entry.get("swap")
        if isinstance(swap, dict) and swap.get("variable") == variable:
            most = max(most, len(swap.get("files") or []))
        for layer in entry.get("layers") or []:
            if layer.get("style") == variable:
                most = max(most, len(layer.get("textures") or []))
    return most


def _label(name):
    return name.replace("color_", "").replace("_", " ").capitalize()


def body_options(species_dir, sg):
    """The choices for one body (sg: "human_male"), or None if it isn't exported."""
    base = os.path.join(species_dir, sg)
    meta = _load(os.path.join(base, sg + ".species.json"))
    if not meta:
        return None
    colors = _load(os.path.join(base, sg + ".colors.json"))
    factors = {f["variable"]: f for _, f in _factors(colors)}
    sliders, styles, color_list, seen = [], [], [], set()
    for c in meta.get("customizations") or []:
        kind, name, var = c.get("type"), c.get("name", ""), c.get("variables", "")
        if kind == "hslider" and not c.get("is_scale"):
            if c.get("discrete") or var.startswith("index_"):
                count = _choice_count(colors, var)
                if count > 1 and var not in seen:
                    seen.add(var)
                    styles.append({"name": name, "label": _label(name), "variable": var, "count": count})
            elif var and name not in {s["name"] for s in sliders}:
                sliders.append({"name": name, "label": _label(name), "group": c.get("group", "")})
        elif kind == "color" and var not in seen and var in factors:
            sw = _swatches(colors, factors[var]["palette"])
            if len(sw) > 1:
                seen.add(var)
                color_list.append({"variable": var, "label": _label(name), "swatches": sw,
                                   "default": int(factors[var].get("index", 0))})
    hairs = []
    for h in meta.get("hairs") or []:
        hc = _load(os.path.join(base, "hairs", h["id"] + ".colors.json"))
        hcolors = []
        for key, f in _factors(hc):
            if key not in ("MAIN", "HUEB") or f["variable"] in {x["variable"] for x in hcolors}:
                continue
            sw = _swatches(hc, f["palette"])
            if len(sw) > 1:
                hcolors.append({"variable": f["variable"], "label": "Hair" if key == "MAIN" else "Hair accent",
                                "swatches": sw, "default": int(f.get("index", 0))})
        hairs.append({"id": h["id"], "name": h.get("name", h["id"]), "colors": hcolors})
    return {"sliders": sliders, "styles": styles, "colors": color_list, "hairs": hairs,
            "allow_bald": bool(meta.get("allow_bald"))}


def all_options(species_dir):
    out = {}
    if os.path.isdir(species_dir):
        for sg in sorted(os.listdir(species_dir)):
            o = body_options(species_dir, sg)
            if o:
                out[sg] = o
    return out


def random_body(options, rng, height=None):
    """A body drawn as the creator's Randomize does: sliders 0.25..0.75 (as
    percents), any swatch or style, any hair (or none, where allowed)."""
    body = {"height": height if height is not None else rng.randint(35, 75), "shape": [], "colors": [], "hair": ""}
    if not options:
        return body
    for s in options["sliders"]:
        body["shape"].append([s["name"], rng.randint(25, 75)])
    for st in options["styles"]:
        body["colors"].append([st["variable"], rng.randrange(st["count"])])
    for c in options["colors"]:
        body["colors"].append([c["variable"], rng.randrange(len(c["swatches"]))])
    hairs = options["hairs"]
    if hairs and not (options["allow_bald"] and rng.random() < 0.15):
        h = rng.choice(hairs)
        body["hair"] = h["id"]
        for c in h["colors"]:
            if c["variable"] not in {v for v, _ in body["colors"]}:
                body["colors"].append([c["variable"], rng.randrange(len(c["swatches"]))])
    return body


if __name__ == "__main__":
    here = os.path.dirname(os.path.abspath(__file__))
    opts = all_options(os.path.join(here, "..", "..", "game", "imported_assets", "species"))
    for sg, o in opts.items():
        print(sg, len(o["sliders"]), "sliders", [s["variable"] for s in o["styles"]],
              [c["variable"] for c in o["colors"]], len(o["hairs"]), "hairs", "bald ok" if o["allow_bald"] else "")
    print(json.dumps(random_body(opts.get("human_male"), random.Random(1)))[:400])
