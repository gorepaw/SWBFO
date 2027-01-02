"""What the Data Pond works out from the game's data, beyond what the files say.

  from derive import derive, load_stats
  schema = derive(records, load_stats(exe="swbfo_wiki_export.exe", game="game"))

Shared by the Data Pond (pond.py, its page) and the website's wiki
(tools/wiki/build_wiki.py, web/site/wiki/wiki.js), so both filter, sort and
show the same facts. derive() sets on every record:

  r["p"]  its planet's display name, where it has one ("Yavin 4")
  r["game"]  (creature and enemy types, from swbfo_wiki_export) {place: {"lairs": words, "camps":
          [words]}}: its lairs and camps there at their sizes in the game
  r["x"]  computed fields, {Field: value or [values]}: an item's sources and
          crafter, a creature's planets and level band, a quest's content and
          rewards, armor's share of its resistance per damage type, and (from
          swbfo_wiki_export) what each armor piece stops per damage type, ...

and returns the schema: per kind, every field's type (num, enum, list, ref,
text, coords, path), a label, the default columns, the facets a list offers and
ready-made filters (presets). Labels are written for players (the wiki shows
them); the Data Pond shows the raw keys and the label as a tooltip.

The rules restated here are the server's; keep them in step:
  crafting       core/src/crafting.cpp parse_schematics (schematic, family, blueprint, basic)
  vendor stock   gear_vendor_sells in core/src/items.cpp, _on_sale in game/ui/vendor_screen.gd
  rare drops     roll_instrument_drop / roll_jewelry_drop / roll_force_garb_drop in core/src/loot.cpp
  factions       normalize_faction in core/src/items.cpp
  companions     not restated: swbfo_wiki_export's "companions" block asks the core (companion_stats at Mk 0, V and X,
                 companion_mark_cost, egg_grade_odds ...). What an augment or a perk changes is
                 read off its own fields (effects_of), in words.
  placed foes    not restated: swbfo_wiki_export's "spawns" block loads each hub as the server does (minibosses'
                 health and XP, camps' veterans, lairs' alphas: wildlife.h make_minibosses, thin_ranged_packs,
                 thin_big_packs)
  armor numbers  not restated: swbfo_wiki_export asks the core (ItemCatalog::resolve_gear, stats_for,
                 mitigated_damage in core/src/loadout.cpp). The rule it applies: a piece gives its slot's
                 share (armor_slot_share) of its class's budget (armor_budget): general mitigation, typed
                 resistance spread by the item's Resist (the ResistX shares here), health, mobility. A hit of
                 type T keeps (1 - general) * (1 - typed T) of its damage (each capped at 90%); worn pieces'
                 shares add before that. StopsX is a piece worn alone, Standard grade, Mk 0.
"""
import json
import subprocess
import re

# ------------------------------------------------------------------ vocabulary
FACTION = {"rebel": "rebellion", "alliance": "rebellion", "imp": "empire", "imperial": "empire", "rep": "republic",
           "cis": "separatists", "sep": "separatists", "separatist": "separatists"}
ITEM_GROUP = {"weapon": "Weapons", "ammo": "Weapons", "armor": "Armor & clothing", "clothing": "Armor & clothing",
              "bodysuit": "Armor & clothing", "deflector_shield": "Armor & clothing", "jewelry": "Armor & clothing",
              "instrument": "Instruments", "enhancement": "Mods", "supply": "Consumables", "vehicle": "Vehicles & ships",
              "ship_chassis": "Vehicles & ships", "ship_part": "Vehicles & ships", "deed": "Housing", "decor": "Housing",
              "sabacc_card": "Sabacc", "junk": "Junk", "quest": "Quest items"}
EQUIP = {"weapon", "ammo", "armor", "clothing", "bodysuit", "deflector_shield", "jewelry", "instrument"}
DAMAGE_TYPES = ["laser", "ballistic", "explosive", "electro", "bio", "melee"]
# Free text: never a reference, never a facet.
PROSE = {"Description", "Text", "Summary", "Done", "Comm", "Detail", "Body", "Title", "Name", "Label", "Note", "BuffName",
         "Earns", "TimeoutText", "StartText", "WinText", "FailText", "LockedText", "MissingText", "DamageText",
         "ImmuneHint", "Effect", "CaughtText", "Support"}

# Player-facing names for the files' keys (the wiki's; the pond shows them as tooltips).
LABELS = {
    "CostCredits": "Price", "CostFactionPoints": "Faction Points", "CostTokens": "Tokens", "SellValue": "Sells for",
    "Xp": "XP", "XP": "XP", "BaseXP": "Base XP", "RequiredLevel": "Level needed", "RequiredRank": "Standing needed",
    "LootTable": "Loot", "GearChance": "Gear chance", "GearGrades": "Gear grades", "JewelryChance": "Jewelry chance",
    "CreditsMin": "Credits from", "CreditsMax": "Credits to", "JunkMin": "Junk from", "JunkMax": "Junk to",
    "MostItems": "Most items a kill", "Dungeon": "Dungeon table",
    "DamageMult": "Damage ×", "RateMult": "Fire rate ×", "RangeMult": "Range ×", "SpreadMult": "Spread ×",
    "HeatMult": "Heat ×", "ClipMult": "Clip ×", "VelocityMult": "Bolt speed ×", "SwapMult": "Swap speed ×",
    "AimSpeedMult": "Aim speed ×", "ReloadMult": "Reload ×", "ShieldMult": "Vs shields ×", "ArmorMult": "Vs armor ×", "VehicleMult": "Vs vehicles ×",
    "HeadshotMult": "Headshot ×", "TipsMult": "Tips ×", "InspireMult": "Inspiration ×", "TeamSize": "Players a side",
    "TeamSize.ctf": "Players a side (CTF)", "TeamSize.deathmatch": "Players a side (Deathmatch)",
    "Tickets.orbital": "Tickets (Orbital Assault)", "MinPlayers": "Players to start",
    "OutOfBoundsTime": "Out of bounds (s)", "VictoryTime": "Victory time (s)", "RespawnTime": "Respawn (s)",
    "AttackCooldown": "Attack every (s)", "Cooldown": "Cooldown (s)", "Duration": "Duration (s)", "BuffMinutes": "Buff (min)",
    "HealTime": "Heal time (s)", "BuildSeconds": "Build time (s)", "WalkSpeed": "Walk speed", "RunSpeed": "Run speed",
    "AggroRadius": "Aggro range", "LeashRadius": "Leash range", "AttackRange": "Attack range", "FireRange": "Fire range",
    "DropLevel": "Drops from level", "CityRank": "City rank", "DecorLimit": "Decor limit", "FactionPoints": "Faction Points",
    "RequiresAny": "Requires any of", "DoneFrom": "Turn in to", "OutputCount": "Makes", "Enhancements": "Enhancement slots",
    "ArmorClass": "Armor class", "DamageType": "Damage type", "OnHit": "On hit", "Signature": "Signature id", "SignatureText": "Signature", "Pierces": "Pierced bodies",
    "PiercedDamage": "Damage past the first ×", "Guided": "Steered (m/s)", "BoltColor": "Bolt color",
    "AmmoClass": "Ammo", "AmmoBatch": "Rounds a batch", "MeleeRange": "Melee range", "ModuleFor": "Module for",
    "MountItem": "Mount item", "BuildLevel": "Build level", "ScoreLimit": "Score limit", "SystemPoints": "System points",
    "ShieldPool": "Shield pool", "MaxPlayers": "Players", "Minutes": "Time limit (min)", "MustLive": "Must survive",
    "MaxHealth": "Health", "ForwardSpeed": "Speed", "BoostSpeed": "Boost speed", "PostName": "Command posts",
    "Garb": "Trade garb effect", "GarbLine": "Garb line", "Drop": "Drops only (Force users)",
    # computed
    "ItemGroup": "Group", "Equipment": "Equipment", "Crafted": "Crafted", "Crafter": "Crafted by", "CraftLevel": "Craft level",
    "From": "Obtained from", "Droppers": "Dropped by", "Planets": "Planets", "Planet": "Planet", "LevelBand": "Level band",
    "Lairs": "Lairs", "Camps": "Camps", "SpecialAttacks": "Special attacks", "Content": "Content", "Town": "Town",
    "Steps": "Steps", "Rewards": "Rewards", "Unlocks": "Unlocks", "ChainDepth": "Chain step", "Users": "Used by",
    "Items": "Items", "Makes": "Makes", "Profession": "Profession", "Trainers": "Trainers", "Services": "Services",
    "Quests": "Quests", "Vendors": "Vendors", "Location": "Location", "Encounters": "Encounters", "Bosses": "Bosses",
    "Dungeon": "Dungeon", "ParkName": "Themepark", "Waves": "Foes", "BossIds": "Bosses", "Set": "Set", "Resist": "Resistance", "ResistTotal": "Total resistance", "Modes": "Modes",
    # weapon stats (swbfo_wiki_export, at Standard grade, Mk 0)
    "Dps": "DPS", "SustainedDps": "Sustained DPS", "ShotDamage": "Damage", "Pellets": "Pellets",
    "DamageFar": "Damage at range", "BlastDamage": "Blast damage", "BlastRadius": "Blast radius (m)",
    "FireRate": "Shots/s", "Clip": "Clip", "ReloadTime": "Reload / cool (s)", "Range": "Range (m)",
    "HeadshotX": "Headshot ×", "CritChance": "Crit chance", "VsVehicles": "Vs vehicles ×", "VsShields": "Vs shields ×",
    "VsArmor": "Vs heavy armor ×", "HitType": "Hits as",
}
for _t in DAMAGE_TYPES:
    LABELS["Resist" + _t.title()] = "Resist " + _t + " (share)"
    LABELS["Stops" + _t.title()] = "Stops " + _t
