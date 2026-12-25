"""Writes what each creature's body gives (docs/MATERIALS.md, Creature
resources) into the hubs' [creature_type]s: Meat, Hide and Bone (resource tree
types such as meat_herbivore, hide_wooly, bone_mammal) and MeatAmount,
HideAmount, BoneAmount (Galaxies' numbers, used as weights), from SWGEmu's
creature files (scripts/mobile/**/*.lua, kept outside the repo).

  python -I tools/swg/creature_resources.py --swgemu <core3 checkout> [--check]

A creature is matched by its Galaxies template, then its id and name (with
our prefixes and words like "enraged" off); a kind Galaxies didn't have (or
whose body gave nothing) gets its family's, by name. A droid gets nothing:
it's salvaged (components), not harvested.
--check only reports what would change.
"""
import argparse
import glob
import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
KEYS = ["Meat", "MeatAmount", "Hide", "HideAmount", "Bone", "BoneAmount"]
# SWGEmu's spellings -> the tree's types (resource_classes.ini [type]).
TYPE_FIX = {"meat_reptilian": "meat_reptillian", "hide_bristly": "hide_bristley", "hide_scaly": "hide_scaley"}
# Families for a kind Galaxies didn't have, by a word of its id or name:
# (meat, meat amount, hide, hide amount, bone, bone amount).
FAMILIES = [
    (("spider", "beetle", "kreetle", "rockmite", "fly", "insect", "mite", "nightspider", "flit", "gnort",
      "bocatt_x", "voritor_x", "tick", "wasp", "bee", "ant", "worm", "acklay", "geonosian_bug"),
     ("meat_insect", 10, "hide_scaley", 15, "", 0)),
    (("lizard", "dewback", "varactyl", "rancor", "krayt", "dragon", "reptile", "kimogila", "voritor", "bocatt",
      "sand_panther_x", "boar_wolf_x", "slice_hound_x", "rill", "graul", "falumpaset_x", "jax_x", "sarlacc"),
     ("meat_reptillian", 60, "hide_scaley", 50, "bone_mammal", 40)),
    (("bird", "avian", "hawk", "eagle", "fowl", "flier", "pterodactyl", "blurrg_x", "bolle_bol_x", "swirl",
      "dalyrake", "peko", "kwi", "squall", "condor"),
     ("meat_avian", 20, "hide_bristley", 10, "bone_avian", 15)),
    (("fish", "eel", "shark", "crab", "mollusk", "squid"), ("seafood_fish", 20, "hide_scaley", 10, "", 0)),
]
DEFAULT = ("meat_wild", 40, "hide_leathery", 30, "bone_mammal", 25)


def parse_swgemu(core3):
    mobs = {}
    for path in glob.glob(os.path.join(core3, "MMOCoreORB", "bin", "scripts", "mobile", "**", "*.lua"), recursive=True):
        text = open(path, encoding="utf-8", errors="replace").read()
        for m in re.finditer(r"^(\w+)\s*=\s*Creature:new\s*\{(.*?)^\}", text, re.S | re.M):
            key, body = m.group(1), m.group(2)

            def field(name, default=""):
                f = re.search(r"\b%s\s*=\s*\"?([\w./@:-]*)\"?" % name, body)
                return f.group(1) if f else default

            templates = re.search(r"templates\s*=\s*\{([^}]*)\}", body)
            tpl = re.findall(r"\"([^\"]+)\"", templates.group(1)) if templates else []
            rec = {"key": key, "name": field("objectName").split(":")[-1], "level": int(field("level", "0") or 0),
                   "templates": [os.path.splitext(os.path.basename(t))[0] for t in tpl]}
            for part in ("meat", "hide", "bone"):
                t = field(part + "Type")
                rec[part] = TYPE_FIX.get(t, t)
                rec[part + "_amount"] = int(field(part + "Amount", "0") or 0)
            mobs.setdefault(key, rec)
    return list(mobs.values())


def gives(rec):
    return any(rec[p] and rec[p + "_amount"] > 0 for p in ("meat", "hide", "bone"))


def slug(text):
    return re.sub(r"[^a-z0-9]+", "_", text.lower()).strip("_")


PREFIXES = {"axk", "geo", "mar", "ml", "wr", "reb", "vault", "lab", "nsh", "arena", "mine", "factory", "legacy",
            "smuggler", "stonewell", "q"}
QUALIFIERS = {"enraged", "feral", "rabid", "starving", "young", "greater", "lesser", "mountain", "cave", "alert",
              "engineered", "hideout", "giant", "elder", "adult", "corellian", "tatooine", "runt", "borvo", "s"}


def core_words(text):
    words = [w for w in slug(text).split("_") if w]
    while words and words[0] in PREFIXES:
        words = words[1:]
    return [w for w in words if w not in QUALIFIERS]


