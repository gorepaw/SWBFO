"""Rebuild game/imported_assets from your own Battlefront II and Galaxies files.

  python -I tools/assets/rebuild_imported_assets.py --swg <dir of .tre> [--bf2 <_lvl_pc>] [phase...]
  python -I tools/assets/rebuild_imported_assets.py --swg <dir> --list      print every command, run nothing
  python -I tools/assets/rebuild_imported_assets.py --emit-recipe <file>    write the launcher's recipe

Run from the repository root after building the tools (cmake --build build\\msvc
--config Release --target swgtool bf2tool). Phases, in order (all by default):

  bf2       Battlefront II's HUD, loading screens, audio, effects, the soldiers' kits (loadouts and
            their weapons, items/)
  maps      every conquest map, every other mode's layer (tools/assets/mode_exports.txt),
            and the space maps with their Space Assault rules (space_assault.py)
  vehicles  the vehicles and turrets the battlefields list, then the space maps' own
            (starfighters from the side files, capital ships' turrets from the map's level)
  swg       Galaxies' species, Battlefront's character models (the bodysuits, characters/: with
            Galaxies' dances, music and actions retargeted onto them), the stormtrooper and
            natives, the catalog's weapons,
            armor and clothing, personal vehicles, the Mos Eisley test region, music,
            UI textures (game/ui/swg_ui_files.txt: the casinos' roulette wheel) and the
            Galaxies UI skin (ui/swg_skin: docs/GALAXIES_UI_SKIN.md)
  planets   each planet in game/hubs/galaxy.ini: its 16 x 16 km bake, its towns
            (the hub file and its Town files) and their people
  check     every imported_assets path the repo's data and code name exists

Where each command comes from: battlefield files record their maps' export
lines and their vehicle lists; Loadout lines name the kits; the catalog names
character models; game/hubs/galaxy.ini and the hub files name the planets and
towns; the rest are tools/README.md's documented exports. Each command's
output goes to <log dir>/NNN_<step>.log; a failed step is reported and the
run goes on. Nothing here contains game data: it all comes from your files.
"""
import argparse
import glob
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import space_assault  # noqa: E402

DEFAULT_BF2 = r"C:\Program Files (x86)\Steam\steamapps\common\Star Wars Battlefront II Classic\GameData\Data\_lvl_pc"
OUT = os.path.join("game", "imported_assets")
PHASES = ["bf2", "maps", "vehicles", "swg", "planets", "check"]

# The soldier clips game/rendering/soldier.gd plays: Battlefront's rifle
# (human_0, human_1), pistol (human_3) and bazooka (human_2) banks.
RIFLE = ["human_rifle_stand_idle_emote_full", "human_rifle_stand_runforward", "human_rifle_stand_runbackward",
         "human_rifle_stand_shoot_full", "human_rifle_stand_reload_full", "human_rifle_stand_shoot_secondary_full",
         "human_rifle_stand_hitfront", "human_rifle_stand_death_forward", "human_rifle_stand_death_backward",
         "human_rifle_crouch_idle_emote_full", "human_rifle_crouch_walkforward", "human_rifle_crouch_walkbackward",
         "human_rifle_crouch_shoot_full", "human_rifle_crouch_reload_full", "human_rifle_crouch_hitfront",
         "human_rifle_diveforward", "human_rifle_jump", "human_rifle_fall", "human_rifle_landsoft"]
PISTOL = ["human_pistol_stand_runforward", "human_pistol_stand_shoot", "human_pistol_stand_reload",
          "human_pistol_crouch_walkforward", "human_pistol_crouch_shoot", "human_pistol_crouch_reload"]
BAZOOKA = ["human_bazooka_stand_idle_emote", "human_bazooka_stand_runforward", "human_bazooka_stand_runbackward",
           "human_bazooka_stand_shoot_full", "human_bazooka_stand_reload_full", "human_bazooka_crouch_idle_emote",
           "human_bazooka_crouch_walkforward", "human_bazooka_crouch_walkbackward", "human_bazooka_crouch_shoot",
           "human_bazooka_crouch_reload"]
# Riders' and turret gunners' poses (human_4).
RIDER = ["human_speederbike_9pose", "human_barc_9pose", "human_stap_ride", "human_speederbike_sit",
         "human_minigun_9pose", "human_dishcannon_9pose", "human_drive", "human_drivesnowspeeder", "human_ride"]
# A human male in the full stormtrooper armor set, holding an E-11.
STORMTROOPER = ["hum_m"] + ["armor_stormtrooper_%s_m" % p for p in
                            ["helmet", "chest_plate", "chest_plate_pad", "bicep_l", "bicep_r", "bracer_l",
                             "bracer_r", "gloves", "utility_belt", "leggings", "boots"]]
NATIVES = ["jawa", "gamorrean", "ewok", "geonosian"]  # battlefields' [natives] Look
# Galaxies' own bodies the catalog's bodysuits name (characters/<name>/), by
# their object template: exported as the stormtrooper is (Battlefront's and
# Galaxies' clips), their joints under the humanoid's names. Their paint
# schemes are the catalog's (Paint lines).
GALAXIES_BODIES = {"swg_battle_droid": "object/mobile/shared_battle_droid.iff",
                   "swg_c3po": "object/mobile/shared_c_3po.iff",
                   "swg_jawa": "object/mobile/shared_jawa.iff"}
# Galaxies' bodies no soldier's clips fit (R2-D2's astromech: three legs, a
# dome, its tool arms), exported with their own Galaxies clips only (their
# skeleton's, sampled: --swg-anim), which game/rendering/soldier.gd plays.
ASTROMECH_CLIPS = ["idl_3_wheels", "idl_2_wheels", "loc_move_slow_3_wheels", "loc_move_fast_3_wheels",
                   "std_2_to_3_wheels", "std_3_to_2_wheels", "std_powerarm_extend", "std_powerarm_idle",
                   "std_powerarm_retract", "rea_stand_combat_get_hit_light", "rea_stand_combat_get_hit_medium",
                   "std_power_down", "std_power_down_idle", "idl_incapacitated", "emt_happy_wobble",
                   "emt_nervous", "emt_yes", "emt_no"]
GALAXIES_DROIDS = {"swg_r2d2": ("object/mobile/shared_r2d2.iff",
                                ["appearance/animation/astromech_%s.ans" % c for c in ASTROMECH_CLIPS])}
# Maps whose destructibles and walkers name effects, and whose weather is
# exported (export-effects --map: Kamino's rain, Hoth's snow, Mygeeto's silt,
# Mustafar's embers, Felucia's pollen), and the space maps' (frigates and
# cruisers breaking up, ships' flames, turrets blowing).
EFFECT_MAPS = ["kas2", "mus1", "tan1", "kam1", "cor1", "dea1", "nab2", "dag1", "hot1", "myg1", "fel1", "geo1",
               "spa1", "spa3", "spa6", "spa7", "spa8", "spa9"]
# Planet bakes: 4,097 x 4,097 samples 4 m apart around the origin (16 x 16 km).
PLANET_SAMPLES, PLANET_SPACING = 4097, 4
# Instances' void worlds (swgtool bake-terrain --void, docs/DUNGEONS.md E1):
# each one's center (Galaxies x z), samples and spacing, over what stands in
# it (dungeon1's 48 Corvettes, x 600..2700, z 600..3600), and the floor far
# below them that nobody sees.
VOID_BAKES = {"dungeon1": (1650, 2100, 257, 16)}
VOID_FLOOR = -1000
# Corrections to a planet's bake, made for the stand-in fractal noise the
# bakes used before Galaxies' own: lake beds carved under the snapshot's lake
# villages (swgtool bake-terrain --lake-beds), ramps up to building pads
# (--pad-ramps, at this slope) and the ground brought to the snapshot's
# objects (--fit-objects). With Galaxies' noise the ground already meets its
# objects (Endor's lake villages stand in water, Bestine's outpost on level
# ground), and the fit would fill the gorges Corellia's bridges cross, so
# none is used; a planet that needs one again goes in its set.
LAKE_BED_PLANETS = set()
PAD_RAMP_PLANETS = {}
FIT_OBJECT_PLANETS = set()


def tool(name):
    return os.path.join("build", "msvc", "tools", "Release", name + ".exe")


def recorded(line, bf2):
    # A command recorded in a data file: its tokens, quoted ones whole, the
    # install placeholder replaced.
    toks = [t[1:-1] if t.startswith('"') and t.endswith('"') else t
            for t in re.findall(r'"[^"]*"|\S+', line.strip().lstrip(";").strip())]
    assert toks[0] == "bf2tool", line
    return [tool("bf2tool")] + [bf2 if t == r"<Battlefront>\GameData\Data\_lvl_pc" else t for t in toks[1:]]


def ini_values(path, key):
    return [m.group(1) for ln in open(path, encoding="utf-8", errors="replace")
            for m in [re.match(r"^\s*" + key + r"\s*=\s*(.+?)\s*$", ln)] if m]


def first_section(path, section):
    found = all_sections(path, section)
    return found[0] if found else {}


def all_sections(path, section):
    """Every [section] of an ini file, each a dict of its keys (the first value of each)."""
    out, cur = [], None
    for ln in open(path, encoding="utf-8", errors="replace"):
        s = ln.strip()
        if s.startswith("["):
            cur = {} if s.strip("[]") == section else None
            if cur is not None:
                out.append(cur)
        elif cur is not None and "=" in s and not s.startswith(";"):
            k, v = s.split("=", 1)
            cur.setdefault(k.strip(), v.strip())
    return out


class Step:
    # `dev`: a step that writes a tracked file (commit what changes), left out
    # of the launcher's recipe: installs take that file from the release.
    def __init__(self, phase, label, argv=None, after=None, expand=None, dev=False):
        self.phase, self.label, self.argv, self.after, self.expand = phase, label, argv, after, expand
        self.dev = dev


