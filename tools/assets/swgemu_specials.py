"""Which special attacks our NPC types use, from SWGEmu's mobiles
(docs/NPC_ABILITIES.md): writes each [creature_type]'s and [bandit_type]'s
Specials = (and a spitting creature's Spit =) into our spawn files.

SWGEmu (github.com/swgemu/Core3) is an emulator's own data, not Galaxies'
source; the user approved reading it (2026-12-07). Keep its checkout outside
this repo: this script only reads it, as text (never runs its Lua).

    python tools/assets/swgemu_specials.py <Core3>/MMOCoreORB/bin/scripts [--write]

Matching, in this order (the user's: SWGEmu first, then public wiki facts,
then assumptions by kind only as a last resort):
  creatures  a mobile of the same name (or file stem) among the family that
             shares our template's name (giant_kimogila for kimogila), else
             the attacks most of the family's ordinary mobiles share (quest,
             dungeon and event variants left out when others exist); a mobile
             armed with a creature spit gives its Spit.
  humanoids  a mobile of the same name, else of the longest run of its
             name's words (Corsair Gunner: corsair_*), else SWGEmu's own NPC
             skill trees for its level (creatureskills.lua's comments). Only
             the attacks its weapon could make (a pistol: marksman,
             pistoleer, bounty hunter shots; a knuckler: unarmed blows;
             force powers whatever it holds), as Galaxies' NPCs used theirs.
Attacks npc_specials.ini doesn't have are reported and left out. Without
--write it prints what it would write.
"""
import collections
import glob
import os
import re
import sys

REPO = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
HUBS = os.path.join(REPO, "game", "hubs")
SPECIAL_DIRS = ("quest/", "dungeon/", "event/", "pet/", "herald/", "space/", "misc/", "mission/")


# --- our files

def ini_sections(path):
    """[(kind, {key: value}, first line, last line)] of an ini, lines 0-based."""
    out, cur = [], None
    lines = open(path, encoding="utf-8").read().split("\n")
    for i, raw in enumerate(lines):
        line = raw.strip()
        if line.startswith("[") and line.endswith("]"):
            cur = [line[1:-1], {}, i, i]
            out.append(cur)
            continue
        if cur is None:
            continue
        if line and not line.startswith(";") and "=" in line:
            k, v = line.split("=", 1)
            cur[1][k.strip()] = v.strip()
        if line:
            cur[3] = i
    return out


def spawn_files():
    files = sorted(glob.glob(os.path.join(HUBS, "*_spawns.ini")))
    files += sorted(glob.glob(os.path.join(HUBS, "legacy", "spawns", "*.ini")))
    files.append(os.path.join(HUBS, "faction_troops.ini"))
    return [f for f in files if os.path.isfile(f)]


def catalog_ids():
    ids = set()
    for kind, kv, _a, _b in ini_sections(os.path.join(HUBS, "npc_specials.ini")):
        if kind == "npc_special":
            ids.add(kv["Id"])
            ids.update(a.strip() for a in kv.get("Also", "").split(",") if a.strip())
    return ids


# --- SWGEmu's

def lua_text(path):
    return open(path, encoding="utf-8", errors="replace").read()


def load_skills(scripts):
    trees = {}
    text = lua_text(os.path.join(scripts, "mobile", "creatureskills.lua"))
    for m in re.finditer(r"^(\w+)\s*=\s*\{(.*?)\}\s*$", text, re.M | re.S):
        trees[m.group(1)] = re.findall(r'\{"(\w+)"', m.group(2))
    return trees


def attacks_of(expr, trees):
    expr = expr.strip()
    if expr.startswith("merge("):
        out = []
        for name in re.findall(r"\w+", expr[len("merge("):]):
            out += trees.get(name, [])
        return out
    if re.fullmatch(r"\w+", expr):
        return list(trees.get(expr, []))
    return re.findall(r'\{"(\w+)"', expr)


