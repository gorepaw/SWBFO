"""Write game/vehicles/swg_ship_*.ini, Galaxies' starships as classes
(docs/SHIPS.md Part 7), from their exports (swgtool export-ships: the
sidecar <id>.json beside each glTF) and the table below.

Each class is built on a Battlefront II class of the same role (Base): its
handling, guns, sounds and seats. The file adds what's the Galaxies ship's
own: its model and box, where its pilot sits and looks out, its exhausts
and contrails, its tier (TierFactor), and drops the base's wreck pieces and
smoke, which were made for the base's model.

    python tools/assets/galaxies_ship_classes.py [--step N]

Run from the repo root after the rebuild's "swg ships" step. Ships of later
steps (docs/SHIPS.md Phases, S6) are written only with --step at least theirs.
"""

import argparse
import json
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
EXPORTS = os.path.join(ROOT, "game", "imported_assets", "swg_ships")
OUT = os.path.join(ROOT, "game", "vehicles")

# id: (step, base class, label, tier, role note)
SHIPS = {
    # Starters (0.75)
    "swg_ship_z95": (1, "all_fly_xwing_sc", "Z-95 Headhunter", 0.75),
    "swg_ship_tie_in": (1, "imp_fly_tiefighter_sc", "TIE/In", 0.75),
    "swg_ship_hutt_light": (1, "cis_fly_droidfighter_sc", "Hutt Light Fighter", 0.75),
    "swg_ship_blacksun_light": (1, "cis_fly_tridroidfighter", "Black Sun Light Fighter", 0.75),
    # Neutral medium (0.85) and heavy (0.95)
    "swg_ship_hutt_medium": (1, "rep_fly_arc170fighter_sc", "Hutt Medium Fighter", 0.85),
    "swg_ship_blacksun_medium": (1, "all_fly_awing", "Black Sun Medium Fighter", 0.85),
    "swg_ship_hutt_heavy": (1, "all_fly_ywing_sc", "Hutt Heavy Fighter", 0.95),
    "swg_ship_blacksun_heavy": (1, "cis_fly_greviousfighter", "Black Sun Heavy Fighter", 0.95),
    # Faction (1.0)
    "swg_ship_bwing": (2, "all_fly_ywing_sc", "B-wing", 1.0),
    "swg_ship_tieaggressor": (2, "imp_fly_tiefighter_sc", "TIE Aggressor", 1.0),
    "swg_ship_tieoppressor": (2, "imp_fly_tiebomber_sc", "TIE Oppressor", 1.0),
    "swg_ship_tieadvanced": (2, "imp_fly_tieinterceptor", "TIE Advanced", 1.0),
    # Upgraded (1.1)
    "swg_ship_advanced_xwing": (2, "all_fly_xwing_sc", "Advanced X-wing", 1.1),
    "swg_ship_advanced_z95": (2, "all_fly_xwing_sc", "Advanced Z-95", 1.1),
    "swg_ship_ywing_longprobe": (2, "all_fly_ywing_sc", "Y-wing Longprobe", 1.1),
    "swg_ship_tiefighter_modified": (2, "imp_fly_tiefighter_sc", "TIE Fighter (Modified)", 1.1),
    "swg_ship_tieadvanced_modified": (2, "imp_fly_tieinterceptor", "TIE Advanced (Modified)", 1.1),
    "swg_ship_tieinterceptor_imperial_guard": (2, "imp_fly_tieinterceptor", "Imperial Guard TIE Interceptor", 1.1),
    # Freighters (0.95): transports, their turrets the gunner seats' (a base
    # with two turret seats for a ship with two turrets)
    "swg_ship_yt1300": (3, "all_fly_gunship_sc", "YT-1300", 0.95),
    "swg_ship_decimator": (3, "rep_fly_gunship_sc", "Decimator", 0.95),
    "swg_ship_firespray": (3, "imp_fly_trooptrans", "Firespray", 0.95),
    "swg_ship_ykl37r": (3, "all_fly_gunship_sc", "YKL-37R", 0.95),
    "swg_ship_sorosuub_space_yacht": (3, "all_fly_gunship_sc", "SoroSuub Space Yacht", 0.95),
    "swg_ship_hutt_turret_ship": (3, "cis_fly_droidgunship", "Hutt Turret Ship", 0.95),
}


def vec(v):
    return " ".join("%.3f" % x for x in v)


def hardpoints_named(data, prefix, slot=None):
    """Hardpoint positions whose name starts with `prefix`: the body's, then
    those of the first option of `slot` (its first-tier piece) if given."""
    out = [p for n, p in data["hardpoints"].items() if n.startswith(prefix)]
    if slot:
        for opt in data["options"]:
            if opt["slot"] != slot:
                continue
            for node in opt["nodes"]:
                out += [p for n, p in data["nodes"][node]["hardpoints"].items() if n.startswith(prefix)]
            break
    return out