def plan(bf2, swg, scratch):
    steps = []
    bfs = sorted(glob.glob(os.path.join("game", "battlefields", "*.ini")))
    ingame = os.path.join(bf2, "ingame.lvl")

    # bf2
    steps.append(Step("bf2", "hud", [tool("bf2tool"), "export-hud", bf2, "-o", os.path.join(OUT, "hud")]))
    # The saber heroes' melee combos (docs/JEDI.md), <combo>.combo each.
    steps.append(Step("bf2", "combos", [tool("bf2tool"), "export-combos", bf2, os.path.join(OUT, "combos")]))
    steps.append(Step("bf2", "loadscreens", [tool("bf2tool"), "export-loadscreens", bf2,
                                              "-o", os.path.join(OUT, "loadscreens")]))
    # The front end's own art (shell.lvl): the title's and Character Select's
    # backdrop, flare, halo and seals (game/ui/shell_art.gd).
    steps.append(Step("bf2", "shell", [tool("bf2tool"), "export-shell", bf2, "-o", os.path.join(OUT, "shell")]))
    steps.append(Step("bf2", "audio", [tool("bf2tool"), "export-audio", bf2, "-o", os.path.join(OUT, "audio")]))
    eff = [tool("bf2tool"), "export-effects", bf2, "-o", os.path.join(OUT, "effects")]
    for m in EFFECT_MAPS:
        eff += ["--map", m]
    steps.append(Step("bf2", "effects", eff))
    kits = sorted({m.group(1) for bf in bfs for v in ini_values(bf, "Loadout")
                   for m in [re.search(r"imported_assets/loadouts/([A-Za-z0-9_]+)\.ini", v)] if m})
    for kit in kits:
        steps.append(Step("bf2", "loadout " + kit, [tool("bf2tool"), "export-loadout", bf2, kit.split("_")[0], kit,
                                                    "-o", os.path.join(OUT, "loadouts", kit + ".ini")]))
    # The catalog's Battlefront weapons (Bf2Base, Bf2Weapon): each item file
    # again, with its models (weapons/bf2/), after the kits' copies. Each from
    # its side file, Tatooine's natives' from des.
    weapon_side = {"tat": "des", "hot": "snw"}
    for name in sorted({v.strip() for f in glob.glob(os.path.join("game", "items", "*.ini"))
                        for key in ("Bf2Base", "Bf2Weapon") for v in ini_values(f, key) if v.strip()}):
        side = weapon_side.get(name.split("_")[0], name.split("_")[0])
        steps.append(Step("bf2", "weapon " + name, [tool("bf2tool"), "export-weapon", bf2, side, name, "-o", OUT]))

    # maps: conquest (the battlefield files' lines; a Galactic Civil War file's
    # wins over its Clone Wars copy), the other modes, space
    conquest = {}
    for bf in bfs:
        for ln in open(bf, encoding="utf-8", errors="replace"):
            if re.match(r"^;\s*bf2tool export-map ", ln) and "<scratch>" not in ln and "<map>" not in ln:
                argv = recorded(ln, bf2)
                out = argv[argv.index("-o") + 1]
                if out not in conquest or not bf.endswith("_cw.ini"):
                    conquest[out] = argv
    for out, argv in sorted(conquest.items()):
        steps.append(Step("maps", "map " + os.path.basename(out), argv))
    for ln in open(os.path.join(HERE, "mode_exports.txt"), encoding="utf-8"):
        if not ln.startswith("bf2tool export-map"):
            continue
        argv = recorded(ln, bf2)
        mp, mode = argv[3], argv[argv.index("--mode") + 1]
        o = argv.index("-o")
        argv[o + 1] = os.path.join(scratch, "%s_%s" % (mp, mode))
        steps.append(Step("maps", "mode %s %s" % (mp, mode), argv, after=("copy_mode", mp, mode, argv[o + 1])))
    steps.append(Step("maps", "space maps", expand="space_maps"))

    # vehicles: the battlefields' lists ("; for <side> <class>, ..."), then the space maps' own
    # Each with the maps that place it (--map: textures its side file leaves out).
    veh = {}
    for bf in bfs:
        lines = open(bf, encoding="utf-8", errors="replace").read().splitlines()
        maps = {m.group(1) for ln in lines for m in [re.match(r"^Map\s*=.*maps/([a-z0-9_]+)/", ln)] if m}
        listed = set()
        for ln in lines:
            m = re.match(r"^;\s*for (.+?)\.\s*(A spawn|$)", ln)
            if m:
                listed |= {tuple(p.split()) for p in m.group(1).split(",") if len(p.split()) == 2}
            m = re.match(r'^;\s*bf2tool export-vehicle "[^"]+" ([a-z]+) ([a-z0-9_]+) ', ln)
            if m:
                listed.add((m.group(1), m.group(2)))
        for key in listed:
            veh.setdefault(key, set()).update(maps)
    for (side, cls), maps in sorted(veh.items()):
        argv = [tool("bf2tool"), "export-vehicle", bf2, side, cls, "-o", os.path.join(OUT, "vehicles", cls)]
        for mp in sorted(maps):
            argv += ["--map", mp]
        steps.append(Step("vehicles", "vehicle " + cls, argv))
    steps.append(Step("vehicles", "space vehicles", expand="space_vehicles"))

    # swg
    anims = []
    for bank in ["human_0", "human_1", "human_2", "human_3", "human_4"]:
        anims += ["--bf2-bank", bank]
    for a in RIFLE + PISTOL + BAZOOKA + RIDER:
        anims += ["--anim", a]
    # (Melee weapons swing on Battlefront's melee heroes' clips: all.lvl's human_sabre.)
    action_looks = os.path.join("game", "professions", "action_looks.ini")
    # The catalog's Battlefront bodies (the bodysuits), each with Galaxies'
    # clips a species has (dancing, music, swimming, empty-handed, melee, and
    # what actions play) retargeted onto its skeleton, so a player in one
    # performs and works as anyone does. Each from its side file
    # (side/<prefix>.lvl), but the natives whose prefix is their planet's:
    # Tatooine's in des, Geonosis' in geo, Hoth's wampa in snw, Naboo's Gungan in gun.
    models = sorted({m.group(1) for ln in open(os.path.join("game", "items", "swg_catalog.ini"), encoding="utf-8")
                     for m in [re.match(r"^Model\s*=\s*characters/([a-z0-9_]+)/", ln)] if m}
                    - {"stormtrooper"} - set(GALAXIES_BODIES) - set(GALAXIES_DROIDS))
    side_of = {"tat": "des", "gen": "geo", "hot": "snw", "nab": "gun"}
    for name in models:
        side = side_of.get(name.split("_")[0], name.split("_")[0])
        steps.append(Step("swg", "character " + name, [tool("bf2tool"), "export-character", bf2, side, name,
                                                       "-o", os.path.join(OUT, "characters", name),
                                                       "--swg", swg, "--clips-from", action_looks]))
    steps.append(Step("swg", "species", [tool("swgtool"), "export-species", swg, os.path.join(OUT, "species"),
                                         "--bf2-lvl", ingame, "--bf2-melee", os.path.join(bf2, "side", "all.lvl"),
                                         "--clips-from", action_looks, "--emotes", "--social", "--bf2-sabre", bf2]))
    st = [tool("swgtool"), "export-character", swg, os.path.join(OUT, "characters", "stormtrooper"), "--name",
          "stormtrooper"]
    for s in STORMTROOPER:
        st += ["--sat", "appearance/%s.sat" % s]
    steps.append(Step("swg", "stormtrooper", st + ["--weapon", "appearance/lod/wp_carbine_e11.lod", "--bf2-lvl",
                                                   ingame] + anims + ["--body-clips", "--clips-from", action_looks,
                                                                      "--bf2-sabre", bf2]))
    for n, template in sorted(GALAXIES_BODIES.items()):
        steps.append(Step("swg", "body " + n, [tool("swgtool"), "export-character", swg,
                                               os.path.join(OUT, "characters", n), "--name", n, "--template", template,
                                               "--bf2-lvl", ingame] + anims +
                          ["--body-clips", "--clips-from", action_looks, "--humanoid-names", "--bf2-sabre", bf2]))
    # Battlefront II's saber banks for its own bodysuits, shared: every
    # Battlefront body plays them as Battlefront does, on its own bones
    # (game/rendering/emote_clips.gd; bf2tool export-character --saber-banks).
    steps.append(Step("swg", "bf2 melee", [tool("bf2tool"), "export-character", bf2, "all", "all_inf_soldier",
                                           "-o", os.path.join(OUT, "characters", "bf2_melee"), "--name", "bf2_melee",
                                           "--saber-banks"]))
    for n, (template, clips) in sorted(GALAXIES_DROIDS.items()):
        argv = [tool("swgtool"), "export-character", swg, os.path.join(OUT, "characters", n), "--name", n,
                "--template", template]
        for c in clips:
            argv += ["--swg-anim", c]
        steps.append(Step("swg", "droid " + n, argv))
    for n in NATIVES:
        steps.append(Step("swg", "native " + n, [tool("swgtool"), "export-character", swg,
                                                 os.path.join(OUT, "characters", n), "--name", n, "--sat",
                                                 "appearance/%s_m.sat" % n, "--bf2-lvl", ingame] + anims))
    steps.append(Step("swg", "items", [tool("swgtool"), "export-items", swg, OUT]))
    steps.append(Step("swg", "swg vehicles", [tool("swgtool"), "export-vehicles", swg,
                                              os.path.join(OUT, "swg_vehicles")]))
    # Jump to Lightspeed's starships, as chassis (docs/SHIPS.md Part 7): body,
    # pieces, cockpit and a sidecar each (game/vehicles/swg_ship_*.ini draw them).
    steps.append(Step("swg", "swg ships", [tool("swgtool"), "export-ships", swg, os.path.join(OUT, "swg_ships")]))
    # An entertainer's stage effects (game/rendering/field_effects.gd: a
    # performer's audience lights and their own) and the colored lights'
    # disco ball (game/rendering/cantina_lights.gd: hung in the cantinas).
    steps.append(Step("swg", "entertainer effects", [tool("swgtool"), "export-effects", swg,
                                                     os.path.join(OUT, "effects", "swg_entertainer")] +
                      ["appearance/pt_entertainer_%s.prt" % n for n in ["colorlights", "colorlights_a1",
                                                                        "dazzle_a1"]] +
                      ["appearance/cef_entertainer_coloredlights_discoball.apt"]))
    # What actions play (abilities, gathering, crafting): action_looks.ini's
    # client effects.
    effects = sorted({v for v in ini_values(action_looks, "Effect")})
    particles = sorted({v for v in ini_values(action_looks, "Particle")})  # (NPC specials' tells: .prt)
    steps.append(Step("swg", "action effects", [tool("swgtool"), "export-effects", swg,
                                                os.path.join(OUT, "effects", "swg_actions")] +
                      ["clienteffect/%s.cef" % e for e in effects] + particles))
    # NPC special attacks (docs/NPC_ABILITIES.md): creatures' spits (their
    # bolts and hits, game/hubs/npc_specials.ini's [spit]s, and the client
    # effects they fire and land with) and the states' looks on whom they
    # land (action_looks.ini's [state]s), drawn by game/rendering/npc_specials.gd.
    specials_ini = os.path.join("game", "hubs", "npc_specials.ini")
    npc_named = ({v for key in ("FireEffect", "HitEffect", "Bolt", "Hit") for v in ini_values(specials_ini, key)} |
                 {v for key in ("Start", "Loop") for v in ini_values(action_looks, key)})
    npc_cefs = sorted(v for v in npc_named if not v.endswith(".prt"))
    npc_prts = sorted(v for v in npc_named if v.endswith(".prt"))
    steps.append(Step("swg", "npc special effects", [tool("swgtool"), "export-effects", swg,
                                                     os.path.join(OUT, "effects", "swg_npc")] +
                      ["clienteffect/%s.cef" % e for e in npc_cefs] + npc_prts))
    # Galaxies vehicles' ends and hurt sparks (game/rendering/vehicles.gd):
    # their files' SwgExplosion and SwgDamageEffect client effects.
    vehicle_dir = os.path.join("game", "vehicles")
    vehicle_effects = sorted({v for f in sorted(os.listdir(vehicle_dir)) if f.endswith(".ini")
                              for key in ("SwgExplosion", "SwgDamageEffect")
                              for v in ini_values(os.path.join(vehicle_dir, f), key)})
    if vehicle_effects:
        steps.append(Step("swg", "vehicle effects", [tool("swgtool"), "export-effects", swg,
                                                     os.path.join(OUT, "effects", "swg_vehicles")] +
                          ["clienteffect/%s.cef" % e for e in vehicle_effects]))
    me = os.path.join(OUT, "terrain", "tatooine_mos_eisley")  # the 4 km test region (tests, net_demo)
    steps.append(Step("swg", "mos eisley bake", [tool("swgtool"), "bake-terrain", swg, me, "--trn",
                                                 "terrain/tatooine.trn", "--center", "3500", "-4800", "--samples",
                                                 "1025", "--spacing", "4"]))
    steps.append(Step("swg", "mos eisley city", [tool("swgtool"), "export-city", swg, me, "--snapshot",
                                                 "snapshot/tatooine.ws", "--center", "3500", "-4800", "--radius",
                                                 "700", "--hub", os.path.join("game", "hubs", "mos_eisley.ini")]))
    steps.append(Step("swg", "swg audio", [tool("swgtool"), "extract-list", swg,
                                           os.path.join("game", "audio", "swg_audio_files.txt"),
                                           os.path.join(OUT, "audio", "swg")]))
    steps.append(Step("swg", "swg ui", [tool("swgtool"), "extract-list", swg,
                                        os.path.join("game", "ui", "swg_ui_files.txt"),
                                        os.path.join(OUT, "ui", "swg")]))
    # The Galaxies UI skin (docs/GALAXIES_UI_SKIN.md): ui/ui_styles.inc's
    # styles, the palettes and the bitmap fonts, and their textures.
    steps.append(Step("swg", "swg ui skin", [tool("swgtool"), "export-ui-skin", swg,
                                             os.path.join(OUT, "ui", "swg_skin")]))
    # Galaxies' emotes (/bow, /wave...), the chat's: core/socials.h.
    steps.append(Step("swg", "socials", [tool("swgtool"), "export-socials", swg,
                                         os.path.join(OUT, "chat", "socials.tsv")]))
    # Player structures: houses, installations, civic buildings (docs/HOUSING.md).
    steps.append(Step("swg", "structures", [tool("swgtool"), "export-structures", swg,
                                            os.path.join("game", "structures", "structures.ini"),
                                            os.path.join(OUT, "structures")]))
    # Decor (docs/HOUSING.md, Part 2): game/items/decor.ini from the furniture
    # templates (a tracked file: commit what changes), then every decor
    # item's model.
    steps.append(Step("swg", "decor catalog", [tool("swgtool"), "decor-catalog", swg,
                                               os.path.join("game", "items", "decor.ini")], dev=True))
    steps.append(Step("swg", "decor", [tool("swgtool"), "export-decor", swg,
                                       os.path.join("game", "items", "swg_catalog.ini"),
                                       os.path.join(OUT, "decor")]))
    # Field kits' props (an Architect's rest spot: Galaxies' camp chairs,
    # crate and lantern), exported as decor is, beside it.
    steps.append(Step("swg", "field kits", [tool("swgtool"), "export-decor", swg,
                                            os.path.join("game", "structures", "field_kits.ini"),
                                            os.path.join(OUT, "decor")]))

    # planets
    planets, cur = [], None
    for ln in open(os.path.join("game", "hubs", "galaxy.ini"), encoding="utf-8"):
        s = ln.strip()
        if s.startswith("["):
            cur = {} if s == "[planet]" else None
            if cur is not None:
                planets.append(cur)
        elif cur is not None and "=" in s and not s.startswith(";"):
            k, v = s.split("=", 1)
            cur.setdefault(k.strip(), v.strip())
    for p in planets:
        slug = p["Bake"].rsplit("/", 1)[-1]
        prefix = os.path.join(OUT, "terrain", slug)
        bake = [tool("swgtool"), "bake-terrain", swg, prefix, "--trn", "terrain/%s.trn" % slug, "--center", "0", "0",
                "--samples", str(PLANET_SAMPLES), "--spacing", str(PLANET_SPACING)]
        if slug in LAKE_BED_PLANETS:
            bake += ["--lake-beds", "snapshot/%s.ws" % slug]
        if slug in PAD_RAMP_PLANETS:
            bake += ["--pad-ramps", str(PAD_RAMP_PLANETS[slug])]
        if slug in FIT_OBJECT_PLANETS:
            bake += ["--fit-objects", "snapshot/%s.ws" % slug]
        bake_at = len(steps)
        steps.append(Step("planets", "bake " + slug, bake))
        hub = os.path.join("game", "hubs", p["Hub"])
        hv = first_section(hub, "hub")
        c = (hv.get("Center") or hv["Spawn"]).split()
        city = [tool("swgtool"), "export-city", swg, prefix, "--snapshot", "snapshot/%s.ws" % slug,
                "--area", hv["Name"], c[0], c[1], hv["Radius"]]
        hubs = [hub]
        for t in ini_values(hub, "Town"):
            tf = os.path.join("game", "hubs", t)
            if os.path.exists(tf):
                tv = first_section(tf, "town")
                if tv.get("Center"):  # (a file of places with no town: the Corvette's documents)
                    tc = tv["Center"].split()
                    city += ["--area", tv["Name"], tc[0], tc[1], tv["Radius"]]
                hubs.append(tf)
            else:
                print("warning: %s names a missing town file %s" % (hub, tf), file=sys.stderr)
        # The Legacy's sites on this planet (docs/LEGACY.md), out in the
        # country: exported with its towns, each [site] an area, the file's
        # [place]s the caves and bunkers the snapshot lacks.
        # The planet's landmarks (game/hubs/landmarks/: Fort Tusken, the
        # Massassi temples, the Nightsisters' stronghold...), likewise, and the
        # themeparks' (docs/THEMEPARKS.md: Nym's caves and bunker...), and
        # the dungeons' (docs/DUNGEONS.md: IG-88's compound on Lok...).
        for sites in [os.path.join("game", "hubs", "legacy", "sites", slug + ".ini"),
                      os.path.join("game", "hubs", "themeparks", "sites", slug + ".ini"),
                      os.path.join("game", "hubs", "dungeons", "sites", slug + ".ini"),
                      os.path.join("game", "hubs", "landmarks", slug + ".ini")]:
            if os.path.exists(sites):
                for sv in all_sections(sites, "site"):
                    a = sv["Area"].split()
                    # (Open = yes: its outside floors the terrain is taken
                    # away over however deep, CityArea::open_outside.)
                    city += ["--open-site" if sv.get("Open") == "yes" else "--site", sv["Name"], a[0], a[1], a[2]]
                hubs.append(sites)
        flora = [tool("swgtool"), "export-flora", swg, prefix, "--trn", "terrain/%s.trn" % slug]
        for h in hubs:
            city += ["--hub", h]
            # Trails its hub files lay: level pads for what we place where
            # the ground has no flat (Dathomir's Quarantine Zone camps, IG-88's
            # compound on Lok), or ways up where the ground walls a place in.
            # Those with Flora = no are bare (no trees on a ship's pad: the
            # Trade Outpost's on Dathomir).
            if all_sections(h, "trail"):
                bake += ["--trails", h]
            if any(t.get("Flora") == "no" for t in all_sections(h, "trail")):
                flora += ["--trails", h]
            # The ground levelled under the buildings its [place]s stand as
            # Galaxies levelled it (swg::GroundPad: a terrain layer, the
            # [place]'s TerrainLayer or its template's), for the files that
            # name one: they opt in, so a planet with none keeps its bake.
            if any(p.get("TerrainLayer") for p in all_sections(h, "place")):
                bake += ["--places", h]
        steps[bake_at] = Step("planets", "bake " + slug, bake)
        steps.append(Step("planets", "city " + slug, city))
        # After the city step, always: that step writes the people as well,
        # without the bandits' Battlefront clips this one gives them. Re-run
        # by hand, run this one after it too (emit_recipe keys it so).
        steps.append(Step("planets", "people " + slug, [tool("swgtool"), "export-people", swg, prefix, "--hub", hub,
                                                        "--bf2-lvl", ingame]))
        # Its ground cover on the bake's samples (SwgFlora): <prefix>.flora,
        # .flora.json, the models and sprites in <prefix>_flora/, and the
        # trees and rocks the server collides with (<prefix>.trees). After the
        # city: nothing grows in its buildings.
        steps.append(Step("planets", "flora " + slug, flora))
        # Every building its hub files place with a terrain layer level with
        # its ground on the new bake (swgtool pad-check: one sunk in a
        # hillside or standing in the air fails it). Not the snapshot's: the
        # bake doesn't level them (Galaxies' terrain file did; Lok's one
        # pirate warehouse has a 0.7 m rise 9 m past its walls). A check, so
        # not in the launcher's recipe.
        pads = [tool("swgtool"), "pad-check", swg, prefix]
        for h in hubs:
            pads += ["--hub", h]
        steps.append(Step("planets", "pads " + slug, pads, dev=True))
    # Instances' own worlds (docs/DUNGEONS.md, E1): a bake no planet has (a
    # void: Galaxies' dungeon1, where the Corvettes are) and its places, one
    # area per instance hub (its [hub] Center and Radius).
    instances, cur = [], None
    for ln in open(os.path.join("game", "hubs", "galaxy.ini"), encoding="utf-8"):
        s = ln.strip()
        if s.startswith("["):
            cur = {} if s == "[instance]" else None
            if cur is not None:
                instances.append(cur)
        elif cur is not None and "=" in s and not s.startswith(";"):
            k, v = s.split("=", 1)
            cur.setdefault(k.strip(), v.strip())
    planet_slugs = {p["Bake"].rsplit("/", 1)[-1] for p in planets}
    by_bake, on_maps = {}, {}
    for i in instances:
        slug = i["Bake"].rsplit("/", 1)[-1]
        if "/maps/" in i["Bake"].replace("\\", "/"):
            # On a Battlefront map (Echo Base's Hoth, docs/DUNGEONS.md, H6):
            # the map's export (above) is its world; its people are its
            # instances' (export-people finds all of a bake's in galaxy.ini).
            on_maps.setdefault(i["Bake"], i)
        elif slug not in planet_slugs:
            by_bake.setdefault(slug, []).append(i)
    for bake_rel, i in sorted(on_maps.items()):
        prefix = os.path.normpath(os.path.join("game", "hubs", bake_rel))
        steps.append(Step("planets", "people " + bake_rel.rsplit("/", 1)[-1], [
            tool("swgtool"), "export-people", swg, prefix, "--hub", os.path.join("game", "hubs", i["Hub"]),
            "--bf2-lvl", ingame]))
    for slug, group in sorted(by_bake.items()):
        cx, cz, samples, spacing = VOID_BAKES[slug]
        prefix = os.path.join(OUT, "terrain", slug)
        steps.append(Step("planets", "bake " + slug, [tool("swgtool"), "bake-terrain", swg, prefix, "--trn",
                                                       "terrain/%s.trn" % slug, "--center", str(cx), str(cz),
                                                       "--samples", str(samples), "--spacing", str(spacing),
                                                       "--void", str(VOID_FLOOR)]))
        city = [tool("swgtool"), "export-city", swg, prefix, "--snapshot", "snapshot/%s.ws" % slug]
        hubs = []
        for i in group:
            hub = os.path.join("game", "hubs", i["Hub"])
            if hub in hubs:
                continue
            hv = first_section(hub, "hub")
            c = hv["Center"].split()
            city += ["--area", hv["Name"], c[0], c[1], hv["Radius"]]
            hubs.append(hub)
        # The dungeons' sites on it (docs/DUNGEONS.md, H5: the Star
        # Destroyer, whose interior a later patch deleted by emptying it, so
        # it's read from the patch before).
        sites = os.path.join("game", "hubs", "dungeons", "sites", slug + ".ini")
        if os.path.exists(sites):
            for sv in all_sections(sites, "site"):
                a = sv["Area"].split()
                city += ["--open-site" if sv.get("Open") == "yes" else "--site", sv["Name"], a[0], a[1], a[2]]
            hubs.append(sites)
            city.append("--restore-deleted")
        for h in hubs:
            city += ["--hub", h]
        steps.append(Step("planets", "city " + slug, city))
    steps.append(Step("check", "check", expand="check"))
    return steps