ATTACKS = re.compile(r"(primaryAttacks|secondaryAttacks)\s*=\s*(merge\([^)]*\)|\{\s*\}|\{.*?\}\s*\}|\w+)", re.S)


def load_mobiles(scripts, trees):
    mobs = []
    for path in glob.glob(os.path.join(scripts, "mobile", "**", "*.lua"), recursive=True):
        text = lua_text(path)
        templates = re.search(r"templates\s*=\s*\{([^}]*)\}", text)
        if not templates:
            continue
        name = re.search(r'objectName\s*=\s*"@mob/creature_names:(\w+)"', text)
        custom = re.search(r'customName\s*=\s*"([^"]+)"', text)
        level = re.search(r"\blevel\s*=\s*(\d+)", text)
        weapon = re.search(r'primaryWeapon\s*=\s*"([^"]+)"', text)
        attacks = []
        for m in ATTACKS.finditer(text):
            attacks += attacks_of(m.group(2), trees)
        mobs.append({
            "file": os.path.relpath(path, os.path.join(scripts, "mobile")).replace("\\", "/"),
            "stem": os.path.splitext(os.path.basename(path))[0],
            "name": name.group(1) if name else "",
            "custom": custom.group(1) if custom else "",
            "templates": [os.path.basename(t)[:-4] for t in re.findall(r'"([^"]+\.iff)"', templates.group(1))],
            "level": int(level.group(1)) if level else 0,
            "weapon": weapon.group(1) if weapon else "",
            "attacks": attacks,
        })
    return mobs


def norm(text):
    return re.sub(r"[^a-z0-9]", "", text.lower())


def words(text):
    return [w for w in re.split(r"[^a-z0-9]+", text.lower()) if w and w != "s"]


def contains_run(haystack, run):
    return any(haystack[i:i + len(run)] == run for i in range(len(haystack) - len(run) + 1))


def same_name(mob, ours_id, ours_name):
    n = norm(ours_name)
    return mob["stem"] == ours_id or norm(mob["name"]) == n or norm(mob["custom"]) == n or norm(mob["stem"]) == n


def ordinary(mobs):
    plain = [m for m in mobs if not m["file"].startswith(SPECIAL_DIRS)]
    return plain or mobs


def consensus(mobs):
    count = collections.Counter(a for m in mobs for a in set(a for a in m["attacks"]))
    need = max(1, len(mobs) * 0.3)
    return [a for a, c in count.items() if c >= need]


def spit_of(mobs):
    count = collections.Counter()
    for m in mobs:
        w = m["weapon"]
        if "/creature/creature_spit_" in w:
            count[w.rsplit("creature_", 1)[1][:-4]] += 1
    return count.most_common(1)[0][0] if count else ""


# --- weapons: which attack families an NPC's weapon could make

FAMILIES = {
    "marksman": {"headshot", "bodyshot", "legshot", "healthshot", "actionshot", "mindshot", "overchargeshot",
                 "pointblanksingle", "pointblankarea", "fullautosingle", "diveshot", "kipupshot", "rollshot",
                 "warningshot", "suppressionfire"},
    "pistol": {"doubletap", "stoppingshot", "fanshot", "multitargetpistolshot", "disarmingshot",
               "pistolmeleedefense"},
    "carbine": {"scattershot", "fullautoarea", "burstshot", "wildshot", "chargeshot", "cripplingshot"},
    "rifle": {"strafeshot", "flushingshot", "flurryshot", "startleshot"},
    "bounty": {"firelightningsingle", "firelightningcone", "bleedingshot", "underhandshot", "eyeshot",
               "knockdownfire", "torsoshot", "confusionshot", "fastblast", "sprayshot"},
    "commando": {"flamesingle", "flamecone", "fireacidsingle", "fireacidcone"},
}