# companions (docs/COMPANIONS.md; the stats at Mk V and X are Standard grade, Balanced, no augments or perks)
LABELS.update({"Job": "Job", "Handler": "Handler profession", "Tactical": "Can go into matches",
               "HealthV": "Health at Mk V", "HealthX": "Health at Mk X", "DpsV": "DPS at Mk V", "DpsX": "DPS at Mk X",
               "Pulse": "Healing a pulse", "PulseV": "Healing a pulse at Mk V", "PulseX": "Healing a pulse at Mk X",
               "Fits": "Fits", "Theme": "Theme", "Effects": "Effects", "Automatic": "Acts on its own", "Mk": "Mk",
               "MkName": "Mk"})
# foes as they stand in the game (swbfo_wiki_export's "spawns"), where that differs from the file
LABELS.update({"Miniboss": "Miniboss", "GameHealth": "Health in game", "GameXp": "XP in game",
               "SignatureAttack": "Signature attack", "MinibossDamage": "Miniboss damage ×"})
# creatures' remains (docs/MATERIALS.md: a resource-tree type each, and how much of it)
LABELS.update({"Meat": "Meat", "MeatAmount": "Meat harvested", "Hide": "Hide", "HideAmount": "Hide harvested",
               "Bone": "Bone", "BoneAmount": "Bone harvested"})
# armor stats (swbfo_wiki_export, worn alone, Standard grade, Mk 0)
LABELS.update({"StopsAny": "Stops any damage", "HealthBonus": "Health bonus", "RunSpeedChange": "Run speed",
               "SprintChange": "Sprint speed", "StaminaChange": "Stamina regen"})

