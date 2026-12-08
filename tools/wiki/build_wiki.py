"""The website's wiki: the player-facing part of the game's data, as web/site/wiki/data.json.

  python -I tools/wiki/build_wiki.py [--ref HEAD | --worktree] [--out web/site/wiki/data.json]

Reads the game's data .ini files at one commit (through git, so nobody's
uncommitted work shows; --worktree reads the files on disk instead, for a
preview) with the Data Pond's reader (tools/pond/pond.py). It keeps what a
player meets in game: items, quests, creatures and enemies and what they drop,
professions, crafting, planets and towns, vendors and quartermasters,
structures and battles. It leaves out the imported Battlefront II data, the
files' comments, file paths, placements (positions, models, templates), and the
kinds that only place things (NPCs, lairs, camps, crowds). What the placements
tell a player is kept as facts: where a creature lives, which town an NPC
stands in, which trainers and services a town has.

release.py runs this at each release's commit; web/site/wiki/ (index.html,
wiki.js, wiki.css) shows it. What vendors stock is the server's rule
(gear_vendor_sells in core/src/items.cpp, _on_sale in
game/ui/vendor_screen.gd) restated here (vendor_stock): keep them in step.
"""
import argparse
import datetime
import json
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "pond"))
import pond  # noqa: E402  (the Data Pond's reader)

OUT = os.path.join(ROOT, "web", "site", "wiki", "data.json")
SKIP_DIRS = pond.SOURCES[0][2]  # the folders under game/ that hold no game data

# The kinds a player meets; every other kind is placement or engine detail.
KINDS = {
    "item", "quest", "creature_type", "bandit_type", "loot_table",
    "profession", "perk", "ability", "droid_module", "inspiration", "slice", "companion",
    "schematic", "family", "resource", "class",
    "planet", "hub", "town", "fare",
    "vendor", "quartermaster", "offer", "sabacc_offer", "blueprint", "basic", "group",
    "structure", "rank", "battlefield",
}
# Fields that place, draw or wire things up: nothing a player reads.
DROP_KEYS = {
    "Position", "Height", "Radius", "Yaw", "Forward", "Template", "Model", "ModelMuzzle", "ModelForward",
    "OrdnanceModel", "Look", "Lair", "Center", "Spawn", "Bake", "Seed", "PeakX", "PeakZ", "Legacy", "AnimSet",
    "Bf2Base", "Bf2Weapon", "Minimap", "Map", "CloningFacility", "Spawns", "LootTables", "Quests", "Resources",
    "Schematics", "Hub", "Area", "Object", "Track", "Bounds", "TerrainLayer", "Triangle", "Row", "Wave",
    "Available", "FirstPerk", "Pool", "Placed", "Container", "Station", "Terminal", "TimeoutAmbush", "Ambush",
    "SkipTo", "Animation",
}
# A value that is a file or a game-asset path.
PATHY = re.compile(r"^\S*/\S*$|\.(ini|iff|gltf|glb|png|tga|dds|wav|ogg)\b")
SERVICE_KINDS = {"mission_terminal", "recruiter", "workbench"}


def git(*args, binary=False):
    out = subprocess.run(["git", "-C", ROOT, *args], capture_output=True, check=True).stdout
    return out if binary else out.decode("utf-8")


def wanted(rel):
    return rel.endswith(".ini") and not any(part in SKIP_DIRS for part in rel.split("/")[:-1])


def files_at(ref):
    """(path under game/, text) of every data file at a commit."""
    paths = [p for p in git("ls-tree", "-r", "-z", "--name-only", ref, "--", "game/").split("\0")
             if p.startswith("game/") and wanted(p[5:])]
    blob = subprocess.run(["git", "-C", ROOT, "cat-file", "--batch"], check=True, capture_output=True,
                          input="".join("%s:%s\n" % (ref, p) for p in paths).encode()).stdout
    out, at = [], 0
    for p in paths:
        nl = blob.index(b"\n", at)
        size = int(blob[at:nl].split()[2])
        out.append((p[5:], blob[nl + 1:nl + 1 + size].decode("utf-8", "replace")))
        at = nl + 1 + size + 1
    return out