def space_map_steps(bf2):
    return [Step("maps", "space map " + mp, argv) for mp, argv in
            space_assault.commands(bf2, os.path.join(OUT, "maps"), tool("bf2tool"))]


def space_vehicle_steps(bf2, done=None):
    # Each space map's spawns (Class = <side> <atk|def> <class>) and turrets
    # (Class = <class>) not exported yet (or not in `done`). A starfighter is in
    # its side's file; a capital ship's turret is the map's own (spa/<map>.lvl).
    if done is None:
        done = {os.path.basename(p) for p in glob.glob(os.path.join(OUT, "vehicles", "*"))}
    found = {}
    for mp, _era in space_assault.MAPS:
        for f in glob.glob(os.path.join(OUT, "maps", mp, "*.ini")):
            for ln in open(f, encoding="utf-8", errors="replace"):
                m = re.match(r"^\s*Class\s*=\s*(.+?)\s*$", ln)
                if not m:
                    continue
                toks = m.group(1).split()
                if len(toks) >= 3:
                    found.setdefault(toks[2], (toks[0], mp))
                elif len(toks) == 1:
                    found.setdefault(toks[0], (None, mp))
    steps = []
    for cls, (side, mp) in sorted(found.items()):
        if cls in done:
            continue
        if side is None:
            # tur_*: side/tur.lvl's; anything else is a capital ship's, in the map's own level.
            side = "tur" if cls.startswith("tur_") else "spa/" + mp
        steps.append(Step("vehicles", "vehicle " + cls, [tool("bf2tool"), "export-vehicle", bf2, side, cls, "-o",
                                                         os.path.join(OUT, "vehicles", cls)]))
    return steps