# Per kind: default columns, the facets its list offers (others are added by type), presets.
# Planet is never a facet: both pages filter by planet (r.p) with a select of their own.
KINDS = {
    "item": {
        "cols": ["Kind", "Slot", "Faction", "CostCredits", "From", "Crafter"],
        # a weapons-only list (kind:weapon) reads better with: Archetype, Dps, SustainedDps, ShotDamage, FireRate, Range
        "weapon_cols": ["Archetype", "HitType", "Dps", "SustainedDps", "ShotDamage", "FireRate", "Range", "Clip"],
        # (the Resist<Type> shares stay as fields, but no longer columns: Stops<Type> says what they come to)
        "armor_cols": ["Slot", "ArmorClass"] + ["Stops" + t.title() for t in DAMAGE_TYPES] + ["HealthBonus"],
        "facets": ["ItemGroup", "Kind", "Slot", "Faction", "From", "Crafted", "Crafter", "Archetype", "ArmorClass", "DamageType", "Equipment", "CostCredits", "CraftLevel", "Garb", "GarbLine"],
        "presets": [["Everything", ""], ["Weapons", "kind:weapon"], ["Armor", "kind:armor"], ["Clothing", "kind:clothing"],
                    ["Jewelry", "kind:jewelry"], ["Consumables", "kind:supply"], ["Vehicles & ships", "itemgroup:\"Vehicles & ships\""],
                    ["Decor", "kind:decor"], ["Craftable", "crafted:yes,basic,blueprint"], ["Sold by vendors", "from:vendor"],
                    ["Drops", "from:drop,\"rare drop\""], ["Quest rewards", "from:\"quest reward\""]],
    },
    "quest": {
        "cols": ["Level", "Content", "Planet", "Town", "Giver", "Xp", "Credits", "Rewards"],
        "facets": ["Content", "Town", "LevelBand", "Rewards", "Park", "Repeatable", "Level", "Steps"],
        "presets": [["All", ""], ["Getting Started", "content:\"Getting Started\""], ["Legacy", "content:Legacy"],
                    ["Themeparks", "content:Themepark"], ["Dungeons", "content:Dungeon"], ["Town quests", "content:Town"],
                    ["Item rewards", "rewards:item,choice"], ["Repeatable", "repeatable:yes"]],
    },
    "creature_type": {
        "cols": ["Level", "Planets", "Tier", "Behavior", "Health", "Damage", "SpecialAttacks"],
        "facets": ["LevelBand", "Planets", "Tier", "Behavior", "Content", "SpecialAttacks", "Boss", "Miniboss", "Level", "Health"],
        "presets": [["All", ""], ["Bosses", "boss:yes"], ["Minibosses", "miniboss:yes"], ["Aggressive", "behavior:aggressive"], ["Levels 1–20", "level<=20"]],
    },
    "bandit_type": {
        "cols": ["Level", "Gang", "Planets", "Tier", "Difficulty", "Health", "Weapon"],
        "facets": ["Planets", "LevelBand", "Gang", "Tier", "Difficulty", "Content", "Boss", "Miniboss", "Faction", "Level", "Health"],
        "presets": [["All", ""], ["Bosses", "boss:yes"], ["Minibosses", "miniboss:yes"], ["Dungeons", "content:Dungeon"], ["Legacy", "content:Legacy"],
                    ["Themeparks", "content:Themepark"]],
    },
    "loot_table": {"cols": ["Users", "CreditsMin", "CreditsMax", "GearChance", "Items"],
                   "facets": ["GearChance", "JewelryChance", "CreditsMax", "Items"]},
    "profession": {"cols": ["Category", "Wave", "Trainers", "Earns"], "facets": ["Category", "Wave"]},
    "perk": {"cols": ["Profession", "Level", "Choice", "Description"], "facets": ["Profession", "Level", "Choice"]},
    "ability": {"cols": ["Profession", "Level", "Target", "Cooldown", "Description"], "facets": ["Profession", "Level", "Target", "Cooldown"]},
    "schematic": {"cols": ["Profession", "RequiredLevel", "Output", "Group", "BaseXP"], "facets": ["Profession", "RequiredLevel", "Group", "Enhancements"]},
    "family": {"cols": ["Profession", "Kind", "RequiredLevel", "Group", "Makes"], "facets": ["Profession", "Kind", "RequiredLevel", "Group"]},
    "resource": {"cols": ["Category", "Profession", "Quality"], "facets": ["Category", "Profession"]},
    "class": {"cols": ["Category", "Kind", "Quality", "Planet"], "facets": ["Category", "Quality"]},
    "structure": {"cols": ["Kind", "Style", "Lots", "Maintenance", "CityRank", "Function"],
                  "facets": ["Kind", "Style", "Lots", "CityRank", "Function", "Maintenance"]},
    "companion": {"cols": ["Kind", "Job", "Tier", "Level", "Health", "Dps", "HealthX", "DpsX"],
                  "facets": ["Kind", "Job", "Tier", "Handler", "Tactical", "Mountable", "Level", "Health"],
                  "presets": [["All", ""], ["Creatures", "kind:creature"], ["Droids", "kind:droid"],
                              ["Can go into matches", "tactical:yes"], ["Mounts", "mountable:true"], ["Medics", "job:Heals"],
                              ["Scouts", "job:Scouts"]]},
    "companion_augment": {"cols": ["Fits", "Profession", "Level", "Effects"], "facets": ["Fits", "Profession", "Level"], "exact_facets": True,
                          "presets": [["All", ""], ["Creatures", "fits:creature"], ["Droids", "fits:droid"]]},
    "companion_perk": {"cols": ["Mk", "Theme", "Effects", "Description"], "facets": ["Mk", "Theme", "Automatic"], "exact_facets": True,
                       "presets": [["All", ""], ["Assault", "theme:Assault"], ["Guardian", "theme:Guardian"],
                                   ["Cunning", "theme:Cunning"], ["Act on their own", "automatic:yes"]]},
    "battlefield": {"cols": ["Modes", "Planet", "TeamSize", "Tickets", "Attacker"], "facets": ["Modes", "TeamSize", "Attacker"]},
    "town": {"cols": ["Planet", "Trainers", "Services", "Quests", "Vendors"], "facets": ["Services", "Trainers"]},
    "hub": {"cols": ["Planet", "Trainers", "Services", "Quests", "Vendors"], "facets": ["Services", "Trainers"]},
    "site": {"cols": ["Planet", "Content", "Location"], "facets": ["Content"]},
    "npc": {"cols": ["Town", "Planet", "Quests"], "facets": ["Town"]},
    "npc_special": {"cols": ["Delivery", "Damage", "Cooldown", "Users"], "facets": ["Delivery", "DamageType"]},
    "instance": {"cols": ["Planet", "MaxPlayers", "Minutes", "Encounters", "Bosses"], "facets": []},
    "encounter": {"cols": ["Dungeon", "Bosses"], "facets": ["Dungeon"]},
    "vendor": {"cols": ["Type", "Town", "Planet"], "facets": ["Type"]},
    "quartermaster": {"cols": ["Faction", "Group", "Town", "Planet"], "facets": ["Faction", "Group"]},
    "blueprint": {"cols": ["Rank", "Cost", "Faction", "Town", "Drop", "Items"], "facets": ["Rank", "Faction", "Group", "Drop"]},
    "dye": {"cols": ["Color", "Faction", "CostFactionPoints"], "facets": ["Faction", "Neutral"]},
}

# ------------------------------------------------------------------ helpers
NUM = re.compile(r"^-?\d+(\.\d+)?$")
COORDS = re.compile(r"^-?\d+(\.\d+)?(\s+-?\d+(\.\d+)?){1,3}$")
PATHY = re.compile(r"^\S*/\S*$|\.(ini|iff|gltf|glb|png|tga|dds|wav|ogg|prt|pal)\b")


def first(r, *keys):
    for k in keys:
        for kk, v in r["v"]:
            if kk == k and v:
                return v
    return None


def every(r, key):
    return [v for k, v in r["v"] if k == key]


def norm_path(rel_file, path):
    """A path written in a data file, relative to that file, as a path under game/."""
    parts = rel_file.split("/")[:-1]
    for seg in path.replace("\\", "/").split("/"):
        if seg == "..":
            if parts:
                parts.pop()
        elif seg and seg != ".":
            parts.append(seg)
    return "/".join(parts)


def tokens(s):
    return [t for t in re.split(r"[\s,]+", s or "") if t]


def fnum(s, default=0.0):
    try:
        return float(s)
    except (TypeError, ValueError):
        return default


def faction(f):
    f = (f or "neutral").strip().lower()
    return FACTION.get(f, f)


def glob_test(globs):
    """A test for ids matching any of the globs (id_glob_match in core/src/items.cpp)."""
    exact = {g.lower() for g in globs if g and "*" not in g}
    wild = [g for g in globs if g and "*" in g]
    rx = re.compile("|".join("(?:%s)" % ".*".join(re.escape(p) for p in g.split("*")) for g in wild) + r"\Z", re.I) if wild else None
    return lambda s: (s or "").lower() in exact or bool(rx and rx.match(s or ""))


def glob_items(globs, items, item_by_id):
    """The items a list of ids and globs names, quickly when it names no globs."""
    if not any("*" in g for g in globs):
        return [item_by_id[g] for g in globs if g in item_by_id]
    t = glob_test(globs)
    return [x for x in items if t(x["i"])]


def band(level):
    lv = int(fnum(level, -1))
    if lv < 1:
        return None
    lo = (lv - 1) // 10 * 10 + 1
    return "%d–%d" % (lo, lo + 9)


# Themeparks by their Park id (docs/THEMEPARKS.md).
PARKS = {"jabba": "Jabba's Palace", "nym": "Nym's Stronghold", "meatlump": "The Meatlump Hideout",
         "imperial": "The Imperial storyline", "rebel": "The Rebel storyline", "marauder": "The Marauders",
         "witches": "The Witches of Dathomir", "quarantine": "The Quarantine Zone",
         "quarantine_prologue": "The Quarantine Zone: prologue", "hot": "Hero of Tatooine",
         "hot_honor": "Hero of Tatooine: honor", "hot_intellect": "Hero of Tatooine: intellect",
         "coa_rebel": "The Cries of Alderaan (Rebel)", "coa_imperial": "The Cries of Alderaan (Imperial)",
         "bestine_museum": "The Bestine Museum", "om_aynat": "Om Aynat's collection", "warren": "The Warren",
         "krayt_skull_borvo": "The Krayt Skull (Borvo)", "krayt_skull_huff": "The Krayt Skull (Huff Darklighter)",
         "racing": "Racing", "royal_kidnapping": "The Royal Kidnapping", "zicx": "The Zicx Bug Bomb",
         "pellaeon": "Captain Pellaeon", "garm_bel_iblis": "Garm Bel Iblis", "corran_horn": "Corran Horn",
         "hal_horn": "Hal Horn", "talon_karrde": "Talon Karrde", "bestine_election": "The Bestine Election",
         "life_day": "Life Day"}