def family(attack):
    base = attack.rstrip("0123456789")
    for prefix in ("unarmed", "melee1h", "melee2h", "polearm", "saber"):
        if base.startswith(prefix):
            return prefix
    if base.startswith("force") or base == "mindblast":
        return "force"
    for fam, names in FAMILIES.items():
        if base in names:
            return fam
    return "other"


def allowed_families(weapon_id):
    w = weapon_id.lower()
    if "vibroknuckler" in w or "unarmed" in w:
        return {"unarmed", "force"}
    if "vibrolance" in w or "polearm" in w or "lance" in w:
        return {"polearm", "force"}
    if "_melee_" in w:
        return {"melee1h", "melee2h", "force"}
    kind = "pistol" if "_pistol_" in w else "carbine" if "_carbine_" in w or "sg82" in w else "rifle"
    out = {"marksman", kind, "bounty", "force"}
    if "t21" in w or "proton" in w or "flame" in w:
        out.add("commando")  # (heavy weapons: a commando's flame and acid)
    return out


def level_trees(level, weapon_id, trees):
    """SWGEmu's NPC skill trees for a level (creatureskills.lua's comments)."""
    # Its base tree for its level (marksman with a gun, brawler with a melee
    # weapon) and, past 20, the profession tree of the weapon it holds (a
    # pistol: pistoleer), as SWGEmu's generic NPCs merge theirs.
    fams = allowed_families(weapon_id)
    melee = "marksman" not in fams
    base = "novice" if level <= 10 else "mid" if level <= 15 else "master"
    names = [("brawler" if melee else "marksman") + base]
    if level > 20:
        tier = "novice" if level <= 25 else "mid" if level <= 30 else "master"
        w = weapon_id.lower()
        profession = ("tka" if "unarmed" in fams else "pikeman" if "polearm" in fams else "fencer") if melee else             "pistoleer" if "pistol" in fams else "carbineer" if "carbine" in fams else "rifleman"
        names.append(profession + tier)
        if "commando" in fams:
            names.append("commando" + tier)
    out = []
    for n in names:
        out += trees.get(n, [])
    return [a for a in out if family(a) in fams]


def ranked(attacks, known):
    """Unique by family name, the highest rank kept, those the catalog has."""
    best, unknown = {}, set()
    for a in attacks:
        base = a.rstrip("0123456789")
        if a not in known and base not in known:
            unknown.add(a)
            continue
        rank = int(a[len(base):]) if a[len(base):] else 0
        key = a if a in known and not a[len(base):] else base
        if key not in best or rank > best[key][0]:
            best[key] = (rank, a)
    return sorted(v[1] for v in best.values()), unknown


# --- matching

def match_creature(kv, mobs):
    tmpl = os.path.basename(kv.get("Template", "")).replace(".iff", "").replace("shared_", "")
    key = words(tmpl)
    fam = [m for m in mobs if any(contains_run(words(n), key) for n in [m["stem"], m["name"]] + m["templates"])]
    plain = ordinary(fam)
    exact = [m for m in plain if same_name(m, kv.get("Id", ""), kv.get("Name", ""))]
    if exact:
        return "swgemu " + exact[0]["file"], exact[0]["attacks"], spit_of(exact)
    if plain:
        return "swgemu family of %d (%s...)" % (len(plain), plain[0]["file"]), consensus(plain), spit_of(plain)
    return "none", [], ""