def check():
    """The imported_assets paths the repo names that don't exist."""
    needed = required_paths()
    missing = [(p, why) for p, why in needed if not (os.path.exists(p) or os.path.exists(p + ".r32"))]
    return len(needed), sorted(set(missing))


def required_paths():
    """[(path, why)]: every imported_assets path the repo's data and code name
    (a terrain bake's prefix counts if <prefix>.r32 exists)."""
    needed = []

    def need(path, why):
        needed.append((path, why))

    for f in glob.glob(os.path.join("game", "**", "*.ini"), recursive=True):
        if os.path.abspath(f).startswith(os.path.abspath(OUT)):
            continue
        for n, ln in enumerate(open(f, encoding="utf-8", errors="replace"), 1):
            if ln.lstrip().startswith(";"):
                continue
            for m in re.finditer(r"((?:\.\./)+imported_assets/[A-Za-z0-9_./{}-]+)", ln):
                p = os.path.normpath(os.path.join(os.path.dirname(f), m.group(1)))
                for g in (["m", "f"] if "{g}" in p else [""]):
                    need(p.replace("{g}", g), "%s:%d" % (f, n))
    for f in glob.glob(os.path.join("game", "items", "*.ini")):
        for n, ln in enumerate(open(f, encoding="utf-8", errors="replace"), 1):
            m = re.match(r"^Model\s*=\s*(.+?)\s*$", ln)
            for model in (m.group(1).split(",") if m else []):
                if model.strip() == "none":  # no model: worn on the wrist, nothing in the hands
                    continue
                for g in (["m", "f"] if "{g}" in model else [""]):
                    need(os.path.join(OUT, model.strip().replace("{g}", g)), "%s:%d" % (f, n))
    # Held props (the scanner's survey tools, a datapad): export-items'.
    props = os.path.join("game", "items", "held_props.ini")
    for n, ln in enumerate(open(props, encoding="utf-8", errors="replace"), 1):
        m = re.match(r"^Id\s*=\s*(\S+)", ln)
        if m:
            need(os.path.join(OUT, "props", m.group(1), m.group(1) + ".gltf"), "%s:%d" % (props, n))
    for f in glob.glob(os.path.join("game", "battlefields", "*.ini")):
        for ln in open(f, encoding="utf-8", errors="replace"):
            m = re.match(r"^;\s*for (.+?)\.\s*(A spawn|$)", ln)
            for p in (m.group(1).split(",") if m else []):
                if len(p.split()) == 2:
                    cls = p.split()[1]
                    need(os.path.join(OUT, "vehicles", cls, cls + ".ini"), f)
    for p in ["characters/stormtrooper/stormtrooper.gltf", "audio/sounds.json", "hud/hud.json",
              "vehicles/imp_fly_tiefighter_sc/imp_fly_tiefighter.gltf",
              "vehicles/all_fly_xwing_sc/all_fly_xwing.gltf", "terrain/tatooine_mos_eisley.objects.json",
              "ui/swg/ui_gambling.dds", "chat/socials.tsv", "combos/all_hero_luke_jedi.combo",
              # the lightsabers' blades (soldier.gd), each colour's (lightsabers.ini)
              "weapons/bf2/greenlightsabre.png", "weapons/bf2/bluelightsabre.png", "weapons/bf2/redlightsabre.png",
              "weapons/bf2/darkredlightsabre.png", "weapons/bf2/violetlightsaber.png"]:
        need(os.path.join(OUT, p), "game code")
    for sp in ["human", "zabrak", "twilek", "rodian", "moncal", "trandoshan", "wookiee", "ithorian", "bothan",
               "sullustan"]:
        for g in ["male", "female"]:
            need(os.path.join(OUT, "species", "%s_%s" % (sp, g), "%s_%s.gltf" % (sp, g)), "species")
            need(os.path.join(OUT, "species", "%s_%s" % (sp, g), "%s_%s_melee.gltf" % (sp, g)), "species")
    return needed


def run(steps, log_dir):
    os.makedirs(log_dir, exist_ok=True)
    n, failed = 0, []
    queue = list(steps)
    while queue:
        s = queue.pop(0)
        if s.expand == "space_maps":
            queue[0:0] = space_map_steps(ARGS.bf2)
            continue
        if s.expand == "space_vehicles":
            queue[0:0] = space_vehicle_steps(ARGS.bf2)
            continue
        if s.expand == "check":
            count, missing = check()
            for path, why in missing:
                print("missing %s (named in %s)" % (path, why))
            print("check: %d paths, %d missing" % (count, len(missing)))
            if missing:
                failed.append("check")
            continue
        n += 1
        log = os.path.join(log_dir, "%03d_%s.log" % (n, re.sub(r"[^A-Za-z0-9_.-]+", "_", s.label)))
        t = time.time()
        with open(log, "wb") as f:
            f.write((subprocess.list2cmdline(s.argv) + "\n\n").encode())
            f.flush()
            rc = subprocess.run(s.argv, stdout=f, stderr=subprocess.STDOUT).returncode
        note = ""
        if rc == 0 and s.after and s.after[0] == "copy_mode":
            _, mp, mode, tmp = s.after
            src = os.path.join(tmp, "%s_%s.ini" % (mp, mode))
            if os.path.exists(src):
                os.makedirs(os.path.join(OUT, "maps", mp), exist_ok=True)
                shutil.copy2(src, os.path.join(OUT, "maps", mp))
            else:
                rc, note = 1, " (it wrote no %s_%s.ini)" % (mp, mode)
        print("%s %-8s %-40s %s %5.1fs%s" % (time.strftime("%H:%M:%S"), s.phase, s.label,
                                             "ok  " if rc == 0 else "FAIL", time.time() - t, note), flush=True)
        if rc != 0:
            failed.append("%s (log: %s)" % (s.label, log))
    return failed