# Dungeon quest files with no instance of their own (open-world dungeons, shared names).
DUNGEON_FILES = {"corellian_corvette": "Corellian Corvette", "geonosian_lab": "Geonosian Bio-Lab",
                 "death_watch_bunker": "Death Watch Bunker", "echo_base": "The Battle of Echo Base"}

# Words in Galaxies' special-attack ids ("fullautosingle1", "pointblankarea"), longest first.
WORDS = sorted("""full auto single area point blank body head leg mind health action over charge suppression
fire kip up roll dive warning shot attack intimidation knockdown blind stun dizzy creature ranged melee
power strike flurry lunge spin sweep burst cripple disarm poison disease bleed fast slow heavy light
mount strafe cover sniper rapid trip tumble posture sure center mass eye spray wild flame acid saber
throw slash combo smash crush bite claw""".split(), key=len, reverse=True)


def words(ident):
    """An id run together, split into words: "fullautosingle1" -> "Full Auto Single"."""
    s, out = re.sub(r"\d+$", "", ident.lower()).replace("_", ""), []
    while s:
        w = next((w for w in WORDS if s.startswith(w)), None)
        if not w:
            return title(ident if not out else " ".join(out) + " " + s)
        out.append(w)
        s = s[len(w):]
    return " ".join(x.title() for x in out)


def title(s):
    return (s or "").replace("_", " ").strip().title()


def add(m, k, v):
    m.setdefault(k, []).append(v)


# ------------------------------------------------------------------ foes in the game
def plural(n, word):
    return "%d %s%s" % (n, word, "" if n == 1 else "s")


def game_places(mine):
    """One type's lairs and camps in each place, in words. `mine`: {place: [the export's entries]}."""
    out = {}
    for place, spawns in mine.items():
        i = spawns["id"]
        lairs, camps = {}, {}
        for lair in spawns["lairs"]:
            if lair["type"] == i:
                k = (lair["count"], lair["alphas"])
                lairs[k] = lairs.get(k, 0) + 1
        for camp in spawns["camps"]:
            if i in camp["members"]:
                k = (camp["name"], *camp["members"][i])
                camps[k] = camps.get(k, 0) + 1
        out[place] = {
            "lairs": "; ".join(
                "%s of %d%s" % (plural(n, "lair"), count,
                                ", %s%s" % (plural(alphas, "Alpha"), " each" if n > 1 else "") if alphas else "")
                for (count, alphas), n in sorted(lairs.items(), key=lambda e: (-e[0][0], -e[0][1]))),
            "camps": ["%s%s: %d%s" % ("%d × " % n if n > 1 else "", name, bodies,
                                      " (%s)" % plural(veterans, "veteran") if veterans else "")
                      for (name, bodies, veterans), n in sorted(camps.items())],
            "n": (sum(lairs.values()), sum(camps.values())),
        }
    return out


def add_game_foes(foes, special_name, special_users):
    """Each creature's and enemy's health, XP, miniboss signature and camps as the game stands them up."""
    if not SPAWNS:
        return
    at = {}  # type id -> {place: its spawns}
    for spawns in SPAWNS:
        for i in spawns["types"]:
            at.setdefault(i, {})[spawns["place"]] = {**spawns, "id": i}
    records = {}
    for r in foes:
        records.setdefault(r["i"], []).append(r)
    for r in foes:
        mine = dict(at.get(r["i"], {}))
        same = records[r["i"]]
        if len(same) > 1:  # one id on two planets: each record keeps its own places
            if r["p"] in mine:
                mine = {r["p"]: mine[r["p"]]}
            else:
                for other in same:
                    mine.pop(other["p"], None)
        x = r["x"]
        x["Miniboss"] = "no"
        if not mine:
            continue
        stats = [s["types"][r["i"]] for s in mine.values()]
        for field, key, written in (("GameHealth", "health", "Health"), ("GameXp", "xp", "Xp")):
            values = sorted({t[key] for t in stats})
            was = first(r, written)
            if len(values) > 1:
                x[field] = "%d–%d" % (values[0], values[-1])
            elif was is None or not NUM.match(was) or round(float(was)) != values[0]:
                x[field] = values[0]
        boss = next((t for t in stats if t["miniboss"]), None)
        if boss:
            x["Miniboss"] = x["Boss"] = "yes"
            x["MinibossDamage"] = boss["damage"]
            x["SignatureAttack"] = special_name.get(boss["signature"]) or words(boss["signature"])
            x["SpecialAttacks"] = sorted(set(x.get("SpecialAttacks", [])) | {x["SignatureAttack"]})
            special_users.setdefault(boss["signature"], set()).add(r["n"])
        r["game"] = game_places(mine)
        x["Planets"] = sorted(set(x["Planets"]) | {p for p, s in mine.items() if not s["instance"]})
        x["Lairs"] = sum(g["n"][0] for g in r["game"].values())
        x["Camps"] = sum(g["n"][1] for g in r["game"].values())