BASES = os.path.join(ROOT, "game", "imported_assets", "vehicles")


def ini_sections(path):
    """[(name, [(key, value)])] of an ini file, in order."""
    out = []
    with open(path, encoding="utf-8", errors="replace") as f:
        for raw in f:
            line = raw.strip()
            if not line or line.startswith(";"):
                continue
            if line.startswith("[") and line.endswith("]"):
                out.append((line[1:-1].strip().lower(), []))
            elif "=" in line and out:
                k, v = line.split("=", 1)
                out[-1][1].append((k.strip(), v.strip()))
    return out


def turret_seats(base, data):
    """The base's [seat]s, its turret seats given the ship's turrets (each
    slot's first: the parts' looks pick which shows, galaxies_ships.gd),
    in slot order: turned full circle, tipped up from a turret on top and
    down from one underneath, firing from 1 m out from it. [] when the
    ship has no turrets or the base no turret seats (its own stay)."""
    turrets = data.get("turrets") or {}
    by_slot = {}
    for node in sorted(turrets):
        by_slot.setdefault(turrets[node]["slot"], (node, turrets[node]))
    mounts = [by_slot[s] for s in sorted(by_slot)]
    path = os.path.join(BASES, base, base + ".ini")
    if not mounts or not os.path.exists(path):
        return []
    seats = [values for name, values in ini_sections(path) if name == "seat"]
    if not any(k == "TurretNode" for values in seats for k, _ in values):
        return []
    lo, hi = data["bounds"]
    middle = (lo[1] + hi[1]) / 2
    lines = []
    for values in seats:
        lines += ["", "[seat]"]
        keep = dict(values)
        if "TurretNode" in keep and mounts:
            node, t = mounts.pop(0)
            at = t["at"]
            top = at[1] >= middle
            keep["TurretNode"] = node
            keep["YawLimits"] = "-180.0 180.0"
            keep["PitchLimits"] = "-10.0 80.0" if top else "-80.0 10.0"
            keep["EyePointOffset"] = vec([at[0], at[1] + (1.0 if top else -1.0), at[2]])
            if t.get("pitch"):
                keep["PitchNode"] = t["pitch"]
            else:
                keep.pop("PitchNode", None)
        for k, v in keep.items():
            lines.append("%s = %s" % (k, v))
    return lines


def damage_sections(base, data):
    """The base's [damage]s (its sparks, smoke and flames as it's hurt:
    Battlefront II's DamageEffect at DamageStartPercent .. DamageStopPercent)
    with each spot moved from the base's box to the same place in the ship's
    (admin report 357: Galaxies' ships showed no damage at all, the base's
    spots being on its own model)."""
    path = os.path.join(BASES, base, base + ".ini")
    if not os.path.exists(path):
        return []
    sections = ini_sections(path)
    vehicle = dict(next((values for name, values in sections if name == "vehicle"), []))
    try:
        box = [float(x) for x in vehicle.get("Bounds", "").split()]
    except ValueError:
        box = []
    if len(box) != 6:
        return []
    blo, bhi = box[:3], box[3:]
    lo, hi = data["bounds"]
    lines = []
    for name, values in sections:
        if name != "damage":
            continue
        keep = dict(values)
        try:
            at = [float(x) for x in keep.get("At", "0 0 0").split()]
        except ValueError:
            continue
        if len(at) != 3:
            continue
        moved = [lo[i] + (at[i] - blo[i]) / (bhi[i] - blo[i]) * (hi[i] - lo[i]) if bhi[i] > blo[i] else at[i]
                 for i in range(3)]
        keep["At"] = vec(moved)
        lines += ["", "[damage]"] + ["%s = %s" % (k, v) for k, v in keep.items()]
    return lines


# Whose explosion's debris a ship throws when its base has none of its own
# (a Y-wing, a TIE fighter, an ARC-170: Battlefront II breaks those into
# pieces of their own model, which a Galaxies ship drops).
DEBRIS_FROM = "all_fly_xwing_sc"


def debris_sections(base):
    """[debris] (Battlefront II's explosion's chunks, thrown as a ship blows
    up) for a ship whose base has none: the X-wing's, its model found from
    here (admin report 358)."""
    if any(name == "debris" for name, _ in ini_sections(os.path.join(BASES, base, base + ".ini"))):
        return []  # (the base's, kept)
    path = os.path.join(BASES, DEBRIS_FROM, DEBRIS_FROM + ".ini")
    if not os.path.exists(path):
        return []
    lines = []
    for name, values in ini_sections(path):
        if name != "debris":
            continue
        lines += ["", "[debris]"]
        for k, v in values:
            if k == "Model":
                v = os.path.relpath(os.path.join(BASES, DEBRIS_FROM, v), OUT).replace(os.sep, "/")
            lines.append("%s = %s" % (k, v))
    return lines