# Bump a tool's number when its exports change (new data in an existing export,
# a fixed exporter): every recipe step it runs gets a new key, so launchers
# export them again after updating. New or changed commands need no bump.
# A "<tool> <command>" entry bumps that command's steps only.
# bf2tool 2: collision meshes keep their MASK (Polis Massa's vehicle-only walls).
# swgtool export-city 2: terrain taken away over buildings' shallowly buried
# outside floors (a house's step by Mos Eisley's cloning centre).
# swgtool export-species 2: Galaxies' dance and music loops (performing).
# swgtool export-species 3: Galaxies' empty-handed and melee clips (stowed
# weapons; melee by the weapon's kind).
# bf2tool export-vehicle 3, export-effects 4: starfighters' engine glow (Thrust).
# bf2tool export-loadout 3, export-vehicle 4: weapons' bursts, charge (a
# charged spread's most pellets), lock-on, turn rate, cones.
# swgtool export-vehicles 2: the XP-34 turned to face forward.
# swgtool export-people 2: creatures' lair dens.
# swgtool export-species 4: Galaxies' clips for actions (action_looks.ini).
# swgtool export-species 5: Galaxies' emotes' clips (--emotes: the socials').
# swgtool export-species 6: Galaxies' music loops for every instrument (guitar,
# sax, ommni box, organ: game/items/instruments.ini's Perform).
# swgtool export-species 7: Galaxies' dance loops for every dance (jazz, Tatooine
# jazz, breakdance, tumble, pei yi, goofy: core/performance.h).
# swgtool export-flora 2: trees and rocks grown at export (<bake>.trees, which
# the server collides with), none in or by the city's buildings.
# swgtool export-flora 3: rocks without a collision extent of their own get a
# trunk from their drawn mesh (cover: they stop bodies and shots).
# swgtool export-flora 4: none in or by single-storey buildings either (3 m
# walls, floors on the ground: the pirate warehouse, World::structure_solid).
# bf2tool export-character 3: droids' runs and idles get the human bank's legs
# where their own clips leave them out (they hopped along, legs still).
# bf2tool export-character 4: bodies not mirrored (they held their rifles
# left-handed: at the left of the view from their eyes).
# bf2tool export-map 4: a space map's turrets drawn only as the vehicles the
# server places (their map models stayed, floating, when a frigate died).
# bf2tool export-map 5: a capital ship's hull pieces a LinkedShields lists are
# destructibles (999999: never hurt), so shots on the hull wear its shield down.
# swgtool export-structures 2: each building's rooms' floors ([room], where
# decor may stand). swgtool export-city 5: lit lamps and other models whose
# components hold a particle, or name a part whole, export (their glow left
# out) instead of failing.
# bf2tool export-vehicle 6: weapons' targeting (LockOnAngle, LockOffAngle,
# TargetLockMaxDistance, ...Lose): space battles' missile locks.
# bf2tool export-vehicle 7: weapons' AutoAimSize (space battles' aim assist).
# bf2tool export-vehicle 8, export-effects 6: vehicles' ends (DeathSound, a
# walker's FinalExplosion, a turret's wreck, the chunks they fly apart into)
# and their chunks' smoke and landing bursts.
# swgtool export-city 6: Tatooine's starport's back gates open (doors that
# slide up) into tunnels to its courtyard (swg/building_patch.h).
# swgtool export-city 7: a building's walls stop under the floor that runs
# over them (wall_height_below): the Death Watch Bunker's storage room's
# ramp was barred by its floor's edge's wall poking up through it.
# swgtool export-city 8: a hub file's dungeon panels' looks (a [gate]'s,
# [forge]'s or [switch]'s PanelLook, a [container]'s Look: docs/DUNGEONS.md, D2)
# are exported as quest objects' looks are; the Geonosian Bio-Lab's end cave's
# sill lowered (swg/building_patch.h: a patch may change a cell's floor).
# swgtool export-city 9: a hub file's [remove]s leave snapshot objects out
# (Bestine's sandstone wall inside its hospital's corner).
# swgtool export-people 3: creatures' special attack clips (special_1, _2,
# ranged: core/npc_special.h's poses). swgtool export-effects 2: particle
# emitters of version 0014 (the combat specials', creatures' spits).
# swgtool export-species 8, export-character 2 (--body-clips), bf2tool
# export-character 5: the empty-handed run is Galaxies' run_a1 (its plain run
# carries a weapon: the right arm hung stiff and out from the side).
# swgtool export-species 9, export-character 3, bf2tool export-character 6:
# Galaxies' jog in its place.
# swgtool export-species 10: Battlefront II's saber banks whole (human_sabre,
# human_doublesabre, Vader's) in <species>_melee.gltf (--bf2-sabre).
# swgtool export-character 4: a body of its own skeleton (the battle droid's)
# takes the body clips retargeted from the human's; --humanoid-names.
# swgtool export-character 5: a Galaxies body's saber banks in
# <name>_melee.gltf (--bf2-sabre), as a species' (bug report 70).
# swgtool export-character 6: the protocol droid's skeleton (C-3PO) takes
# the humanoid's clips; --swg-anim keys turn joints from their bind pose and
# slide the joints that move (R2-D2's tool arms; bug report 62).
# swgtool export-city 10, export-structures 3: a model's floor-edge walls
# (add_floor_collision's 3 m walls along a floor's uncrossable edges) and
# its solid pieces cut to what's drawn there, or dropped over nothing
# drawn: Galaxies' shuttleports' walls stood 3 m over knee-high kerbs
# (bug reports 54, 57).
# swgtool export-people 4: the people of the instances on a planet's ground
# (galaxy.ini's [instance]s on its bake: their hubs' spawns and [npc]s) and
# encounters' wards ([ward_type]s): Axkva Min, Exar Kun's foes and IG-88
# weren't exported, so weren't drawn (docs/DUNGEONS.md, E1).
# bf2tool export-vehicle 9: the STAP's RiderSeat 1.045 m back (its pose
# carries the hips there; the game keeps only their lift).
# bf2tool export-weapon 4, export-loadout 5: soldiers' weapons' BuildingScale
# and ExplosionBuildingScale (what they do to what a map lets be destroyed),
# AITargetPerson (bots fire a launcher only at vehicles), LockOnAngle,
# LockOffAngle and AutoAimSize.
# bf2tool export-audio 3: a sample bank's entries walked by their end marker,
# not 48 bytes each (common.bnk's 1438th is 56): the starfighters' cannons,
# torpedoes and the other 128 samples after it (bug report 28).
# bf2tool export-weapon 5: a weapon's hardpoints turned as they are (a
# lightsaber's blade runs along its hp_fire's z), a double saber's hp_fire1
# and hp_fire2, and a lightsaber's blades, combo and sounds with its blade
# textures (docs/JEDI.md, J3). export-audio 4: the lightsabers' sounds.
# bf2tool export-map 6: collision spheres (shape 0: Mos Eisley's domes,
# Felucia's plants and wrecks, Utapau's columns) and ellipsoids were left out;
# --drawn-walls gives a model the walls it draws where Battlefront's
# collision has none (Tantive IV's escape pods and front deck: soldiers
# walked through them off the ship, bug report 75).
# swgtool bake-terrain 2: Galaxies' own terrain noise (c998634). Without it
# six planets' bake steps came back to argv they had run with on Nov 28 (the
# old ground's --pad-ramps, --fit-objects and --trails gone), so their keys
# were already in installs' extracted.txt and those installs kept drawing the
# old ground while the server stood everyone on the new (bug reports 77, 81,
# 82). swgtool export-city 11, export-people 5, export-flora 5: what stands on
# a bake (holes, floors, people, ground cover) exported again on the new one.
# bf2tool export-effects 7: a map's weather carries its rain shadows (its
# "rainshadow" regions: Kamino's stations, Hoth's hangars), where its air is
# clear and its storm muffled (bug report 84).
# swgtool export-city 12: no terrain hole over a room where the ground stands
# over its ceiling (a house's cellar, 5 m down, reached out under its walls
# and the street; its holes showed the cellar's roof and the sky round
# every small Tatooine house: bug report 92).
# swgtool export-city 13: the Lucky Despot's gangway has no walls along its
# sides (swg/building_patch.h; bug report 138).
# swgtool export-city 14: a model's convex collision pieces cut back to what's
# drawn inside them any way, not only from above (a Lucky Despot engine's
# cylinder stood as a ledge in the air in Mos Eisley: bug report 143).
# swgtool export-city 15: what of such a piece lies inside what's drawn stays
# (Galaxies draws pillars, walls, steps and rocks as open shells: cut to the
# shell's crossing edges alone, Coronet's arches' pillars kept a sliver).
# swgtool export-city 16, export-structures 4: a building's outside as drawn
# collides from 2.5 m up, its roofs ground and its upper walls walls (bug
# report 175: a rocket jump went over Mos Eisley's houses' 3 m floor-edge
# walls and through their roofs); and the terrain stays over a steep outside
# floor (a cave's rock skirt: bug report 156).
# swgtool export-city 17: a building's outside floor goes where it stands in
# the air, over 0.3 m above the terrain with nothing drawn under it
# (outside_floor_grounded): Jabba's palace's 400 x 610 m floor held people up
# to 40 m over the dunes round it (bug report 180).
# swgtool export-city 18: snapshot objects placed off the planet by mistakes
# in Galaxies' data (swg::off_world: Mos Entha's wall 3,093 km up, a Talus
# bank terminal 35,000 km out of its shed) are left out; Tatooine's collision
# had the wall's box, so World::top() there was 3,093,074 m.
# bf2tool export-vehicle 10: Battlefront's beams (the spider droid's, the
# fighter tanks' and gunships' turrets, the space maps' ship turrets) written
# as beams out to their ordnance's Range, with BeamTime (bug report 168).
# bf2tool export-vehicle 11: vehicles' wheels and treads as [wheel]s (their
# WheelSections: the node whose texture scrolls by speed and turn, and its
# materials), so the Hailfire's hoops and the snail tank's treads roll (bug
# report 194).
# bf2tool export-audio 5: the space maps' music ({side}_spa_amb_*), the title
# screen's (shell_soundtrack) and Galactic Conquest's (metagame_menu_music),
# for the music player and its jukebox (game/audio/music_catalog.gd).
# bf2tool export-hud 4: capture the flag's flags, Battlefront's own: each
# side's pole, standing and carried, and their cloth banners (bug report 104).
# bf2tool export-audio 6: a sample bank's Alias entry (common.bnk's one)
# takes no room in its data: counted in, the 129 samples after it each
# played the wrong stretch of the bank (the starfighters' cannons, torpedoes
# and engines, blast doors: bug report 217). Chainguns' BarrelSound, and the
# sounds every side's and space map's ODFs name (the turrets' guns).
# bf2tool export-vehicle 12, export-weapon 6, export-loadout 6: a chaingun's
# fire sound is its BarrelSound (the tri-fighter's cannon, the Hailfire's,
# the AT-TE's rear gun, the Z-6's fired with a rifle's sound: bug report
# 217).
# bf2tool export-audio 7: every value of a sound key (a flyer's BoostSound
# lists one a speed: bug report 218).
# bf2tool export-vehicle 13: a starfighter's contrails (Contrail: each
# ContrailEffect where it's attached, its least speed and its scales) and
# its BoostSounds (bug report 218).
# bf2tool export-effects 8: soldier classes' JetEffect (rep_sfx_jetpack, the
# flame of our jetpacks: game/rendering/soldier.gd).
# swgtool export-city 19, export-structures 5: models' collision put on
# their drawn walls where it stood off them (fit_to_drawn, bug report 214):
# shots, scorch marks and bodies stop at the walls as drawn, not 2 to 12 cm
# inside them or 30 cm out in front.
# swgtool export-city 20: the guild theaters' backstage, out past their back
# wall, in its own glTF node, drawn only from inside (bug report 228: its
# floor hung in the street beside Mos Eisley's theater).
# swgtool export-city 21: the terrain stays over a drawn ramp's buried foot
# where the building's walked outside floor is at the ground over it (bug
# report 238: a pit in Mos Eisley's street at the Lucky Despot's gangway).
# swgtool export-city 22, export-structures 6: a floor-edge wall's piece goes
# only for drawn faces steeper than 55 degrees, which core::World stops a body
# at, and none gentler is put in for one (admin report 282: a player walked
# up the Darklighter cave's 48-degree rock past its first tunnel's edge and
# the back panel left there shut him in).
# swgtool export-city 23: a model's outside floor placed outdoors goes where
# it stands in the air, as a building's does (outside_floor_grounded), held
# up by its own drawn floors (model_drawn_floors), unless it draws none
# where they are (draws_any_floor: the Sarlacc pit's rim): a filler
# building's yard floated 2.4 m over the sand at Wayfar's south-west edge,
# its edge an unseen ledge 0.95 m high (admin report 287: "invisible wall in
# front of me").
# swgtool export-city 24: a building's outside's extent goes where it stands
# in its rooms, as its drawn outside's roofs and walls do (a player's report,
# 2026-12-28, of basements and dungeons that can't be got into: the Rancher's
# house on Tatooine, whose foyer's doorway an extent box's side shut and whose
# stairs down to its cellar, where hot_honor's Intercom is, a box's lid capped);
# a site may say Open = yes (Endor's Death Watch Bunker's trench); rooms'
# ceilings that stand for rock stop shots, and ones out in the open in a hole
# stop everything (shots up through caves' rock and out of the ground); a cell
# with "elevator" anywhere in its name is a lift (the Emperor's Retreat's).
# swgtool export-city 25: the Imperial guard houses' roof counters are
# walked off (building_patch: their roof floor's edges along the counter
# open; a strip of those edges' walls left at chest height over the counter
# trapped whoever jumped onto it, a player's report, 2026-12-29, report 353).
# swgtool export-city 26, export-structures 7: a floor-edge wall the floor
# runs over along only part of its length is lowered only there, piece by
# piece (wall_pieces_below), not along all of it (admin report 372: the top
# of the stairs up to Jabba's dais, half under the ledge before his throne,
# had a 0.31 m wall along its other half too, over a gap in the floor, and
# a player stepped over it and fell through the throne room's floor).
# swgtool export-city 27: a cave's room's floor runs on over its drawn rock
# where that rock is a slope a body walks (55 degrees or less) level with
# the floor's edge, up to 1.5 m up or down, with headroom over it and clear
# of the doorways (extend_floor_over_drawn), and its walls go where that rock
# ends: Galaxies' cave floors stop short of the drawn floor, and the walls
# along their edges stood in the open in front of the rock (admin report
# 379: "little invisible walls", the sand splitter knaves' cave near Wayfar).
# The terrain's holes and covers still follow Galaxies' own floors.
# swgtool export-city 28: the terrain standing up to 2.5 m over a cave's
# carried floor inside its room (a meter under its ceiling) is a lid in the
# terrain's holes (core TerrainHoles::lid_cell, 3): there from above only, so
# it holds anyone who comes onto it off the ground as before, and from the
# cave's floor it's neither in the way nor drawn (it stood 0.3 to 2.2 m over
# the floor in five caves: swbfo_hub_audit --caves, TERRAIN IN ROOM). No roof
# in the open goes over a lid.
# swgtool export-city 29, export-structures 8: a building's outside's extent
# (its collision box, Galaxies' for characters outside) is left out in its
# ways in from outside (its cell 0's passable portals: DoorwayIndex). The
# Rancher's house on Tatooine is two boxes, and the face of one stood 0.3 m
# out from its front door from 0.3 m over the threshold up, so nobody got in
# (swbfo_hub_audit --quests: the Rancher's Wife and hot_honor's Intercom
# SHUT IN).
# (No bump) swgtool export-city: a hub file's [place], [service], [vendor]
# or war terminal with no Height stands on core::placed_floor, the rule a
# quest object with none stands by (the first floor down from the hub's
# floor_reach with room over it, else the terrain), not on the terrain under
# it whatever's there. Every planet's export came out the same (0.1 mm at
# most: the floor's found by a ray), so nothing re-runs; it's for what's
# placed from now on (city_export_test: placed_without_height).
# (No bump) swgtool bake-terrain: a [trail] with Cut = no only raises the
# ground, its bed and banks (a hill over a raised cave's first tunnel where
# it ran out of the ground behind the cave's rock: Talus's Selonian Den and
# Arachne Cave, Dathomir's Spiderclan Breeding Cave; admin reports 376 and
# 377). Other trails lay as before, and the planets whose hub files have one
# bake with new trail facts.
# swgtool export-people 6: Galaxies' fliers (mynocks, bats, moths, kai-toks,
# reptilian fliers: those whose animation table stands them in a hover)
# hover in their idle, walk, run, attack and flinch, their fall to the
# ground (admin report 293: mynocks sat sunk in the sand to their wings).
# swgtool export-people 7: the named theme-park people whose Galaxies
# template wears nothing (Galaxies' server dressed them) wear what SWGEmu's
# outfit groups give them (named_npc_outfit: Huff Darklighter, Kaja Or'Zee,
# Inquisitor Loam Redge, Reelo Baruk); they stood naked (admin report 371).
# bf2tool export-vehicle 14: each [weapon]'s hardpoints its shots leave by turns
# (FirePoints: bug report 265, the game draws its bolts from them).
# bf2tool export-map 7: shapes a class names under VehicleCollisionOnly stop
# vehicles only, not soldiers or bolts (admin reports 312/313: Geonosis's
# rock clusters and Techno Union hull blocked shots past their models).
# bf2tool export-shell 1: shell.lvl's textures, for the title and Character Select.
# (No bump) swgtool bake-terrain --places: the ground levelled under [place]d
# buildings by their terrain layers (swg::GroundPad; Janus's warehouse south
# of Anchorhead stood 4.8 m under a hillside, player report 2026-12-27). The
# planets whose hub files name a TerrainLayer bake with new argv, which keys
# their city, people and flora steps again (assign_keys' bake_extra).
# bf2tool export-weapon 7, export-loadout 7: a weapon's TriggerSingle (a
# press each, held or not): the wrist rockets' (bug report 334: held, all
# three left at once).
# bf2tool export-character 7: General Grievous's own clips (his bank's
# stands, runs, crouches, jumps and landings; the human clips retargeted onto
# his bones for the rest), a hold point, his own melee file and Galaxies'
# clips: his head was drawn sunk in his chest.
# bf2tool export-character 8: every bodysuit keeps its own proportions (its
# bones at their own lengths, its hips moved as far as its legs fold, its feet
# on the floor): each was stretched to a human's (Yoda on human legs).
# bf2tool export-weapon 8, export-loadout 8, export-vehicle 15, export-effects 9,
# export-audio 8 (admin reports 357, 358: a starfighter struck and blown up
# showed and sounded nothing): a weapon's burst on a vehicle's hull and on a
# ship's shield (ImpactEffectRigid, ImpactEffectShield), the sound it strikes
# a vehicle with (ImpactSound: its ordnance's CollisionSound, a starfighter's
# lasers' com_veh_laser_imp_exp) and how its explosion shakes the view
# (ExplosionShake: Shake, ShakeLength, ShakeRadius); a vehicle's explosion's
# shake and its debris ([debris]: its explosion's NumChunks of
# com_mediumchunk1, exported beside it, trailing com_sfx_chunktrail); the
# explosions' debris trails (com_sfx_chunktrail, com_sfx_chunktrail_xs); and
# the ordnance's CollisionSounds (the snowspeeder's harpoon's
# all_weap_fly_snowspeeder_towcable_attach, com_sticky_stick).
# bf2tool export-vehicle 16: a flyer's box landed (LandedBounds: its takeoff
# clip's first frame, where that pose isn't its model's own: the droid
# starfighter stands on its folded wings, its body 5 m up, and its box lay
# flat on the sand under it; admin report 375). And a flyer's solids landed
# (LandedSolid: boxes round the columns of what's drawn of that pose low
# enough to walk into), which players on foot meet; swgtool export-ships 4
# writes a Galaxies ship's, its wings shut, for galaxies_ship_classes.py (the
# owner, 2026-12-30: "yes, landed ships should block players"). And a ground
# vehicle's (Solid: the same boxes of a hover vehicle's or turret's model, a
# walker's through every step of its clips), which players on foot meet
# outside towns (the owner, 2026-12-30: "lets handle speedersm tanks walkers
# bots and creatures then").
# bf2tool export-vehicle 17: a walker's Solid from its rest pose only, not
# every step of its clips: the AT-AT's swept foot pads, which nearly meet
# under its middle, walled in the space under its belly, so no one could
# walk in there (the owner's decision, 2026-12-30: rest-pose solids; a
# walker on the move leaves them, as the moving-vehicle shove covers).
# swgtool export-people 8: Barada (Wayfar), Klaatu (the Corellian corvette),
# Lord Hethrir (Theed) and Mara Jade (Endor), whose Galaxies templates are
# bodies of their own that Galaxies' server dressed, wear SWGEmu's outfits for
# them (named_npc_outfit); they stood naked (admin report 385).
# swgtool export-people 9: Mara Jade, Leia Organa, Mon Mothma, the Aqualish
# women and Bela Vistal's marksman trainer walk with the women's walk: a body
# of a person's own (mara_jade.sat) goes by its template's gender, and a
# species' body by the "f" in its file's name anywhere (aqualish_f_01.sat),
# not only at its end (walks_as_woman; the owner, 2026-12-31).
# swgtool export-flora 6: nothing grows within reach of the terrain's holes
# (taken away, hidden or lids: export-city's rooms), where a sample's ground
# cover or a tree would stand in a room: trees and grass stood in the Skaak
# Tipper hideout's domes on Naboo, 34 m across, farther than the clearance
# from any wall (bug report 395; swg::samples_near_holes).
# swgtool export-species 11: <species>_social.gltf, Galaxies' drinking clips
# (--social; the cantinas' patrons).
# swgtool export-people 10: a body whose skeleton has no clips of its own moves
# by the table its appearance names (a Gamorrean, a Gungan, IG-88, Ephant Mon
# stood in their bind pose), floating droids idle, and the cantinas' scenery
# keeps its skeleton's emotes (Max Rebo's emt_play_organ).
EXPORT_VERSIONS = {"bf2tool": 3, "bf2tool export-weapon": 8, "bf2tool export-map": 7, "bf2tool export-vehicle": 17, "bf2tool export-effects": 9,
                   "bf2tool export-loadout": 8, "bf2tool export-character": 8, "bf2tool export-hud": 4,
                   "bf2tool export-loadscreens": 2, "bf2tool export-shell": 1, "bf2tool export-audio": 8, "swgtool": 1,
                   "swgtool export-city": 29, "swgtool export-ui-skin": 3, "swgtool bake-terrain": 2, "swgtool export-species": 11, "swgtool export-character": 6,
                   "swgtool export-vehicles": 2, "swgtool export-structures": 8, "swgtool export-decor": 1, "swgtool export-people": 10,
                   "swgtool export-effects": 2, "swgtool export-flora": 6, "swgtool export-ships": 4,
                   # (At the tools' own versions, which they had before: a
                   # bump to one command's re-runs only its steps.)
                   "bf2tool export-combos": 3, "swgtool export-items": 1, "swgtool export-socials": 1,
                   "swgtool extract-list": 1}