# ------------------------------------------------------------------ the work
def derive(records, stats=None):
    by_kind = {}
    for r in records:
        by_kind.setdefault(r["k"], []).append(r)
        r["x"] = {}
    kind = lambda k: by_kind.get(k, [])  # noqa: E731

    # Planets: an id ("yavin4") -> its display name ("Yavin 4").
    pname = {}
    for p in kind("planet"):
        n = first(p, "Name")
        if n:
            pname[n.lower().replace(" ", "")] = n
    def planet_name(s):  # noqa: E306
        if not s:
            return None
        return pname.get(str(s).lower().replace(" ", "").replace("_", ""))
    ids = sorted(pname, key=len, reverse=True)

    # A planet's hub file (galaxy.ini's Hub) and every file that hub names (its towns, quests,
    # spawns, loot) are on that planet.
    file_planet = {}
    hub_files = {}
    for r in kind("hub"):
        hub_files.setdefault(r["f"], []).append(r)
    for p in kind("planet"):
        hub = first(p, "Hub")
        if not hub:
            continue
        hf = norm_path(p["f"], hub)
        file_planet[hf] = first(p, "Name")
        for h in hub_files.get(hf, []):
            for k, v in h["v"]:
                for part in v.split(","):
                    part = part.strip()
                    if part.endswith(".ini"):
                        file_planet.setdefault(norm_path(hf, part), first(p, "Name"))

    def planet_of_file(f):
        if f in file_planet:
            return file_planet[f]
        base = f.rsplit("/", 1)[-1][:-4]
        for p in ids:
            if base == p or base.startswith(p + "_"):
                return pname[p]
        return None

    # Towns by file, and each record's planet.
    town_of_file = {}
    for r in kind("hub") + kind("town"):
        town_of_file.setdefault(r["f"], r)
    instances = {}
    for r in kind("instance"):
        hub = first(r, "Hub") or ""
        base = hub.rsplit("/", 1)[-1][:-4] if hub.endswith(".ini") else r["i"]
        ex = first(r, "Exit") or ""
        instances[base] = r
        r["p"] = planet_name(ex.split()[0] if ex else None) or (planet_name(ex.rsplit(" ", 2)[0]) if ex else None)
    for r in records:
        if r["k"] == "instance" or r.get("src") == "imported":  # Battlefront II's maps hold no planets
            r.setdefault("p", None)
            continue
        p = planet_name(first(r, "Planet")) if r["k"] != "class" else None
        p = p or planet_of_file(r["f"])
        if not p and r["k"] == "planet":
            p = first(r, "Name")
        if not p and r.get("c"):
            p = planet_name(r["c"])
        if not p:
            base = r["f"].rsplit("/", 1)[-1][:-4]
            inst = instances.get(base)
            p = inst.get("p") if inst else None
        r["p"] = p
        if p and r["k"] not in ("planet",):
            r["x"]["Planet"] = p
        t = town_of_file.get(r["f"])
        if t is not None and t is not r and r["k"] not in ("hub",):
            r["x"]["Town"] = t["n"]

    items = [r for r in kind("item") if r["i"]]
    item_by_id = {r["i"]: r for r in items}
    item_kind = lambda x: first(x, "Kind") or "weapon"  # noqa: E731

    # ---- signatures: what an award, hero or unit weapon alone does, in words (docs/WEAPONS.md)
    signatures = {r["i"]: r for r in kind("signature") if r["i"]}
    for r in items:
        s = signatures.get(first(r, "Signature") or "")
        if s:
            r["x"]["SignatureText"] = "%s: %s" % (first(s, "Name") or s["i"], first(s, "Description") or "")

    # ---- crafting: what makes each item (core/src/crafting.cpp parse_schematics)
    def teach(recs):
        m = {}
        for b in recs:
            for x in glob_items([g for v in every(b, "Items") for g in tokens(v)], items, item_by_id):
                m.setdefault(x["i"], []).append(b)
        return m
    taught, basic = teach(kind("blueprint")), teach(kind("basic"))
    craft = {}

    def made(x, by, blueprint):
        craft[x["i"]] = {"by": by, "prof": first(by, "Profession") or "weaponsmith",
                         "level": int(fnum(first(by, "RequiredLevel"), 1)) or 1,
                         "blueprint": bool(blueprint) and x["i"] not in basic, "basic": x["i"] in basic,
                         "taught": taught.get(x["i"], [])}
    for s in kind("schematic"):
        x = item_by_id.get(first(s, "Output") or "")
        if x and x["i"] not in craft:
            made(x, s, first(s, "Blueprint") == "yes")
    family_makes = {}
    for f in kind("family"):
        k = first(f, "Kind")
        arch, cls, slots = tokens(first(f, "Archetype")), tokens(first(f, "ArmorClass")), tokens(first(f, "ItemSlot"))
        match = tokens(first(f, "Match"))
        in_match, excluded = glob_test(match), glob_test(tokens(first(f, "Exclude")))
        bp_match = glob_test(tokens(first(f, "BlueprintMatch")))
        facs, bp = tokens(first(f, "Faction") or "neutral"), first(f, "Blueprint") == "yes"
        for x in items:
            xk = item_kind(x)
            if xk != k or x["i"] in craft:
                continue
            if arch and (first(x, "Archetype") or "rifle_auto") not in arch:
                continue
            if cls and (first(x, "ArmorClass") or "medium" if xk == "armor" else "") not in cls:
                continue
            if slots and (first(x, "Slot") or "") not in slots:
                continue
            if match and not in_match(x["i"]):
                continue
            if excluded(x["i"]):
                continue
            if "any" not in facs and faction(first(x, "Faction")) not in facs:
                continue
            made(x, f, bp or bp_match(x["i"]))
            family_makes.setdefault(id(f), []).append(x["i"])
    prof_name = {r["i"]: r["n"] for r in kind("profession") if r["i"]}
    pn = lambda p: prof_name.get(p, title(p))  # noqa: E731

    # ---- where each item comes from
    src = {}
    drops = {}  # item id -> loot table ids
    for t in kind("loot_table"):
        for k in ("Gear", "Junk", "Rare"):
            for v in every(t, k):
                iid = (v.split() or [""])[0]
                drops.setdefault(iid, set()).add(t["i"])
    table_users = {}
    for c in kind("creature_type") + kind("bandit_type"):
        lt = first(c, "LootTable")
        if lt:
            table_users.setdefault(lt, set()).add(c["n"])
    for t in kind("container"):
        lt = first(t, "Loot")
        if lt:
            table_users.setdefault(lt, set()).add(t["n"])
        for v in every(t, "Item"):
            for iid in tokens(v):
                add(src, iid, "chest")
    for q in kind("quest"):
        for k in ("Item", "Choice"):
            for v in every(q, k):
                add(src, (v.split() or [""])[0], "quest reward")
        for c in q.get("ch") or []:
            for v in every(c, "Gives"):
                for iid in tokens(v):
                    if iid in item_by_id:
                        add(src, iid, "quest step")
    for o in kind("offer") + kind("sabacc_offer"):
        for x in glob_items([g for k in ("Items", "Cards") for v in every(o, k) for g in tokens(v)], items, item_by_id):
            add(src, x["i"], "city offer")
    for f in kind("forge"):
        for v in every(f, "Recipe"):
            parts = v.split()
            if len(parts) >= 2:
                add(src, parts[-1], "forge")
    has_vendor = {first(v, "Type") or "gear_vendor" for v in kind("vendor")}
    set_name = {r["i"]: r["n"] for r in kind("set") if r["i"]}
    gear_stock, garage_stock, junk_buy = [], [], []
    for x in items:
        xk, price = item_kind(x), fnum(first(x, "CostCredits"))
        s = set(src.get(x["i"], []))
        c = craft.get(x["i"])
        if c and (not c["blueprint"] or c["taught"]):
            s.add("crafted")
        # (A faction chassis costs Credits as well as Faction Points: a quartermaster's, not a vendor's.)
        # (A quartermaster's ware, Quartermaster = yes, is its faction quartermaster's alone.)
        qm_ware = (first(x, "Quartermaster") or "").lower() == "yes"
        if price > 0 and xk not in ("junk", "quest", "sabacc_card") and x["i"] not in taught and \
                fnum(first(x, "CostFactionPoints")) <= 0 and not qm_ware:
            gear_stock.append(x)
            if "gear_vendor" in has_vendor:
                s.add("vendor")
        if xk == "vehicle" and price > 0:
            garage_stock.append(x)
            if "garage" in has_vendor:
                s.add("vendor")
        if xk == "junk":
            junk_buy.append(x)
        if x["i"] in drops:
            s.add("drop")
        if fnum(first(x, "CostFactionPoints")) > 0 or qm_ware:
            s.add("quartermaster")
        if first(x, "CostTokens"):
            s.add("token vendor")
        if xk in ("instrument", "jewelry") and fnum(first(x, "DropLevel")) > 0:
            s.add("rare drop")
        g = x["x"]
        g["ItemGroup"] = ITEM_GROUP.get(xk, "Other")
        g["Equipment"] = "yes" if xk in EQUIP else "no"
        g["Crafted"] = "no" if not c else "basic" if c["basic"] else ("blueprint" if c["taught"] else "untaught blueprint") if c["blueprint"] else "yes"
        if c:
            g["Crafter"] = pn(c["prof"])
            g["CraftLevel"] = c["level"]
        g["From"] = sorted(s) or ["none"]
        if first(x, "Set"):
            g["Set"] = set_name.get(first(x, "Set"), title(first(x, "Set")))
        users = sorted({u for t in drops.get(x["i"], ()) for u in table_users.get(t, ())})
        if users:
            g["Droppers"] = len(users)
        res = {}
        for v in every(x, "Resist"):
            for part in v.split(","):
                if ":" in part:
                    a, b = part.split(":", 1)
                    res[a.strip().lower()] = fnum(b)
        if res:
            for t in DAMAGE_TYPES:
                if t in res:
                    g["Resist" + t.title()] = res[t]
            g["ResistTotal"] = round(sum(res.values()), 3)
    stock = {"gear_vendor": [x["i"] for x in gear_stock], "garage": [x["i"] for x in garage_stock],
             "junk_dealer": [x["i"] for x in junk_buy]}

    # ---- crafting records
    for f in kind("family"):
        f["x"]["Makes"] = len(family_makes.get(id(f), []))
        f["x"]["Profession"] = pn(first(f, "Profession") or "weaponsmith")
    for s in kind("schematic"):
        s["x"]["Profession"] = pn(first(s, "Profession") or "weaponsmith")
    for r in kind("perk"):
        parent = r.get("pk")
        pr = next((p for p in kind("profession") if p["key"] == parent), None) if parent else None
        if pr:
            r["x"]["Profession"] = pr["n"]
    for r in kind("ability"):
        if first(r, "Profession"):
            r["x"]["Profession"] = pn(first(r, "Profession"))

    # ---- creatures and enemies
    special_name = {r["i"]: r["n"] for r in kind("npc_special") if r["i"]}
    special_users = {}
    found = {}  # id -> {planet: {"lairs": n, "camps": n}}
    for r in kind("lair"):
        t = first(r, "Type")
        if t:
            f = found.setdefault(t, {}).setdefault(r["p"] or "?", {"lairs": 0, "camps": 0})
            f["lairs"] += 1
    for r in kind("camp"):
        for m in set(every(r, "Member")):
            f = found.setdefault(m, {}).setdefault(r["p"] or "?", {"lairs": 0, "camps": 0})
            f["camps"] += 1
    for r in kind("encounter"):
        for k in ("Boss", "Wave", "Ward"):
            for v in every(r, k):
                for tok in v.split():
                    if tok not in ("start", "to") and not NUM.match(tok):
                        found.setdefault(tok, {}).setdefault(r["p"] or "?", {"lairs": 0, "camps": 0})
                        break
    for r in kind("creature_type") + kind("bandit_type"):
        g = r["x"]
        places = dict(found.get(r["i"], {}))
        same = [y for y in kind(r["k"]) if y["i"] == r["i"]]
        if len(same) > 1 and r["p"] in places:  # one id on two planets: each keeps its own
            places = {r["p"]: places[r["p"]]}
        planets = sorted(p for p in places if p != "?") or ([r["p"]] if r["p"] else [])
        g["Planets"] = planets
        g["Lairs"] = sum(f["lairs"] for f in places.values())
        g["Camps"] = sum(f["camps"] for f in places.values())
        g["LevelBand"] = band(first(r, "Level"))
        g["Boss"] = "yes" if (first(r, "Boss") or "").lower() in ("yes", "true", "1") else "no"
        sp = tokens(first(r, "Specials"))
        if sp:
            g["SpecialAttacks"] = sorted({special_name.get(s) or words(s) for s in sp})
            for s in sp:
                special_users.setdefault(s, set()).add(r["n"])
        g["Content"] = content_of(r["f"])
        r["found"] = {p: f for p, f in places.items() if p != "?"}
    add_game_foes(kind("creature_type") + kind("bandit_type"), special_name, special_users)
    for r in kind("npc_special"):
        r["x"]["Users"] = len(special_users.get(r["i"], ()))
    for t in kind("loot_table"):
        t["x"]["Users"] = len(table_users.get(t["i"], ()))
        t["x"]["Items"] = len({(v.split() or [""])[0] for k in ("Gear", "Junk", "Rare") for v in every(t, k)})

    # ---- quests
    npc_town = {}
    for r in kind("npc"):
        t = town_of_file.get(r["f"])
        if r["n"] and t is not None:
            npc_town.setdefault(r["n"], t)
    by_qid = {q["i"]: q for q in kind("quest") if q["i"]}
    unlocks = {}
    for q in kind("quest"):
        for k in ("Requires", "RequiresAny"):
            for v in every(q, k):
                for t in tokens(v):
                    unlocks.setdefault(t, []).append(q["i"])
    depth_memo = {}

    def depth(qid, seen=()):
        if qid in depth_memo:
            return depth_memo[qid]
        q = by_qid.get(qid)
        reqs = [t for v in every(q, "Requires") for t in tokens(v) if t in by_qid and t not in seen] if q else []
        d = 1 + max((depth(t, seen + (qid,)) for t in reqs), default=0)
        depth_memo[qid] = d
        return d
    quests_by_town = {}
    for q in kind("quest"):
        g = q["x"]
        g["Content"] = content_of(q["f"], first(q, "Line"), first(q, "Park"), "Town")
        giver = first(q, "Giver")
        t = npc_town.get(giver) if giver else None
        if t is not None:
            g["Town"] = t["n"]
            quests_by_town.setdefault(id(t), []).append(q)
            if not q["p"]:
                q["p"] = t.get("p")
                g["Planet"] = q["p"]
        g["Steps"] = sum(1 for c in q.get("ch") or [] if c["k"] == "step")
        rw = []
        for k, name in (("Credits", "credits"), ("Xp", "xp"), ("Item", "item"), ("Choice", "choice"),
                        ("FactionPoints", "faction points"), ("Reputation", "standing"), ("Standing", "standing"),
                        ("Badge", "badge"), ("Buff", "buff"), ("Rank", "rank"), ("Grant", "grant"), ("Collection", "collection")):
            if every(q, k) and name not in rw:
                rw.append(name)
        g["Rewards"] = rw or ["none"]
        g["LevelBand"] = band(first(q, "Level"))
        if first(q, "Park"):
            g["ParkName"] = PARKS.get(first(q, "Park"), title(first(q, "Park")))
        if q["f"].startswith("hubs/dungeons/quests/"):
            base = q["f"].rsplit("/", 1)[-1][:-4]
            inst = instances.get(base)
            g["Dungeon"] = DUNGEON_FILES.get(base) or (inst["n"] if inst else title(base))
        g["Repeatable"] = "yes" if (first(q, "Repeatable") or "").lower() in ("yes", "true", "1") else "no"
        g["Unlocks"] = len(unlocks.get(q["i"], []))
        if q["i"]:
            g["ChainDepth"] = depth(q["i"])

    # ---- towns, NPCs, places
    svc = {}
    for r in kind("service"):
        t = town_of_file.get(r["f"])
        if t is None:
            continue
        s = svc.setdefault(id(t), {"trainers": set(), "services": set()})
        ty = first(r, "Type") or "service"
        if ty == "trainer":
            s["trainers"].update(pn(p) for p in tokens(first(r, "Profession")))
        else:
            s["services"].add(title(ty))
    for k in ("mission_terminal", "recruiter", "workbench", "vendor", "quartermaster"):
        for r in kind(k):
            t = town_of_file.get(r["f"])
            if t is not None:
                svc.setdefault(id(t), {"trainers": set(), "services": set()})["services"].add(
                    {"recruiter": "War Terminal", "mission_terminal": "Mission Terminal", "workbench": "Workbench",
                     "vendor": "Vendor", "quartermaster": "Quartermaster"}[k])
    vendors_in = {}
    for r in kind("vendor") + kind("quartermaster"):
        t = town_of_file.get(r["f"])
        if t is not None:
            vendors_in[id(t)] = vendors_in.get(id(t), 0) + 1
    for t in kind("hub") + kind("town"):
        s = svc.get(id(t), {"trainers": set(), "services": set()})
        t["x"]["Trainers"] = sorted(s["trainers"])
        t["x"]["Services"] = sorted(s["services"])
        t["x"]["Quests"] = len(quests_by_town.get(id(t), []))
        t["x"]["Vendors"] = vendors_in.get(id(t), 0)
    gives = {}
    for q in kind("quest"):
        g = first(q, "Giver")
        if g:
            gives[g] = gives.get(g, 0) + 1
    for r in kind("npc"):
        r["x"]["Quests"] = gives.get(r["n"], 0)
    for r in kind("site"):
        a = (first(r, "Area") or "").split()
        if len(a) >= 2:
            r["x"]["Location"] = "%d, %d" % (round(fnum(a[0])), round(fnum(a[1])))
        r["x"]["Content"] = content_of(r["f"])

    # ---- dungeons
    for r in kind("encounter"):
        base = r["f"].rsplit("/", 1)[-1][:-4]
        inst = instances.get(base)
        r["x"]["Dungeon"] = inst["n"] if inst else title(base)
        r["x"]["Bosses"] = len(every(r, "Boss"))
        # Who comes: "<foe id> <count>" (a wave's phase and the spots dropped).
        waves = []
        for v in every(r, "Wave") + every(r, "Ward"):
            t = [x for x in v.split() if not NUM.match(x) and x not in ("to",)]
            nums = [x for x in v.split() if NUM.match(x)]
            if len(t) >= 2:
                waves.append("%s %s" % (t[1], nums[0] if nums else "1"))
        if waves:
            r["x"]["Waves"] = waves
        bosses = [v.split()[0] for v in every(r, "Boss") if v.split()]
        if bosses:
            r["x"]["BossIds"] = bosses
    for r in kind("instance"):
        hub = first(r, "Hub") or ""
        base = hub.rsplit("/", 1)[-1][:-4] if hub.endswith(".ini") else ""
        encs = [e for e in kind("encounter") if e["f"].rsplit("/", 1)[-1][:-4] == base]
        r["x"]["Encounters"] = len(encs)
        r["x"]["Bosses"] = sum(len(every(e, "Boss")) for e in encs)
        if r.get("p"):
            r["x"]["Planet"] = r["p"]

    # ---- battles
    for r in kind("battlefield"):
        r["x"]["Modes"] = sorted({m.strip() for v in every(r, "Mode") for m in v.split(",") if m.strip()})

    # ---- companions (docs/COMPANIONS.md): each template's stats at Mk 0, V and X (from the export), what an
    # augment or a perk changes, and the column a perk stands in
    tpl_stats = COMPANIONS.get("templates", {})
    perk_behavior = {p["id"]: p["behavior"] for p in COMPANIONS.get("perks", [])}
    for r in kind("companion"):
        g, st = r["x"], tpl_stats.get(r["i"]) or {}
        droid = (first(r, "Kind") or "creature") == "droid"
        role = st.get("role") or first(r, "Role") or "combat"
        g["Job"] = JOBS.get(role, title(role))
        g["Handler"] = pn("droid_operations" if droid else "creature_handler")
        tactical = st.get("tactical")
        if tactical is None:  # core's CompanionTemplate::tactical, if there's no export
            tactical = fnum(first(r, "Height"), 1.0) <= 2.0 and fnum(first(r, "Radius"), 0.5) <= 0.9
        g["Tactical"] = "yes" if tactical else "no"
        for mk, suffix in (("0", ""), ("5", "V"), ("10", "X")):
            s = (st.get("at") or {}).get(mk)
            if not s:
                continue
            if role == "support":
                g["Pulse" + suffix] = round(s["healing"], 1)
            else:
                g["Dps" + suffix] = round(s["damage"] * s["rate"], 1)
            if suffix:
                g["Health" + suffix] = round(s["health"])
    for r in kind("companion_augment"):
        r["x"]["Effects"] = effects_of(r)
    for r in kind("companion_perk"):
        g = r["x"]
        mk = int(fnum(first(r, "Mk"), 0))
        g["MkName"] = "Mk " + ROMAN[mk] if 0 < mk < len(ROMAN) else "Mk %d" % mk
        g["Theme"] = THEMES.get((first(r, "Column") or "").upper(), "?")
        g["Effects"] = effects_of(r)
        behavior = perk_behavior.get(r["i"]) or (first(r, "Behavior") or "none")
        g["Automatic"] = "no" if behavior in ("none", "") else "yes"

    if stats:
        add_stats(records, stats)
    return {"kinds": schema(by_kind), "labels": LABELS, "stock": stock}