def mechanical(ours):
    text = (ours["id"] + " " + ours["name"] + " " + ours["template"]).lower()
    return any(k in text for k in ("droid", "atst", "at-st", "droideka", "load_lifter", "load lifter", "probot"))


def pick(ours, mobs, by_template, by_key):
    stem = os.path.splitext(os.path.basename(ours["template"]))[0]
    stem = stem[len("shared_"):] if stem.startswith("shared_") else stem
    name = slug(ours["name"])
    for how, cands in (("template", by_template.get(stem, [])),
                       ("template stem", by_template.get(re.sub(r"_(hue|v\d+|s\d+|large|small)$", "", stem), [])),
                       ("id", [by_key[ours["id"]]] if ours["id"] in by_key else []),
                       ("name", [by_key[name]] if name in by_key else []),
                       ("loose", loose(ours, mobs))):
        cands = [c for c in cands if gives(c)]
        if not cands:
            continue
        exact = [c for c in cands if c["key"] == ours["id"] or c["key"] == name or c["name"] == name]
        best = (exact or sorted(cands, key=lambda c: abs(c["level"] - ours["level"])))[0]
        return how, best
    return None, None


def loose(ours, mobs):
    """SWGEmu's kinds named like it, prefixes and qualifiers off ("axk_gorvo" -> "gorvo")."""
    for text in (ours["id"], ours["name"]):
        core = "_".join(core_words(text))
        if not core:
            continue
        hits = [m for m in mobs if m["key"] == core or m["key"].endswith("_" + core) or m["name"] == core
                or m["name"].endswith("_" + core)]
        if hits:
            return hits
    return []


def family_of(ours):
    words = set(re.split(r"[^a-z0-9]+", (ours["id"] + " " + ours["name"]).lower()))
    for keys, fam in FAMILIES:
        if any(k in words or (k.endswith("_x") and k[:-2] in words) for k in keys):
            return fam
    return DEFAULT


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--swgemu", required=True, help="a Core3 checkout (SWGEmu)")
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    mobs = parse_swgemu(args.swgemu)
    by_template, by_key = {}, {}
    for m in mobs:
        by_key[m["key"]] = m
        for t in m["templates"]:
            by_template.setdefault(t, []).append(m)
    files = sorted(glob.glob(os.path.join(ROOT, "game", "hubs", "**", "*.ini"), recursive=True))
    counts, family = {}, []
    for path in files:
        raw = open(path, "rb").read().decode("utf-8")
        crlf = "\r\n" in raw
        lines = raw.replace("\r\n", "\n").split("\n")
        out, i, changed = [], 0, False
        while i < len(lines):
            if lines[i].strip() != "[creature_type]":
                out.append(lines[i])
                i += 1
                continue
            j = i + 1
            while j < len(lines) and not lines[j].strip().startswith("["):
                j += 1
            sec = lines[i:j]
            vals = {}
            for ln in sec[1:]:
                if "=" in ln and not ln.lstrip().startswith(";"):
                    k, v = ln.split("=", 1)
                    vals[k.strip()] = v.strip()
            ours = {"id": vals.get("Id", ""), "name": vals.get("Name", ""), "template": vals.get("Template", ""),
                    "level": int(float(vals.get("Level", "1") or 1))}
            how, rec = (None, None) if mechanical(ours) else pick(ours, mobs, by_template, by_key)
            if mechanical(ours):
                how, body = "droid (salvaged)", ("", 0, "", 0, "", 0)
            elif rec:
                body = (rec["meat"], rec["meat_amount"], rec["hide"], rec["hide_amount"], rec["bone"], rec["bone_amount"])
            else:
                how, body = "family", family_of(ours)
                family.append("%s (%s): %s" % (ours["id"], ours["name"], ", ".join(str(b) for b in body)))
            counts[how] = counts.get(how, 0) + 1
            new = []
            for k, v in zip(KEYS, body):
                if k.endswith("Amount"):
                    if v:
                        new.append("%s = %d" % (k, v))
                elif v and body[KEYS.index(k) + 1]:  # (a droid's: nothing; it's salvaged)
                    new.append("%s = %s" % (k, v))
            kept = [ln for ln in sec if not any(re.match(r"\s*%s\s*=" % k, ln) for k in KEYS)]
            at = next((n + 1 for n, ln in enumerate(kept) if re.match(r"\s*Template\s*=", ln)), len(kept))
            sec2 = kept[:at] + new + kept[at:]
            if sec2 != sec:
                changed = True
            out.extend(sec2)
            i = j
        if changed and not args.check:
            text = "\n".join(out)
            open(path, "wb").write((text.replace("\n", "\r\n") if crlf else text).encode("utf-8"))
    print("creature types: " + ", ".join("%s %d" % kv for kv in sorted(counts.items())))
    for f in family:
        print("  family: " + f)


if __name__ == "__main__":
    sys.exit(main())