# swgtool export-ui-skin 2: Galaxies' radar ring (ui_radar_2) for the UI skin's
# open-world HUD.
# swgtool export-ui-skin 3: Galaxies' planetary map pictures (ui_map_*) for
# the UI skin's world map, zoomed out.

# A step's key (step_key) changes exactly when what the step makes would: its
# command, its tool's export version, the repo files it reads whole, and of the
# files it reads only in part, just that part (the "facts": the [trail]s a bake
# lays, the clips an Animation line names, the looks a quest object or a
# town's people have). So an edit to a quest's text, a spawn's level or a
# hub's dialogue re-exports nothing on players' machines (2026-12-24: one line
# of Tatooine's Legacy quests had every planet's city, people and Naboo's bake
# run again). Each reader below mirrors the C++ that reads the file; one that
# reads less than the tool does would leave players with stale exports, so a
# change to a reader goes with a change to its tool's code, and the other way
# round. tools/assets/recipe_keys_test.py checks both directions.

# Repo files a command reads whole without naming them. export-items reads the
# whole catalog: swg_catalog.ini and every file its Path lines pull in (see
# implicit_inputs), so a worn item added to dungeons.ini exports again; and
# export-decor its catalog's [include]s (core ItemCatalog::load).
IMPLICIT_INPUTS = {"export-items": [os.path.join("game", "items", "swg_catalog.ini"),
                                     os.path.join("game", "items", "held_props.ini")]}
_INI_SPACE = " \t\n\v\f\r"  # C isspace
_ASCII_LOWER = str.maketrans("ABCDEFGHIJKLMNOPQRSTUVWXYZ", "abcdefghijklmnopqrstuvwxyz")


_INI_READ = {}  # read_ini's, while assign_keys runs