JOBS = {"combat": "Fights", "recon": "Scouts", "support": "Heals"}
ROMAN = ["0", "I", "II", "III", "IV", "V", "VI", "VII", "VIII", "IX", "X"]
THEMES = {"A": "Assault", "B": "Guardian", "C": "Cunning"}


def effects_of(r):
    """What a companion augment or perk changes, in words, from its own fields (specialists.ini: Health, Damage,
    Rate, Speed, Healing and IonTaken multiply; Mitigation, Reach and Notice add; Sprint multiplies its sprint's drain)."""
    out = []
    for key, what in (("Health", "health"), ("Damage", "hit damage"), ("Rate", "attack rate"), ("Speed", "speed"),
                      ("Healing", "healing"), ("IonTaken", "extra ion damage taken")):
        m = fnum(first(r, key), 1.0)
        pct = round((m - 1) * 100)
        if pct:
            out.append("%+d%% %s" % (pct, what))
    mit = round(fnum(first(r, "Mitigation")) * 100)
    if mit:
        out.append("%+d points mitigation" % mit)
    mend = fnum(first(r, "Mend"))
    if mend:
        out.append("mends %g%% of its health a second, 5 s clear of a fight" % round(mend * 100, 1))
    spot = fnum(first(r, "Spot"))
    if spot:
        out.append("spots enemies within %g m" % spot)
    dt = first(r, "DamageType")
    if dt:
        out.append("its hits are %s damage" % dt)
    for key, text in (("Reach", "%+g m reach"), ("Notice", "picks up enemies %g m further")):
        v = fnum(first(r, key))
        if v:
            out.append(text % v)
    sprint = fnum(first(r, "Sprint"), 1.0)
    if sprint and sprint != 1.0:
        out.append("sprint lasts %d%% longer" % round((1 / sprint - 1) * 100))
    return out


