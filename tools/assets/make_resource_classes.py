"""Writes game/crafting/resource_classes.ini from Galaxies' resource class tree
(datatables/resource/resource_tree.iff), for the resource spawns
(docs/HOUSING.md, Part 3: Deep resources).

  python -I tools/assets/make_resource_classes.py --swg <dir of .tre> [--swgtool <exe>] [--out <ini>]

A class that spawns is a leaf of the tree that Galaxies spawned too: not
recycled, not permanent (the space ones), not an "unknown" placeholder.
Categories: the Inorganic branch's chemicals, water, gas and minerals; Flora
Resources; and energy, which is the Mineral branch's radioactives (a Surveyor
extracts them by hand) and the wind, solar and geothermal renewables (only
generators harvest those). Creature resources are organic: they never spawn,
creatures' bodies give them (docs/MATERIALS.md).

Recipe slots name types (docs/MATERIALS.md): each class's `Types` are its
branches of the tree, and each branch is a `[type]` (Id, Name, Parent) so a
slot can say "Steel" or "Wooly Hide". Where a planet's leaves sit beside other
branches under one node (Galaxies' mammal bones beside its avian bone), their
shared stem is a branch of its own (bone_mammal, "Animal Bones").

Galaxies' attributes become ours: overall quality -> Quality, conductivity ->
Conductivity, unit toughness and shock resistance -> Toughness (their ranges
averaged), malleability -> Malleability, decay resistance -> Purity. A class
without one rolls ours in the middle third (333-667).
"""
import argparse
import os
import subprocess
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
PLANETS = {"corellia": "Corellia", "dantooine": "Dantooine", "dathomir": "Dathomir", "endor": "Endor",
           "lok": "Lok", "naboo": "Naboo", "rori": "Rori", "talus": "Talus", "tatooine": "Tatooine",
           "yavin4": "Yavin 4"}
MIDDLE = (333, 667)
STATS = [("Quality", ["res_quality"]), ("Conductivity", ["res_conductivity"]),
         ("Toughness", ["res_toughness", "res_shock_resistance"]), ("Malleability", ["res_malleability"]),
         ("Purity", ["res_decay_resist"])]


def read_tree(swgtool, swg):
    out = subprocess.run([swgtool, "datatable", swg, "datatables/resource/resource_tree.iff"],
                         capture_output=True, check=True).stdout.decode("utf-8", "replace")
    lines = [ln.split("\t") for ln in out.splitlines() if ln.strip()]
    head = [h.split(" (")[0] for h in lines[0]]
    rows = []
    for cells in lines[1:]:
        r = dict(zip(head, cells))
        depth = next(i for i in range(1, 9) if r.get("CLASS %d" % i, "").strip())
        r["depth"], r["name"] = depth, " ".join(r["CLASS %d" % depth].split())
        attrs = {}
        for i in range(1, 12):
            a = r.get("Attribute %d" % i, "").strip()
            if a:
                attrs[a] = (int(r["Att %d min" % i] or 0), int(r["Att %d max" % i] or 0))
        r["attrs"] = attrs
        rows.append(r)
    return rows


def planet_key(enum):
    return next(s for s in PLANETS if enum.endswith("_" + s))


def siblings_branch(rows, i, depth):
    """Whether row i's parent also has a child that's a branch (not a planet's leaf)."""
    lo = i
    while lo > 0 and rows[lo - 1]["depth"] >= depth:
        lo -= 1
    hi = i
    while hi + 1 < len(rows) and rows[hi + 1]["depth"] >= depth:
        hi += 1
    for k in range(lo, hi + 1):
        if rows[k]["depth"] == depth and k + 1 <= hi and rows[k + 1]["depth"] > depth:
            return True
    return False