def read_ini(path):
    """A file as core::Ini::parse reads it (core/src/ini.cpp): [[section,
    [[key, value], ...]], ...], the values before any [section] under "";
    None if it can't be read (where Ini::load throws)."""
    if path in _INI_READ:
        return _INI_READ[path]
    _INI_READ[path] = sections = _read_ini(path)
    return sections


def _read_ini(path):
    try:
        with open(path, "rb") as f:
            text = f.read().decode("latin-1")
    except OSError:
        return None
    sections = [["", []]]
    for line in text.split("\n"):
        line = line.strip(_INI_SPACE)
        if not line or line[0] in ";#":
            continue
        if line[0] == "[" and line[-1] == "]":
            sections.append([line[1:-1].strip(_INI_SPACE), []])
            continue
        eq = line.find("=")
        if eq < 0:
            continue
        value = line[eq + 1:].strip(_INI_SPACE)
        if len(value) >= 2 and value[0] == '"' and value[-1] == '"':
            value = value[1:-1]
        sections[-1][1].append([line[:eq].strip(_INI_SPACE), value])
    return sections


def ini_get(values, key):
    """Ini::Section::get: the last value of `key`, any case; None if none."""
    found, key = None, key.translate(_ASCII_LOWER)
    for k, v in values:
        if k.translate(_ASCII_LOWER) == key:
            found = v
    return found


def ini_section(sections, name):
    """Ini::section: the first section of `name`, any case (its values)."""
    name = name.translate(_ASCII_LOWER)
    for n, values in sections or []:
        if n.translate(_ASCII_LOWER) == name:
            return values
    return None


def normalize_planet(name):
    """core::normalize_planet: letters and digits, lower case."""
    return "".join(c for c in name if c.isascii() and c.isalnum()).translate(_ASCII_LOWER)


def _hub_dir(hub):
    return os.path.dirname(hub)


def _path_parts(p):
    return [s for s in re.split(r"[\\/]+", p) if s]


def quest_looks(hub, key, planet):
    """city_export.cpp's quest_looks, from the hub's quest files only (its
    [hub]'s Quests = lines: files, or folders of .ini files): the `key`
    (Template, an escort's Follower) of each [step] on `planet` (the step's
    Planet, else its quest's; none: any), each of a ;-separated list, once, in
    order. A file that can't be read is named instead (the export fails)."""
    main = ini_section(read_ini(hub), "hub")
    if main is None:
        return []
    files = []
    for k, v in main:
        if k != "Quests":
            continue
        p = os.path.join(_hub_dir(hub), v)
        if os.path.isdir(p):
            files += [os.path.join(p, f) for f in os.listdir(p)
                      if os.path.splitext(f)[1] == ".ini" and os.path.isfile(os.path.join(p, f))]
        elif os.path.exists(p):
            files.append(p)
    out = []
    for f in sorted(files, key=_path_parts):
        quests = read_ini(f)
        if quests is None:
            out.append("\0unreadable " + f.replace("\\", "/"))
            continue
        quest_planet = ""
        for name, values in quests:
            if name == "quest":
                quest_planet = normalize_planet(ini_get(values, "Planet") or "")
                continue
            if name != "step":
                continue
            p = ini_get(values, "Planet")
            step_planet = normalize_planet(p) if p is not None else quest_planet
            if step_planet and step_planet != planet:
                continue
            for one in (ini_get(values, key) or "").split(";"):
                one = one.strip(" \t")
                if one and one not in out:
                    out.append(one)
    return out


def bake_planet(bake):
    """The planet a bake prefix is (city_export.cpp: its file name)."""
    return normalize_planet(_path_parts(bake)[-1] if _path_parts(bake) else "")


def people_looks(hub, bake):
    """What city_export.cpp's export_people exports for a hub file on a bake,
    in its order: [[template, outlaw], ...] (outlaws get Battlefront's rifle
    clips in export-people) and the lairs' still looks. Its [npc]s' and
    [crowd]s' and its Town files' Templates; its Spawns files' creature,
    outlaw and ward types (and lairs), and those of the instances on the bake
    (galaxy.ini) with their [npc]s; faction_troops.ini's outlaws;
    specialists.ini's companions; its quests' escorts (Follower). Files that
    can't be read are named instead (the export fails)."""
    looks, still, unreadable = [], [], []

    def add(tpl, outlaw):
        if tpl.startswith("characters/"):
            return
        for look in looks:
            if look[0] == tpl:
                look[1] = look[1] or outlaw
                return
        looks.append([tpl, outlaw])

    def load(p):
        s = read_ini(p)
        if s is None:
            unreadable.append(p.replace("\\", "/"))
        return s or []

    hub_ini = load(hub)
    files = [hub_ini]
    main = ini_section(hub_ini, "hub")
    if main is not None:
        files += [load(os.path.join(_hub_dir(hub), v)) for k, v in main if k == "Town"]
    for f in files:
        for name, values in f:
            if name in ("npc", "crowd"):
                for k, v in values:
                    if k == "Template":
                        add(v, False)
    spawn_files = []

    def add_spawns(ini, d):
        m = ini_section(ini, "hub")
        if m is not None:
            spawn_files.extend(os.path.join(d, v) for k, v in m if k == "Spawns")

    add_spawns(hub_ini, _hub_dir(hub))
    hubs_dir = _hub_dir(hub)
    if (not os.path.exists(os.path.join(hubs_dir, "galaxy.ini")) and
            os.path.exists(os.path.join(os.path.dirname(hubs_dir), "galaxy.ini"))):
        hubs_dir = os.path.dirname(hubs_dir)
    galaxy = os.path.join(hubs_dir, "galaxy.ini")
    if os.path.exists(galaxy) and bake:
        ours = os.path.normcase(os.path.abspath(bake))
        for name, values in load(galaxy):
            b, ih = ini_get(values, "Bake"), ini_get(values, "Hub")
            if name != "instance" or b is None or ih is None:
                continue
            if os.path.normcase(os.path.abspath(os.path.join(hubs_dir, b))) != ours:
                continue
            path = os.path.join(hubs_dir, ih)
            if not os.path.exists(path):
                continue
            instance = load(path)
            add_spawns(instance, os.path.dirname(path))
            for pname, pvalues in instance:
                tpl = ini_get(pvalues, "Template")
                if pname == "npc" and tpl is not None:
                    add(tpl, False)
    for sp in spawn_files:
        for name, values in load(sp):
            if name in ("creature_type", "bandit_type", "ward_type"):
                tpl = ini_get(values, "Template")
                if tpl is not None:
                    add(tpl, name != "creature_type")
            if name == "creature_type":
                lair = ini_get(values, "Lair")
                if lair is not None and lair not in still:
                    still.append(lair)
    troops = os.path.join(hubs_dir, "faction_troops.ini")
    if os.path.exists(troops):
        for name, values in load(troops):
            tpl = ini_get(values, "Template")
            if name == "bandit_type" and tpl is not None:
                add(tpl, True)
    # The cantina crowds on this bake (game/cantinas/*.ini: [cantina] bake,
    # each [spot*]'s look).
    for c in sorted(glob.glob(os.path.join(os.path.dirname(hubs_dir), "cantinas", "*.ini"))):
        layout = load(c)
        of = ini_get(ini_section(layout, "cantina") or [], "bake")
        if not bake or of is None or of.replace('"', "") != os.path.basename(bake):
            continue
        for name, values in layout:
            look = ini_get(values, "look")
            if name.startswith("spot") and look is not None:
                add("object/mobile/shared_%s.iff" % look.replace('"', ""), False)
    specialists = os.path.join(os.path.dirname(hubs_dir), "professions", "specialists.ini")
    if os.path.exists(specialists):
        for name, values in load(specialists):
            tpl = ini_get(values, "Look")
            if name == "companion" and tpl is not None:
                add(tpl, False)
    for look in quest_looks(hub, "Follower", bake_planet(bake)):
        add(look, False)
    return looks, still, unreadable


def city_people(hub, bake, people_hub):
    """The people export-city writes for one of its hub files (export_people,
    with Galaxies' own clips for all of them) that no export-people step
    writes again after it: with `people_hub` (that bake's export-people step's
    hub: emit_recipe runs it after the city step whenever the city step runs),
    only the looks it doesn't export too."""
    looks, still, unreadable = people_looks(hub, bake)
    if people_hub:
        p_looks, p_still, _ = people_looks(people_hub, bake)
        again = {t for t, _ in p_looks}
        looks = [look for look in looks if look[0] not in again]
        still = [s for s in still if s not in p_still]
    return [[t for t, _ in looks], still, unreadable]


def trail_sections(path):
    """The [trail]s swgtool's read_trails lays from a hub file (bake-terrain
    and export-flora --trails), each [[key, value], ...]."""
    s = read_ini(path)
    return None if s is None else [values for name, values in s if name == "trail"]


def pad_place_sections(path):
    """The [place]s swgtool bake-terrain --places may level ground under (a
    building's, or one naming a TerrainLayer), each [[key, value], ...]."""
    s = read_ini(path)
    return None if s is None else [values for name, values in s if name == "place" and any(
        (k == "Template" and v.startswith("object/building/")) or k == "TerrainLayer" for k, v in values)]


def clip_lines(path):
    """The clips swg add_clips_from_ini (tools/swg/body_clips.cpp) takes from
    an ini (--clips-from: action_looks.ini): each line's Animation or
    SelfAnimation, once, in order."""
    try:
        with open(path, "rb") as f:
            text = f.read().decode("latin-1")
    except OSError:
        return None
    out = []
    for line in text.split("\n"):
        eq = line.find("=")
        if eq < 0 or line[:eq].strip(" \t\r") not in ("Animation", "SelfAnimation"):
            continue
        clip = line[eq + 1:].strip(" \t\r")
        if clip and clip not in out:
            out.append(clip)
    return out


def implicit_inputs(command, argv=()):
    files = list(IMPLICIT_INPUTS.get(command, []))
    if command == "export-items":
        catalog = os.path.join("game", "items", "swg_catalog.ini")
        files += [os.path.join("game", "items", p) for p in ini_values(catalog, "Path")]
    if command == "export-decor" and len(argv) > 3:
        # Its catalog read as one with each [include]d file (core
        # ItemCatalog::load).
        for name, values in read_ini(argv[3]) or []:
            path = ini_get(values, "Path")
            if name == "include" and path is not None:
                files.append(os.path.join(os.path.dirname(argv[3]), path))
    return files


def _options(argv, flag):
    return [argv[i + 1] for i in range(len(argv) - 1) if argv[i] == flag]