def write_class(ship_id, base, label, tier, data):
    lo, hi = data["bounds"]
    eye = data.get("eye") or [0.0, (lo[1] + hi[1]) / 2 + 0.5, hi[2] * 0.4]
    lines = [
        "; %s: one of Galaxies' starships, a chassis (docs/SHIPS.md Part 7)." % label,
        "; Written by tools/assets/galaxies_ship_classes.py from its export",
        "; (swgtool export-ships); edit the script's table, not this file.",
        ";",
        "; Built on %s (Base): its handling, guns, sounds and seats, with" % base,
        "; hull, top speed and gun damage x%s (TierFactor, its tier's). Its" % tier,
        "; model, box, eye, seat, exhausts and contrails are its own; the base's",
        "; wreck pieces (made for the base's model) are dropped, and its damage",
        "; effects moved to the same places on this ship's box.",
        "",
        "[vehicle]",
        "Name = %s" % ship_id,
        "Base = %s" % base,
        "Label = %s" % label,
        "TierFactor = %s" % tier,
        "Model = ../imported_assets/swg_ships/%s/%s.gltf" % (ship_id, ship_id),
        "Bounds = %s %s" % (vec(lo), vec(hi)),
        "EyePointOffset = %s" % vec(eye),
        # The pilot sits under the eye (ASSUMPTION: a seated pilot's eye 0.85 m over the seat).
        "RiderSeat = %s" % vec([eye[0], eye[1] - 0.85, eye[2] - 0.1]),
        "DestroyedModel =",
        "Drop = chunk damage",
    ]
    # Landed, its wings shut (galaxies_ships.gd folds them): sat on its
    # lowest point then, not its open wings' (the B-wing's hangs 12 m down).
    shut = data.get("shut_bounds")
    if shut and shut[0][1] > lo[1] + 0.05:
        lines.append("LandedBottom = %.3f" % shut[0][1])
    # Its box landed, as it's drawn then, its wings shut (admin report 375:
    # the B-wing's box hung 12 m into the ground under it while its wing lay
    # flat 12 m out to its side, where shots passed through it).
    if shut and shut[0] != shut[1] and any(abs(a - b) > 0.05 for a, b in zip(shut[0] + shut[1], list(lo) + list(hi))):
        lines.append("LandedBounds = %s %s" % (vec(shut[0]), vec(shut[1])))
    # Its solids landed, to players on foot (swgtool export-ships 4: boxes
    # round the columns of what's drawn with its wings shut; the owner,
    # 2026-12-30: "yes, landed ships should block players").
    for solid in data.get("landed_solids") or []:
        lines.append("LandedSolid = %s %s" % (vec(solid[:3]), vec(solid[3:])))
    exhausts = hardpoints_named(data, "exhaust", "engine") or [[0.0, (lo[1] + hi[1]) / 2, lo[2]]]
    for p in exhausts[:4]:
        lines.append("Thrust = com_sfx_exhaust_xwing %s 0.7 2" % vec(p))
    contrails = hardpoints_named(data, "contrail", "weapon_0")
    if not contrails:
        contrails = [[lo[0], 0.0, (lo[2] + hi[2]) / 2], [hi[0], 0.0, (lo[2] + hi[2]) / 2]]
    for p in contrails[:4]:
        lines.append("Contrail = com_sfx_contrail %s 0 0.2 0.8" % vec(p))
    seats = turret_seats(base, data)
    if seats:
        lines += ["", "; Its gunners at its own turrets (the base's seats, its weapons kept)."] + seats
    damage = damage_sections(base, data)
    if damage:
        lines += ["", "; Its sparks, smoke and flames as it's hurt (the base's, moved onto its box)."] + damage
    debris = debris_sections(base)
    if debris:
        lines += ["", "; The pieces it flies apart into (its base has none but its own model's)."] + debris
    path = os.path.join(OUT, ship_id + ".ini")
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines) + "\n")
    return path


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--step", type=int, default=1)
    args = ap.parse_args()
    written = 0
    for ship_id, (step, base, label, tier) in SHIPS.items():
        if step > args.step:
            continue
        sidecar = os.path.join(EXPORTS, ship_id, ship_id + ".json")
        if not os.path.exists(sidecar):
            print("no export for %s (%s): run the rebuild's swg ships step" % (ship_id, sidecar), file=sys.stderr)
            return 1
        with open(sidecar, encoding="utf-8") as f:
            data = json.load(f)
        print(write_class(ship_id, base, label, tier, data))
        written += 1
    print("%d classes" % written)
    return 0


if __name__ == "__main__":
    sys.exit(main())