def content_of(f, line=None, park=None, town="Open world"):
    """Which part of the game a record belongs to, from where its file lives."""
    if line == "starter" or "/starter/" in f:
        return "Getting Started"
    if line == "legacy" or "/legacy/" in f:
        return "Legacy"
    if park or "/themeparks/" in f:
        return "Themepark"
    if "/dungeons/" in f or "/instances/" in f:
        return "Dungeon"
    if "/jedi/" in f:
        return "Jedi"
    if "/landmarks/" in f:
        return "Landmark"
    if f.startswith("hubs/"):
        return town
    return "Other"


# Weapon stats from swbfo_wiki_export (server/wiki_export.cpp): its key -> our computed field.
STATS = {"dps": "Dps", "sustained_dps": "SustainedDps", "damage": "ShotDamage", "pellets": "Pellets",
         "damage_far": "DamageFar", "blast": "BlastDamage", "blast_radius": "BlastRadius", "rate": "FireRate",
         "clip": "Clip", "reload": "ReloadTime", "range": "Range", "headshot": "HeadshotX", "crit_chance": "CritChance",
         "vs_vehicles": "VsVehicles", "vs_shields": "VsShields", "vs_armor": "VsArmor", "damage_type": "HitType"}


# Armor stats from the same export ("armor": per piece, worn alone at Standard grade, Mk 0): its key -> our
# computed field. The "stops*" figures are shares of a hit's damage the piece stops, from the game's own
# mitigated_damage (general mitigation and the type's, combined); health is added points; the last three
# are changes (+0.02: 2% faster). A whole set adds its pieces' general and typed shares (capped at 90%
# each) before combining, so the pieces' figures understate a set a little.
ARMOR_STATS = {"stops": "StopsAny", "health": "HealthBonus", "run_speed": "RunSpeedChange",
               "sprint": "SprintChange", "stamina": "StaminaChange"}