def step_key(argv, copy, people_hubs=None):
    """A recipe step's key: its command, its tool's export version, the
    contents of the repo files it reads whole (those its argv names, a city's
    Town files, IMPLICIT_INPUTS) and the parts it reads of the others (the
    readers above). `people_hubs`: each bake's export-people step's hub
    (city_people)."""
    h = hashlib.sha256(json.dumps([argv, copy]).encode())
    exe = os.path.splitext(os.path.basename(argv[0]))[0]
    command = argv[1] if len(argv) > 1 else ""
    version = EXPORT_VERSIONS.get(exe, 0)
    if len(argv) > 1:
        version = EXPORT_VERSIONS.get("%s %s" % (exe, argv[1]), version)
    h.update(("%s=%d" % (exe, version)).encode())
    in_part, facts = set(), []
    if command in ("bake-terrain", "export-flora"):
        for t in _options(argv, "--trails"):
            in_part.add(t)
            facts.append(["trails", t.replace("\\", "/"), trail_sections(t)])
        for t in _options(argv, "--places"):
            in_part.add(t)
            facts.append(["places", t.replace("\\", "/"), pad_place_sections(t)])
    elif command in ("export-character", "export-species"):
        for t in _options(argv, "--clips-from"):
            in_part.add(t)
            facts.append(["clips", t.replace("\\", "/"), clip_lines(t)])
    elif command == "export-people" and len(argv) > 3:
        for t in _options(argv, "--hub"):
            in_part.add(t)
            facts.append(["people", t.replace("\\", "/")] + list(people_looks(t, argv[3])))
    # (Not what a step writes: a loadout's .ini, the socials' .tsv.)
    out_dir = os.path.normcase(os.path.normpath(OUT)) + os.sep
    inputs = [t for t in argv[1:] if not t.startswith("{") and t not in in_part and os.path.isfile(t) and
              not os.path.normcase(os.path.normpath(t)).startswith(out_dir)]
    if command == "export-city" and len(argv) > 3:
        planet = bake_planet(argv[3])
        for t in _options(argv, "--hub"):
            # Its towns' files, whole (their places, people and panels); its
            # quest objects' looks on this planet (the "looks" export_city
            # writes); the people it exports.
            inputs += [os.path.join("game", "hubs", v) for v in ini_values(t, "Town")]
            inputs += [os.path.join(_hub_dir(t), v) for k, v in ini_section(read_ini(t), "hub") or [] if k == "Town"]
            facts.append(["quest objects", t.replace("\\", "/"), quest_looks(t, "Template", planet)])
            facts.append(["people", t.replace("\\", "/")] +
                         city_people(t, argv[3], (people_hubs or {}).get(argv[3])))
    inputs += implicit_inputs(command, argv)
    for f in sorted(set(inputs)):
        if os.path.isfile(f):
            h.update(f.replace("\\", "/").encode())
            with open(f, "rb") as fh:
                h.update(hashlib.sha256(fh.read().replace(b"\r\n", b"\n")).digest())
    if facts:
        h.update(b"\0facts\0" + json.dumps(facts, sort_keys=True).encode("utf-8"))
    return h.hexdigest()[:16]


def assign_keys(entries):
    """Each recipe entry's "key" (step_key), with what a step reads of
    earlier steps' output folded in: a bake given options past the plain ones
    keys its planet's later steps; a city step its planet's people and flora."""
    _INI_READ.clear()
    # A planet's later steps read its bake: those of a bake given options past
    # the plain ones (Endor's --lake-beds) are keyed on them too, so they
    # export again on the new heights. Plain bakes' steps keep their keys.
    bake_extra = {e["argv"][3]: e["argv"][13:] for e in entries if e["argv"][1:2] == ["bake-terrain"]}
    people_hubs = {e["argv"][3]: _options(e["argv"], "--hub")[0] for e in entries
                   if e["argv"][1:2] == ["export-people"] and len(e["argv"]) > 3 and _options(e["argv"], "--hub")}
    for e in entries:
        e["key"] = step_key(e["argv"], e.get("copy"), people_hubs)
        argv = e["argv"]
        extra = bake_extra.get(argv[3]) if len(argv) > 3 and argv[1] != "bake-terrain" else None
        if extra:
            e["key"] = hashlib.sha256((e["key"] + json.dumps(extra)).encode()).hexdigest()[:16]
    # export-city writes its hubs' people too (export_city's per-hub
    # export_people), without the Battlefront rifle clips a bandit's look
    # gets from the people step after it (--bf2-lvl). So a city step run
    # again on its own leaves the planet's bandits on Galaxies' clips: drawn
    # as townspeople, never falling Battlefront's way (Tatooine's, Talus's and
    # Dathomir's after their city steps were re-run on 2026-12-21, and every
    # planet's on a launcher after export-city 18). A people step is keyed on
    # its planet's city step's key as well, so it runs again whenever that does.
    # And a flora step: nothing grows within 4 m of what the city step placed
    # (export-flora reads its collision), so it runs again after it too.
    city_keys = {e["argv"][3]: e["key"] for e in entries
                 if e["argv"][1:2] == ["export-city"] and len(e["argv"]) > 3}
    for e in entries:
        if e["argv"][1:2] in (["export-people"], ["export-flora"]) and len(e["argv"]) > 3 and \
                e["argv"][3] in city_keys:
            e["key"] = hashlib.sha256((e["key"] + city_keys[e["argv"][3]]).encode()).hexdigest()[:16]
    _INI_READ.clear()


# The keys steps had under the scheme before 2026-12-24's (each hub's whole
# quest folders, spawn files and so on), as 2026.12.24.4's recipe gave them,
# with the key each had then under this one (tools/assets/recipe_key_aliases.json).
# A step whose key now is that one gets its old key as "also_done_as": the
# launcher counts it done under either, so the change of scheme re-runs
# nothing. Only steps whose output then came from no more than the old key
# covered are listed (none of the flora steps, which now also follow their
# city's; nor decor, now keyed on its catalog's includes).
KEY_ALIASES = os.path.join(HERE, "recipe_key_aliases.json")


def add_key_aliases(entries):
    try:
        with open(KEY_ALIASES, encoding="utf-8") as f:
            table = json.load(f)["steps"]
    except OSError:
        return
    for e in entries:
        old, then = table.get(e["label"], (None, None))
        if old and then == e["key"] and old != e["key"]:
            e["also_done_as"] = [old]


def emit_recipe(path, bf2):
    """The launcher's recipe (docs/DISTRIBUTION.md): every step as argv with
    placeholders, run from the install dir (laid out like the repo root):
    {tools} its tools folder, {bf2} Battlefront II's _lvl_pc, {swg} the Galaxies
    sources, {scratch} a temp folder. The space maps' options and the space
    vehicles are worked out here, from this machine's Battlefront II and
    imported_assets (Battlefront's data is the same on every release)."""
    tools_prefix = os.path.dirname(tool("bf2tool"))

    def template(argv):
        out = []
        for t in argv:
            t = t.replace(tools_prefix + os.sep, "{tools}" + os.sep)
            if t.startswith(bf2):
                t = "{bf2}" + t[len(bf2):]
            out.append(t)
        return out

    steps = plan(bf2, "{swg}", "{scratch}")
    planned_vehicles = {s.argv[4] for s in steps if s.argv and s.label.startswith("vehicle ")}
    entries, required = [], []
    for s in steps:
        if s.dev:
            continue
        if s.expand == "space_maps":
            group = space_map_steps(bf2)
        elif s.expand == "space_vehicles":
            group = space_vehicle_steps(bf2, done=planned_vehicles)
        elif s.expand == "check":
            needed = required_paths()
            required = sorted({p for p, _why in needed})
            # A path the recipe requires but this machine's export never made
            # can't be made on a player's either: their extraction would end
            # in "expected files weren't made" every time. Refuse to ship it.
            absent = sorted({(p, why) for p, why in needed
                             if not os.path.exists(p) and not os.path.exists(p + ".r32")})
            if absent:
                for p, why in absent[:20]:
                    print("required but not exported: %s  (named by %s)" % (p, why), file=sys.stderr)
                sys.exit("%d required path(s) missing from %s; export them, or fix what names them, "
                         "before emitting a recipe" % (len(absent), OUT))
            continue
        else:
            group = [s]
        for g in group:
            e = {"phase": g.phase, "label": g.label, "argv": template(g.argv)}
            if g.after and g.after[0] == "copy_mode":
                _, mp, mode, tmp = g.after
                e["copy"] = {"from": os.path.join(tmp, "%s_%s.ini" % (mp, mode)),
                             "to_dir": os.path.join(OUT, "maps", mp)}
            entries.append(e)
    assign_keys(entries)
    add_key_aliases(entries)
    try:
        commit = subprocess.run(["git", "rev-parse", "HEAD"], capture_output=True, text=True).stdout.strip()
    except OSError:
        commit = ""
    recipe = {"format": 1, "commit": commit, "out": OUT, "steps": entries, "required": required}
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        json.dump(recipe, f, indent=1)
        f.write("\n")
    print("wrote %s: %d steps, %d required paths" % (path, len(entries), len(required)))


def main():
    global ARGS
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("phases", nargs="*", metavar="phase", help="any of: " + ", ".join(PHASES) + " (default: all)")
    ap.add_argument("--bf2", default=DEFAULT_BF2, help="Battlefront II's GameData\\Data\\_lvl_pc")
    ap.add_argument("--swg", help="a folder of Galaxies .tre archives swgtool reads (not encrypted ones)")
    ap.add_argument("--list", action="store_true", help="print the commands, run nothing")
    ap.add_argument("--logs", default=None, help="where each step's log goes (default: a temp folder)")
    ap.add_argument("--emit-recipe", metavar="FILE", help="write the launcher's recipe (JSON) and run nothing")
    ARGS = ap.parse_args()
    phases = ARGS.phases or PHASES
    if set(phases) - set(PHASES):
        sys.exit("unknown phase %s (phases: %s)" % (", ".join(sorted(set(phases) - set(PHASES))), ", ".join(PHASES)))
    if not os.path.exists(os.path.join("game", "battlefields")):
        sys.exit("run from the repository root")
    if not os.path.exists(os.path.join(ARGS.bf2, "ingame.lvl")):
        sys.exit("no Battlefront II at %s: pass --bf2 <...\\GameData\\Data\\_lvl_pc>" % ARGS.bf2)
    if ARGS.emit_recipe:
        return emit_recipe(ARGS.emit_recipe, ARGS.bf2)
    if ({"swg", "planets"} & set(phases)) and not ARGS.swg:
        sys.exit("the swg and planets phases need --swg <folder of Galaxies .tre archives>")
    scratch = tempfile.mkdtemp(prefix="swbfo_modes_")
    steps = [s for s in plan(ARGS.bf2, ARGS.swg or "<swg>", scratch) if s.phase in phases]
    if ARGS.list:
        for s in steps:
            if s.expand == "space_maps":
                for m in space_map_steps(ARGS.bf2):
                    print(m.phase, "|", m.label, "|", subprocess.list2cmdline(m.argv))
            else:
                print(s.phase, "|", s.label, "|", subprocess.list2cmdline(s.argv) if s.argv else
                      "(%s: worked out when it runs)" % s.expand)
        return
    for exe in ["bf2tool", "swgtool"]:
        if not os.path.exists(tool(exe)):
            sys.exit("no %s: build it first (cmake --build build\\msvc --config Release --target %s)" % (tool(exe), exe))
    log_dir = ARGS.logs or tempfile.mkdtemp(prefix="swbfo_rebuild_logs_")
    print("logs:", log_dir)
    failed = run(steps, log_dir)
    shutil.rmtree(scratch, ignore_errors=True)
    if failed:
        print("\n%d failed:" % len(failed))
        for f in failed:
            print("  " + f)
        sys.exit(1)
    print("\ndone")


if __name__ == "__main__":
    main()