def files_on_disk():
    game = os.path.join(ROOT, "game")
    out = []
    for dp, dns, fns in os.walk(game):
        dns[:] = [d for d in dns if d not in SKIP_DIRS]
        for fn in fns:
            rel = os.path.relpath(os.path.join(dp, fn), game).replace("\\", "/")
            if wanted(rel):
                with open(os.path.join(dp, fn), encoding="utf-8", errors="replace") as f:
                    out.append((rel, f.read()))
    return out


def first(r, *keys):
    for k in keys:
        for kk, v in r["v"]:
            if kk == k and v:
                return v
    return None


def every(r, key):
    return [v for k, v in r["v"] if k == key]


def slug(s):
    return re.sub(r"[^a-z0-9]+", "_", (s or "").lower()).strip("_") or "x"


def glob_re(g):
    return re.compile("^" + ".*".join(re.escape(p) for p in g.split("*")) + "$")


def ids_of(value):
    return [g.strip() for g in value.split(",") if g.strip()]


def build(files):
    galaxy = dict(files).get("hubs/galaxy.ini", "")
    planet_recs = [r for r in pond.parse_text("hubs/galaxy.ini", galaxy)[1] if r["k"] == "planet"]
    planet_name = {(first(r, "Name") or "").lower().replace(" ", ""): first(r, "Name") for r in planet_recs}
    planet_name.pop("", None)
    planets = sorted(planet_name, key=len, reverse=True)

    recs = []
    for rel, text in sorted(files):
        doc, raw = pond.parse_text(rel, text)
        for r in pond.finish(rel, "game", doc, raw, planets):
            r["p"] = planet_name.get(pond.planet_of(rel, planets) or "")
            if r["c"] and r["c"].lower().replace(" ", "") in planet_name:
                r["c"] = planet_name[r["c"].lower().replace(" ", "")]
            recs.append(r)
    by_kind = {}
    for r in recs:
        by_kind.setdefault(r["k"], []).append(r)
    kind = lambda k: by_kind.get(k, [])  # noqa: E731

    # Towns: by id (a [town]'s Id, else its file's name, as hub.cpp has it) and by file (a
    # town's NPCs and services stand in its file; names repeat: four Imperial Outposts).
    town_by_id, town_of_file = {}, {}
    for r in kind("hub") + kind("town"):
        tid = r["i"] or r["f"].rsplit("/", 1)[-1][:-4]
        town_by_id.setdefault(tid, r)
        town_of_file.setdefault(r["f"], r)
    group_name = {r["i"]: r["n"] for r in kind("group")}
    item_by_id = {r["i"]: r for r in kind("item") if r["i"]}

    def items_matching(values):
        out = []
        for v in values:
            for g in ids_of(v):
                if "*" in g:
                    rx = glob_re(g)
                    out += [it for iid, it in item_by_id.items() if rx.match(iid)]
                elif g in item_by_id:
                    out.append(item_by_id[g])
        return out

    def place(r):
        t = first(r, "Town")
        if t:
            return town_by_id[t]["n"] if t in town_by_id else t.replace("_", " ").title()
        g = first(r, "Group")
        if g:
            return group_name.get(g, g)
        f = first(r, "Faction")
        return f.title() if f else None

    # Names for the sections that have none of their own.
    for r in kind("blueprint"):
        taught = items_matching(every(r, "Items"))
        r["n"] = "Blueprint: " + (first(r, "Name") or (taught[0]["n"] if taught else first(r, "Items") or "?"))
        r["c"] = place(r)
    for r in kind("offer") + kind("sabacc_offer"):
        what = "Sabacc cards" if r["k"] == "sabacc_offer" else "Wares"
        r["c"] = place(r)
        r["n"] = "%s: %s (%s)" % (what, r["c"] or "?", first(r, "Rank") or "Neutral")
    prof_name = {r["i"]: r["n"] for r in kind("profession")}
    for r in kind("family"):
        r["n"] = "%s (%s), level %s" % (first(r, "Group") or "Schematics", prof_name.get(first(r, "Profession"), "?"),
                                        first(r, "RequiredLevel") or "1")
    named = {}
    for r in kind("family"):
        named.setdefault(r["n"], []).append(r)
    for same in (v for v in named.values() if len(v) > 1):  # told apart by what they make
        for r in same:
            made = items_matching(every(r, "Match"))
            if made:
                r["n"] += ": %s%s" % (made[0]["n"], " and %d more" % (len(made) - 1) if len(made) > 1 else "")
    users = {}
    for r in kind("creature_type") + kind("bandit_type"):
        lt = first(r, "LootTable")
        if lt:
            users.setdefault(lt, []).append(r["n"])
    for r in kind("loot_table"):
        u = sorted(set(users.get(r["i"], [])))
        r["n"] = "Loot: " + (u[0] + (" and %d more" % (len(u) - 1) if len(u) > 1 else "") if u else r["i"] or "?")

    # What the placements tell a player.
    npc_town = {}  # an NPC's name -> its town's record
    for r in kind("npc"):
        if r["n"] and r["f"] in town_of_file:
            npc_town.setdefault(r["n"], town_of_file[r["f"]])
    services = {}  # a town's file -> {service type: count, "trainer": {profession ids}}
    for r in kind("service"):
        if r["f"] not in town_of_file:
            continue
        s = services.setdefault(r["f"], {})
        t = first(r, "Type") or "service"
        if t == "trainer":
            s.setdefault("trainer", set()).update(ids_of(first(r, "Profession") or ""))
        else:
            s[t] = s.get(t, 0) + 1
    for k in SERVICE_KINDS:
        for r in kind(k):
            if r["f"] in town_of_file:
                s = services.setdefault(r["f"], {})
                s[k] = s.get(k, 0) + 1
    found = {}  # creature or bandit id -> planet -> {"lairs": n, "camps": [names]}
    for r in kind("lair"):
        t, pl = first(r, "Type"), r["p"] or r["c"]
        if t and pl:
            f = found.setdefault(t, {}).setdefault(pl, {"lairs": 0, "camps": []})
            f["lairs"] += 1
    for r in kind("camp"):
        pl = r["p"] or r["c"]
        for m in set(every(r, "Member")):
            f = found.setdefault(m, {}).setdefault(pl or "?", {"lairs": 0, "camps": []})
            if r["n"] not in f["camps"]:
                f["camps"].append(r["n"])

    # Kept records: placements and file details dropped, keys made public.
    out, key_of, taken = [], {}, set()
    for r in recs:
        if r["k"] not in KINDS:
            continue
        base = "%s:%s" % (r["k"], r["i"] or slug(r["n"]))
        key = base
        if key in taken and (r["p"] or r["c"]):
            key = "%s@%s" % (base, slug(r["p"] or r["c"]))
        if key in taken:
            n = 2
            while key in taken:
                key, n = "%s~%d" % (base, n), n + 1
        taken.add(key)
        key_of[(r["f"], r["key"])] = key
        w = {"key": key, "k": r["k"], "n": r["n"],
             "v": [[k, v] for k, v in r["v"] if k not in DROP_KEYS and not PATHY.search(v)]}
        if r["i"]:
            w["i"] = r["i"]
        if r["c"]:
            w["c"] = r["c"]
        if r["p"]:
            w["p"] = r["p"]
        if r.get("ch"):
            w["ch"] = [{"k": c["k"], "v": [[k, v] for k, v in c["v"] if k not in DROP_KEYS and not PATHY.search(v)]}
                       for c in r["ch"]]
        if r.get("pk"):
            w["pk"] = (r["f"], r["pk"])
        if r["k"] in ("hub", "town"):
            s = services.get(r["f"]) if town_of_file.get(r["f"]) is r else None
            if s:
                w["svc"] = {k: sorted(v) if isinstance(v, set) else v for k, v in s.items()}
        if r["k"] in ("creature_type", "bandit_type") and r["i"] in found:
            places = found[r["i"]]
            # The same id on two planets is two records: each keeps its own planet's.
            if r["p"] in places and sum(1 for x in kind(r["k"]) if x["i"] == r["i"]) > 1:
                places = {r["p"]: places[r["p"]]}
            w["found"] = places
        out.append(w)
    for w in out:
        if "pk" in w:
            pk = key_of.get(w.pop("pk"))
            if pk:
                w["pk"] = pk
    by_key = {w["key"]: w for w in out}

    # Quartermasters' wares (hub.cpp, server.cpp): a faction's sells for Faction Points,
    # a guild's and a town's sell their [offer]s, [sabacc_offer]s and [blueprint]s.
    offers = [w for w in out if w["k"] in ("offer", "sabacc_offer", "blueprint")]
    for w, r in ((key_of[(r["f"], r["key"])], r) for r in kind("quartermaster")):
        w = by_key[w]
        fac, grp = first(r, "Faction"), first(r, "Group")
        if grp:
            wares = [o["key"] for o in offers if first(o, "Group") == grp]
        elif fac:
            fac = pond_faction(fac)
            wares = [o["key"] for o in offers if o["k"] == "blueprint" and pond_faction(first(o, "Faction") or "") == fac]
            wares += [key_of[(i["f"], i["key"])] for i in kind("item")
                      if float(first(i, "CostFactionPoints") or 0) > 0
                      and pond_faction(first(i, "Faction") or "neutral") in ("neutral", fac)]
        else:
            tid = r["f"].rsplit("/", 1)[-1][:-4]
            for t in kind("town"):
                if t["f"] == r["f"] and t["i"]:
                    tid = t["i"]
            wares = [o["key"] for o in offers if first(o, "Town") == tid]
        if wares:
            w["wares"] = wares

    return {
        "records": out,
        "stock": vendor_stock(kind("item"), kind("blueprint"), item_by_id, key_of),
        "npc": {name: key_of[(t["f"], t["key"])] for name, t in npc_town.items()},
        "alias": {**{k: v for k, v in ((tid, key_of[(t["f"], t["key"])]) for tid, t in town_by_id.items())},
                  **{k: key_of[(p["f"], p["key"])] for k, p in
                     (((first(p, "Name") or "").lower().replace(" ", ""), p) for p in kind("planet")) if k}},
    }