def match_humanoid(kv, mobs, trees):
    weapon = kv.get("Weapon", "wp_rifle_e11")
    fams = allowed_families(weapon)
    level = int(float(kv.get("Level", 0) or 0)) or 1 + 3 * (int(float(kv.get("Tier", 1))) - 1)
    pick = lambda attacks: [a for a in attacks if family(a) in fams]
    exact = [m for m in mobs if same_name(m, kv.get("Id", ""), kv.get("Name", ""))]
    if exact:
        exact = ordinary(exact)
        best = min(exact, key=lambda m: abs(m["level"] - level))
        if pick(best["attacks"]):
            return "swgemu " + best["file"], pick(best["attacks"])
    # The longest run of its name's words a family of mobiles shares (its
    # first words, its group: Corsair Gunner, corsair_*; or two or more of
    # its last). Found, that family decides: its attacks this weapon could
    # make, else (none) SWGEmu's trees for its level.
    name = words(kv.get("Name", ""))
    for k in range(len(name) - 1, 0, -1):
        for run in ([name[:k]] + ([name[-k:]] if k >= 2 else [])):
            fam = ordinary([m for m in mobs if contains_run(words(m["stem"]), run)])
            if not fam:
                continue
            attacks = pick(consensus(fam))
            if attacks:
                return "swgemu %s_* (%d)" % ("_".join(run), len(fam)), attacks
            return ("swgemu %s_* (%d, nothing for its weapon), skill trees for level %d"
                    % ("_".join(run), len(fam), level)), level_trees(level, weapon, trees)
    return "swgemu skill trees for level %d" % level, level_trees(level, weapon, trees)


# --- writing

def set_keys(path, updates):
    """updates: {section first line: {key: value or None}}; rewrites in place,
    keeping the file's line endings."""
    raw = open(path, encoding="utf-8", newline="").read()
    nl = "\r\n" if "\r\n" in raw else "\n"
    lines = raw.split(nl)
    sections = ini_sections(path)
    for kind, kv, first, last in sorted(sections, key=lambda s: -s[2]):
        if first not in updates:
            continue
        for key, value in updates[first].items():
            rx = re.compile(r"^\s*" + key + r"\s*=")
            at = [i for i in range(first + 1, last + 1) if rx.match(lines[i])]
            for i in reversed(at):
                del lines[i]
                last -= 1
            if value:
                lines.insert(last + 1, "%s = %s" % (key, value))
                last += 1
    out = nl.join(lines)
    if out != raw:
        open(path, "w", encoding="utf-8", newline="").write(out)
        return True
    return False


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    scripts = sys.argv[1]
    write = "--write" in sys.argv[2:]
    trees = load_skills(scripts)
    mobs = load_mobiles(scripts, trees)
    known = catalog_ids()
    print("SWGEmu mobiles: %d, catalog specials: %d" % (len(mobs), len(known)), file=sys.stderr)
    unknown_all = collections.Counter()
    tally = collections.Counter()
    for path in spawn_files():
        updates = {}
        for kind, kv, first, last in ini_sections(path):
            if kind == "creature_type":
                source, attacks, spit = match_creature(kv, mobs)
                specials, unknown = ranked(attacks, known)
                if spit and "creaturerangedattack" not in specials:
                    pass  # (its spit is its plain attack at range: Spit = is enough)
                updates[first] = {"Specials": ", ".join(specials) or None, "Spit": spit or None}
            elif kind == "bandit_type":
                source, attacks = match_humanoid(kv, mobs, trees)
                specials, unknown = ranked(attacks, known)
                spit = ""
                updates[first] = {"Specials": ", ".join(specials) or None}
            else:
                continue
            unknown_all.update(unknown)
            tally[source.split(" ")[0] + (" family" if "family" in source or "_*" in source else "")
                  + (" trees" if "trees" in source else "")] += 1
            print("%s\t%s\t%s\t%s%s" % (os.path.relpath(path, REPO), kv.get("Id"), source, ", ".join(specials) or "-",
                                         ("\tSpit = " + spit) if spit else ""))
        if write and set_keys(path, updates):
            print("wrote", os.path.relpath(path, REPO), file=sys.stderr)
    print("matched: %s" % dict(tally), file=sys.stderr)
    if unknown_all:
        print("not in npc_specials.ini (left out): %s" % ", ".join("%s(%d)" % kv for kv in unknown_all.most_common()),
              file=sys.stderr)


if __name__ == "__main__":
    main()