for _t in DAMAGE_TYPES:
    ARMOR_STATS["stops_" + _t] = "Stops" + _t.title()

# How experience works, from the same export ("experience": the rules in words as /help xp says them, from
# core xp_help.h; each level's step and total; u by level; the level gap's share by levels below), for the
# wiki's page on it. Empty until load_stats has read an export.
EXPERIENCE = {}

# How companions progress, from the same export ("companions": the Mk curve, grades, leans, the odds of grade and
# sockets by source, each template's stats at Mk 0, V and X, the perks' behaviors), for the wiki's Companions page and
# the companion lists' computed columns. Empty until load_stats has read an export.
COMPANIONS = {}

# How combat level works, from the same export ("combat": the rules in words as /help combat says them, from core
# xp_help.h; the bonus against NPCs by level; the level gap's factor), for the wiki's page on it.
COMBAT = {}
# The export's placed foes, a planet or instance at a time (load_stats).
SPAWNS = []


def load_stats(path=None, exe=None, game=".", bf2_items=None, spawns=True):
    """Item stats by item id: a JSON file swbfo_wiki_export wrote, or run it on a game folder.

    Weapons and armor in one dict (an item is one or the other; armor's keys are ARMOR_STATS').
    spawns=False leaves out the placed foes (loading every hub takes seconds) and keeps the last ones."""
    if exe:
        cmd = [exe, "--game", game] + (["--bf2-items", bf2_items] if bf2_items else [])
        cmd += [] if spawns else ["--galaxy", "none"]
        out = subprocess.run(cmd, capture_output=True, check=True)
        doc = json.loads(out.stdout.decode("utf-8"))
    elif path:
        with open(path, encoding="utf-8") as f:
            doc = json.load(f)
    else:
        return {}
    # The weapon knobs' names come from the game's own list (items.h weapon_knobs); LABELS has them too,
    # for when no export is at hand.
    for key, k in doc.get("knobs", {}).items():
        LABELS[key] = k["label"] + (" ×" if k.get("multiply") else "")
    EXPERIENCE.clear()
    EXPERIENCE.update(doc.get("experience") or {})
    COMPANIONS.clear()
    COMPANIONS.update(doc.get("companions") or {})
    COMBAT.clear()
    COMBAT.update(doc.get("combat") or {})
    if spawns:
        SPAWNS[:] = doc.get("spawns") or []
    return {**doc.get("weapons", {}), **{i: {"armor": 1, **st} for i, st in doc.get("armor", {}).items()}}


def add_stats(recs, stats):
    for r in recs:
        st = stats.get(r["i"]) if r["k"] == "item" and r["i"] else None
        if not st:
            continue
        if st.get("armor"):
            for k, field in ARMOR_STATS.items():
                v = st.get(k)
                if v:  # a zero is no figure (a piece with no run-speed change shows nothing)
                    r["x"][field] = round(v, 4)
            continue
        if not st.get("damage") and not st.get("blast"):
            continue  # medpacks, tools and other things that don't hurt
        for k, field in STATS.items():
            v = st.get(k)
            if v is None or (isinstance(v, (int, float)) and v == 0 and k not in ("damage",)):
                continue
            r["x"][field] = round(v, 3) if isinstance(v, float) else v
        if r["x"].get("HitType"):
            r["x"]["HitType"] = r["x"]["HitType"].capitalize()
        if st.get("heat"):
            r["x"]["Clip"] = "heat"


# ------------------------------------------------------------------ field types
def schema(by_kind):
    out = {}
    for k, rows in by_kind.items():
        fields = {}
        vals, count, listy, computed = {}, {}, set(), set()
        for r in rows:
            seen = set()
            for kk, v in r["v"]:
                vals.setdefault(kk, []).append(v)
                seen.add(kk)
            for kk, v in r["x"].items():
                if isinstance(v, list):
                    listy.add(kk)
                vals.setdefault(kk, []).extend(str(x) for x in (v if isinstance(v, list) else [v]) if x is not None)
                seen.add(kk)
                computed.add(kk)
            for kk in seen:
                count[kk] = count.get(kk, 0) + 1
        for f, vs in vals.items():
            t = field_type(f, vs, f in listy)
            toks = {x for v in vs for x in (re.split(r"\s*,\s*", v) if t == "list" else [v])}
            fields[f] = {"t": t, "n": count.get(f, 0), "d": len(toks)}
            if f in computed:
                fields[f]["x"] = 1
        conf = KINDS.get(k, {})
        cols = [c for c in conf.get("cols", []) if c in fields] or auto_cols(fields)
        # Configured facets of any type but prose and places (Gang has hundreds of values: the list
        # shows the commonest and a "more"); then common enum fields that tell records apart.
        facets = [c for c in conf.get("facets", []) if c in fields and fields[c]["t"] not in ("coords", "path")
                  and c not in PROSE]
        for f, m in sorted(fields.items(), key=lambda e: -e[1]["n"]):
            if len(facets) >= 8 or conf.get("exact_facets"):
                break
            if f not in facets and f not in ("Id", "Planet", "Town") and m["t"] in ("enum", "list") and m["n"] >= len(rows) * 0.2 \
                    and 2 <= m["d"] < max(3, m["n"] * 0.8):
                facets.append(f)
        out[k] = {"fields": fields, "cols": cols, "facets": facets, "presets": conf.get("presets", [])}
        for extra in ("weapon_cols", "armor_cols"):  # columns for a list narrowed to one kind of item
            if extra in conf:
                out[k][extra] = [c for c in conf[extra] if c in fields]
    return out


def field_type(f, vs, is_list):
    if f in PROSE:
        return "text"
    vs = [v for v in vs if v != ""]
    if not vs:
        return "text"
    if any(PATHY.search(v) for v in vs[:50]):
        return "path"
    if all(NUM.match(v) for v in vs):
        return "num"
    if f in ("Position", "Center", "Area", "Spawn", "Arrival", "Panel", "Room", "Outside", "Points", "Bounds") or \
            all(COORDS.match(v) for v in vs[:50]):
        return "coords"
    toks = {t for v in vs for t in (re.split(r"\s*,\s*", v) if "," in v else [v])}
    if is_list or any("," in v for v in vs[:200]):
        return "list" if len(toks) <= 60 else "ref"
    distinct = set(vs)
    if len(distinct) <= 40:
        return "enum"
    # Names shared by many records (a gang, a giver): a category, with a search in its facet.
    if len(distinct) <= len(vs) * 0.5 and max(len(v) for v in distinct) <= 40 and \
            not all(re.match(r"^[a-z0-9_]+$", v) for v in list(distinct)[:50]):
        return "enum"
    if all(re.match(r"^[a-z0-9_]+$", v) for v in vs[:50]):
        return "ref"
    return "text"


def auto_cols(fields):
    good = [f for f, m in sorted(fields.items(), key=lambda e: -e[1]["n"])
            if m["t"] in ("num", "enum", "list", "ref") and f not in ("Id", "Name")]
    return good[:5]