def category_of(path):
    enums = [p["ENUM"] for p in path]
    if "space_resource" in enums:
        return None
    if "creature_resources" in enums:
        return "organic"
    if "radioactive" in enums:
        return "energy"
    for e in ("chemical", "water", "gas", "mineral"):
        if e in enums and "inorganic" in enums:
            return e
    if "flora_resources" in enums:
        return "flora"
    if "energy_renewable" in enums:
        leaf = enums[-1]
        if any(k in leaf for k in ("_wind_", "_solar_", "_geothermal_")):
            return "energy"
    return None


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--swg", required=True, help="a folder of Galaxies .tre archives")
    ap.add_argument("--swgtool", default=os.path.join(ROOT, "build", "msvc", "tools", "Release", "swgtool.exe"))
    ap.add_argument("--out", default=os.path.join(ROOT, "game", "crafting", "resource_classes.ini"))
    args = ap.parse_args()
    rows = read_tree(args.swgtool, args.swg)
    classes, path = [], []
    nodes = {}  # branch enum -> (name, parent enum)
    for i, r in enumerate(rows):
        path = path[:r["depth"] - 1] + [r]
        leaf = i + 1 == len(rows) or rows[i + 1]["depth"] <= r["depth"]
        if not leaf or r["Recycled"] == "1" or r["Permanent"] == "1" or "unknown" in r["ENUM"]:
            continue
        if int(r["Maximum # types"] or 0) < 1:
            continue
        cat = category_of(path)
        if cat is None:
            continue
        attrs = next((p["attrs"] for p in reversed(path) if p["attrs"]), {})
        planet = next((PLANETS[s] for s in PLANETS if r["ENUM"].endswith("_" + s)), "")
        stats = []
        for ours, theirs in STATS:
            have = [attrs[a] for a in theirs if a in attrs and attrs[a][1] > 0]
            if have:
                lo = round(sum(h[0] for h in have) / len(have))
                hi = round(sum(h[1] for h in have) / len(have))
                stats.append((ours, max(1, lo), min(1000, max(lo, hi))))
            else:
                stats.append((ours,) + MIDDLE)
        branches = path[1:-1]  # (not the root, "resource")
        types = [p["ENUM"] for p in branches]
        for k, p in enumerate(branches):
            nodes.setdefault(p["ENUM"], (p["name"], branches[k - 1]["ENUM"] if k > 0 else ""))
        if planet:
            stem = r["ENUM"][:-len(planet_key(r["ENUM"])) - 1]
            parent = branches[-1]["ENUM"] if branches else ""
            if stem != parent and siblings_branch(rows, i, r["depth"]):
                # (Its planet's word off the front: "Tatooinian Animal Bones" -> "Animal Bones".)
                nodes.setdefault(stem, (r["name"].split(" ", 1)[1] if " " in r["name"] else r["name"], parent))
                types.append(stem)
        classes.append({"id": r["ENUM"], "name": r["name"], "category": cat, "planet": planet,
                        "kind": " / ".join(p["name"] for p in path[2:-1]), "stats": stats, "types": types,
                        "generator": cat == "energy" and "energy_renewable" in [p["ENUM"] for p in path]})
    with open(args.out, "w", encoding="utf-8", newline="\n") as f:
        f.write("; Resource classes (docs/HOUSING.md, Part 3): written by tools/assets/make_resource_classes.py\n"
                "; from Galaxies' datatables/resource/resource_tree.iff. Don't edit by hand: run it again.\n"
                ";\n; Planet: the one planet it spawns on (empty: any). Kind: its branch of the tree.\n"
                "; Types: its branches' ids, what recipe slots name (docs/MATERIALS.md); [type]: a branch.\n"
                "; Organic classes (creatures') never spawn: bodies give them.\n"
                "; Generator: only generators harvest it. Stats: min and max, 1..1000; a class's own stats are rolled once in them from its Id.\n")
        for t, (name, parent) in nodes.items():
            f.write("\n[type]\nId = %s\nName = %s\n" % (t, name))
            if parent:
                f.write("Parent = %s\n" % parent)
        for c in classes:
            f.write("\n[class]\nId = %s\nName = %s\nCategory = %s\n" % (c["id"], c["name"], c["category"]))
            if c["planet"]:
                f.write("Planet = %s\n" % c["planet"])
            if c["kind"]:
                f.write("Kind = %s\n" % c["kind"])
            f.write("Types = %s\n" % " ".join(c["types"]))
            if c["generator"]:
                f.write("Generator = true\n")
            for ours, lo, hi in c["stats"]:
                f.write("%s = %d %d\n" % (ours, lo, hi))
    counts = {}
    for c in classes:
        counts[c["category"]] = counts.get(c["category"], 0) + 1
    print("wrote %s: %d classes, %d types (%s)" % (args.out, len(classes), len(nodes),
                                         ", ".join("%s %d" % kv for kv in sorted(counts.items()))))


if __name__ == "__main__":
    sys.exit(main())