def pond_faction(f):
    """normalize_faction in core/src/items.cpp."""
    f = (f or "").strip().lower()
    return {"rebel": "rebellion", "alliance": "rebellion", "imp": "empire", "imperial": "empire", "rep": "republic",
            "cis": "separatists", "sep": "separatists", "separatist": "separatists"}.get(f, f or "neutral")


def vendor_stock(items, blueprints, item_by_id, key_of):
    """What each kind of vendor deals in: the server's rule (gear_vendor_sells), restated."""
    taught = set()
    for b in blueprints:
        for v in every(b, "Items"):
            for g in ids_of(v):
                rx = glob_re(g)
                taught.update(i for i in item_by_id if rx.match(i))
    kind_of = lambda r: first(r, "Kind") or "weapon"  # noqa: E731
    price = lambda r: float(first(r, "CostCredits") or 0)  # noqa: E731
    gear, garage, junk = [], [], []
    for r in items:
        if not r["i"]:
            continue
        k = key_of[(r["f"], r["key"])]
        if price(r) > 0 and kind_of(r) not in ("junk", "quest", "sabacc_card") and r["i"] not in taught:
            gear.append(k)
        if kind_of(r) == "vehicle" and price(r) > 0:
            garage.append(k)
        if kind_of(r) == "junk":
            junk.append(k)
    return {"gear_vendor": gear, "garage": garage, "junk_dealer": junk}


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--ref", default="HEAD", help="the commit whose data to show (default HEAD)")
    ap.add_argument("--worktree", action="store_true", help="read the files on disk instead (a preview)")
    ap.add_argument("--out", default=OUT)
    args = ap.parse_args()
    if args.worktree:
        files, ref = files_on_disk(), "working tree"
    else:
        ref = git("rev-parse", "--short=12", args.ref).strip()
        files = files_at(ref)
    data = build(files)
    data["ref"] = ref
    data["built"] = datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%d")
    os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
    body = json.dumps(data, ensure_ascii=False, separators=(",", ":"))
    with open(args.out, "w", encoding="utf-8", newline="\n") as f:
        f.write(body)
    print("wiki: %d records from %d files at %s -> %s (%d KB)" %
          (len(data["records"]), len(files), ref, os.path.relpath(args.out, ROOT), len(body.encode()) // 1024))


if __name__ == "__main__":
    main()
