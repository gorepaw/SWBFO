"""Where shots and bodies stop against where the walls are drawn, town by town.

  python -I tools/assets/collision_offsets.py [--planet <name>] [--town <name>] [--assets <dir>]
                                             [--list <n>] [--json <file>] [--compare <file>]

Run from the repository root, after an export (it reads game/imported_assets
only, or --assets: a scratch export laid out the same way). For every town
and site a planet's files name (galaxy.ini's planets: the hub file's [hub],
its Town files' [town]s, and the Legacy, themepark, dungeon and landmark
[site]s the export takes), it measures the planet's map collision
(<bake>.collision, the triangles that stop shots) against the models drawn
there (<bake>.objects.json and their glTF; a building's rooms and outside,
not its floor and wall helper meshes): points about --spacing m apart on
every drawn face steep enough to be a wall (55 degrees, as core::World's
ground), on the side it faces, not hidden by another drawn face within
--reach m. From each, a shot comes straight at the face from --reach m out;
the offset is how far in front of the face (+) or behind it (-) it first
meets collision. "none" is a face with no collision within --behind m
behind it (a shot passes through what's drawn). Bug report 214: Mos
Eisley's floor-edge walls stood 27-48 cm in front of its sloped adobe walls,
and its buildings' own collision 2-6 cm inside them.

Prints, per town, how many points it measured and what share of them stop
within 2 cm, 5 cm, in front by more than 5 cm (proud), behind by more than
5 cm (inside) or not at all (none), how far off 95 and 99 in 100 of those
that meet collision stop, and the worst proud and inside ones (model,
Galaxies x z, height over the model's foot; capped at --reach and
--behind); --list, the n models with the most points proud, inside and
none. --json writes the numbers (per town and per model) for
--compare, which prints them beside an earlier run's.
"""
import argparse
import json
import math
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from invisible_walls import load_collision, sections  # noqa: E402

ASSETS = os.path.join("game", "imported_assets")
HUBS = os.path.join("game", "hubs")
SITE_FILES = [os.path.join("legacy", "sites"), os.path.join("themeparks", "sites"),
              os.path.join("dungeons", "sites"), "landmarks"]
WALL_NY = math.cos(math.radians(55))  # steeper than core::World's ground
BLOCKS_SHOTS = 2


def areas_of(planet):
    """A planet's towns and sites: (name, Galaxies x, z, radius, kind)."""
    slug = planet["Bake"][0].rsplit("/", 1)[-1]
    hub = os.path.join(HUBS, planet["Hub"][0])
    out = []
    for s in sections(hub):
        if s["_"] == "hub":
            c = (s.get("Center") or s["Spawn"])[0].split()
            out.append((s["Name"][0], float(c[0]), float(c[1]), float(s["Radius"][0]), "town"))
            for t in s.get("Town", []):
                f = os.path.join(HUBS, t)
                if not os.path.exists(f):
                    continue
                for ts in sections(f):
                    if ts["_"] == "town" and ts.get("Center"):
                        c = ts["Center"][0].split()
                        out.append((ts["Name"][0], float(c[0]), float(c[1]), float(ts["Radius"][0]), "town"))
                        break
    for sub in SITE_FILES:
        f = os.path.join(HUBS, sub, slug + ".ini")
        if os.path.exists(f):
            for s in sections(f):
                if s["_"] == "site" and "Area" in s:
                    a = s["Area"][0].split()
                    out.append((s["Name"][0], float(a[0]), float(a[1]), float(a[2]), "site"))
    return out


class Model:
    """A model's drawn triangles (its glTF's, as it lies: no node transforms)
    and their facing (by the vertex normals, else the winding)."""

    def __init__(self, path, building):
        g = json.load(open(path, encoding="utf-8"))
        data = open(os.path.join(os.path.dirname(path), g["buffers"][0]["uri"]), "rb").read()

        def accessor(i, comps):
            a = g["accessors"][i]
            view = g["bufferViews"][a["bufferView"]]
            offset = view.get("byteOffset", 0) + a.get("byteOffset", 0)
            kind = {5126: "<f4", 5125: "<u4", 5123: "<u2"}[a["componentType"]]
            arr = np.frombuffer(data, dtype=kind, count=a["count"] * comps, offset=offset)
            return arr.reshape(-1, comps) if comps > 1 else arr

        meshes = range(len(g.get("meshes", [])))
        if building:  # a building's rooms and outside as drawn: its *_mesh nodes (and *_beyond: rooms past its outside)
            meshes = [n["mesh"] for n in g["nodes"] if "mesh" in n and n.get("name", "").endswith(("_mesh", "_beyond"))]
        tris, normals = [], []
        materials = g.get("materials", [])
        for m in meshes:
            for prim in g["meshes"][m]["primitives"]:
                if prim.get("mode", 4) != 4:
                    continue
                mat = materials[prim["material"]] if "material" in prim and prim["material"] < len(materials) else {}
                if mat.get("alphaMode") == "BLEND":
                    continue  # see-through (glass, a glow): nothing to stop at
                pos = accessor(prim["attributes"]["POSITION"], 3).astype(float)
                idx = accessor(prim["indices"], 1).astype(np.int64).reshape(-1, 3)
                t = pos[idx]
                face = np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0])
                if "NORMAL" in prim["attributes"]:
                    vn = accessor(prim["attributes"]["NORMAL"], 3).astype(float)[idx].sum(axis=1)
                    flip = (face * vn).sum(axis=1) < 0
                    face[flip] *= -1
                tris.append(t)
                normals.append(face)
        self.tris = np.concatenate(tris) if tris else np.zeros((0, 3, 3))
        self.normals = np.concatenate(normals) if normals else np.zeros((0, 3))


def first_hits(origins, dirs, tmax, tris):
    """How far along each ray (origin + t dir, 0 < t <= tmax) it first meets
    one of `tris` (either side); inf where none."""
    out = np.full(len(origins), np.inf)
    if len(tris) == 0 or len(origins) == 0:
        return out
    v0 = tris[:, 0]
    e1 = tris[:, 1] - v0
    e2 = tris[:, 2] - v0
    step = max(1, 400000 // max(len(tris), 1))
    for s in range(0, len(origins), step):
        o = origins[s:s + step, None, :]
        d = dirs[s:s + step, None, :]
        pv = np.cross(d, e2[None])
        det = (pv * e1[None]).sum(-1)
        ok = np.abs(det) > 1e-12
        inv = np.where(ok, 1.0 / np.where(ok, det, 1.0), 0.0)
        tv = o - v0[None]
        u = (tv * pv).sum(-1) * inv
        qv = np.cross(tv, e1[None])
        v = (d * qv).sum(-1) * inv
        t = (e2[None] * qv).sum(-1) * inv
        hit = ok & (u >= -1e-7) & (v >= -1e-7) & (u + v <= 1 + 1e-7) & (t > 1e-6) & (t <= tmax)
        out[s:s + step] = np.where(hit, t, np.inf).min(axis=1)
    return out


def samples_on(tris, normals, spacing, cap, seed):
    """Points on the steep faces of `tris`, about `spacing` apart (at most
    `cap`, the same ones each run), and their faces' unit normals."""
    n = np.linalg.norm(normals, axis=1)
    good = n > 1e-12
    unit = np.zeros_like(normals)
    unit[good] = normals[good] / n[good, None]
    steep = good & (np.abs(unit[:, 1]) <= WALL_NY)
    area = 0.5 * n
    idx = np.nonzero(steep)[0]
    if len(idx) == 0:
        return np.zeros((0, 3)), np.zeros((0, 3))
    counts = area[idx] / (spacing * spacing)
    rng = np.random.default_rng(seed)
    whole = np.floor(counts).astype(int) + (rng.random(len(idx)) < counts - np.floor(counts))
    pick = np.repeat(idx, whole)
    if len(pick) > cap:
        pick = rng.choice(pick, cap, replace=False)
    r1, r2 = rng.random(len(pick)), rng.random(len(pick))
    flip = r1 + r2 > 1
    r1[flip], r2[flip] = 1 - r1[flip], 1 - r2[flip]
    t = tris[pick]
    pts = t[:, 0] + (t[:, 1] - t[:, 0]) * r1[:, None] + (t[:, 2] - t[:, 0]) * r2[:, None]
    return pts, unit[pick]


def survey_planet(planet, assets, args, wanted_town):
    slug = planet["Bake"][0].rsplit("/", 1)[-1]
    terrain = os.path.join(assets, "terrain")
    col_path = os.path.join(terrain, slug + ".collision")
    if not os.path.exists(col_path):
        return {}
    tris, blocks = load_collision(col_path)
    tris = tris[(blocks & BLOCKS_SHOTS) != 0]
    c_lo, c_hi = tris.min(axis=1), tris.max(axis=1)
    objects = json.load(open(os.path.join(terrain, slug + ".objects.json"), encoding="utf-8"))["objects"]
    models = {}
    placed = []  # (object, world tris, world normals, lo, hi)
    for o in objects:
        if o.get("creature") or o.get("particles") or o["template"].startswith("door:"):
            continue
        key = o["model"]
        if key not in models:
            path = os.path.join(terrain, key)
            try:
                models[key] = Model(path, bool(o.get("building"))) if path.endswith(".gltf") else None
            except (OSError, KeyError, ValueError, IndexError):
                models[key] = None
        m = models[key]
        if m is None or len(m.tris) == 0:
            continue
        basis = np.array(o["basis"]).reshape(3, 3)
        pos = np.array(o["position"])
        wt = m.tris @ basis.T + pos
        wn = m.normals @ basis.T
        placed.append((o, wt, wn, wt.reshape(-1, 3).min(0), wt.reshape(-1, 3).max(0)))
    lows = np.array([p[3] for p in placed]) if placed else np.zeros((0, 3))
    highs = np.array([p[4] for p in placed]) if placed else np.zeros((0, 3))
    reach, behind = args.reach, args.behind
    results = {}
    for name, gx, gz, radius, kind in areas_of(planet):
        if wanted_town and name.lower() != wanted_town.lower():
            continue
        offsets, where = [], []
        per_model = {}
        for k, (o, wt, wn, lo, hi) in enumerate(placed):
            ox, _, oz = o["position"]
            if math.hypot(-ox - gx, oz - gz) > radius:
                continue
            pts, unit = samples_on(wt, wn, args.spacing, args.cap, seed=k)
            if len(pts) == 0:
                continue
            g_lo, g_hi = lo - reach - behind, hi + reach + behind
            # Drawn near it (its own and its neighbours'), and the collision.
            near = np.nonzero(np.all((highs >= g_lo) & (lows <= g_hi), axis=1))[0]
            drawn = np.concatenate([placed[j][1] for j in near])
            cnear = np.all((c_hi >= g_lo) & (c_lo <= g_hi), axis=1)
            col = tris[cnear]
            origins = pts + unit * reach
            dirs = -unit
            # In clusters of about 3 m: each against what's near it.
            cell = np.floor(pts / 3.0).astype(np.int64)
            keys = cell[:, 0] * 1000003 + cell[:, 1] * 1009 + cell[:, 2]
            t_drawn = np.full(len(pts), np.inf)
            t_col = np.full(len(pts), np.inf)
            d_lo, d_hi = drawn.min(axis=1), drawn.max(axis=1)
            cc_lo, cc_hi = col.min(axis=1), col.max(axis=1)
            for key in np.unique(keys):
                sel = keys == key
                seg = np.concatenate([origins[sel], pts[sel] - unit[sel] * behind])
                s_lo, s_hi = seg.min(0) - 0.01, seg.max(0) + 0.01
                dn = np.all((d_hi >= s_lo) & (d_lo <= s_hi), axis=1)
                t_drawn[sel] = first_hits(origins[sel], dirs[sel], reach + behind, drawn[dn])
                cn = np.all((cc_hi >= s_lo) & (cc_lo <= s_hi), axis=1)
                t_col[sel] = first_hits(origins[sel], dirs[sel], reach + behind, col[cn])
            seen = t_drawn >= reach - 0.01  # nothing drawn in front of the face
            off = reach - t_col  # + in front of the face, - behind it, -inf none
            for i in np.nonzero(seen)[0]:
                offsets.append(off[i])
                where.append((o["model"], -pts[i][0], pts[i][2], pts[i][1] - o["position"][1]))
            m = per_model.setdefault(o["model"], [])
            m.extend(off[seen].tolist())
        results[name] = summarize(name, kind, np.array(offsets), where, per_model, args.list)
    return results


def summarize(name, kind, off, where, per_model, show):
    def shares(values):
        n = len(values)
        if n == 0:
            return {"points": 0}
        finite = np.isfinite(values)
        a = np.abs(values)
        return {"points": n,
                "within_2cm": float(np.mean(finite & (a <= 0.02))),
                "within_5cm": float(np.mean(finite & (a <= 0.05))),
                "proud": float(np.mean(finite & (values > 0.05))),
                "inside": float(np.mean(finite & (values < -0.05))),
                "none": float(np.mean(~finite)),
                # how far off the shots that meet collision stop, 95 and 99 in 100 of them
                "p95": float(np.percentile(a[finite], 95)) if finite.any() else 0.0,
                "p99": float(np.percentile(a[finite], 99)) if finite.any() else 0.0}

    out = shares(off)
    out["kind"] = kind
    if len(off):
        finite = np.isfinite(off)
        if (finite & (off > 0)).any():
            i = int(np.argmax(np.where(finite, off, -np.inf)))
            out["worst_proud"] = [float(off[i])] + list(where[i])
        if (finite & (off < 0)).any():
            i = int(np.argmin(np.where(finite, off, np.inf)))
            out["worst_inside"] = [float(off[i])] + list(where[i])
    out["models"] = {}
    for model, values in per_model.items():
        v = np.array(values)
        if len(v) == 0:
            continue
        s = shares(v)
        fin = v[np.isfinite(v)]
        s["max_proud"] = float(fin.max()) if len(fin) and fin.max() > 0 else 0.0
        s["max_inside"] = float(-fin.min()) if len(fin) and fin.min() < 0 else 0.0
        out["models"][model] = s
    print_town(name, out, show)
    return out


def pct(v):
    return "%5.1f%%" % (100 * v)


def print_town(name, s, show, before=None):
    if s["points"] == 0:
        print("  %-34s %-4s no walls drawn" % (name, s["kind"]))
        return
    def tail(x):
        return ", 95%% within %.2f m, 99%% %.2f m" % (x["p95"], x["p99"]) if "p95" in x else ""

    line = "  %-34s %-4s %6d points: within 2 cm %s, 5 cm %s, proud %s, inside %s, none %s%s" % (
        name, s["kind"], s["points"], pct(s["within_2cm"]), pct(s["within_5cm"]), pct(s["proud"]),
        pct(s["inside"]), pct(s["none"]), tail(s))
    print(line)
    if before and before.get("points"):
        print("  %-34s %-4s %6d before:  within 2 cm %s, 5 cm %s, proud %s, inside %s, none %s%s" % (
            "", "", before["points"], pct(before["within_2cm"]), pct(before["within_5cm"]), pct(before["proud"]),
            pct(before["inside"]), pct(before["none"]), tail(before)))
    for label, key in (("proud", "worst_proud"), ("inside", "worst_inside")):
        w = s.get(key)
        b = (before or {}).get(key)
        text = "      worst %-6s %+.3f m  %s at %.1f %.1f, %.2f m up" % ((label,) + tuple(w[:1]) + (
            w[1].rsplit("/", 1)[-1],) + tuple(w[2:])) if w else "      worst %-6s none" % label
        if b:
            text += "   (before %+.3f m %s at %.1f %.1f)" % (b[0], b[1].rsplit("/", 1)[-1], b[2], b[3])
        print(text)
    if show:
        # The models with the most points off each way (or meeting nothing).
        models = s["models"]
        for label in ("proud", "inside", "none"):
            most = sorted(models.items(), key=lambda kv: -kv[1]["points"] * kv[1][label])[:show]
            for model, m in most:
                if m["points"] * m[label] < 1:
                    break
                print("        most %-6s %-48s %5d points, %s proud, %s inside, %s none, worst %.2f m out, %.2f m in" % (
                    label, model.rsplit("/", 1)[-1], m["points"], pct(m["proud"]), pct(m["inside"]), pct(m["none"]),
                    m["max_proud"], m["max_inside"]))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--planet", help="galaxy.ini's planet Name (all by default)")
    ap.add_argument("--town", help="one town or site, by its Name")
    ap.add_argument("--assets", default=ASSETS, help="the exports' folder (%s)" % ASSETS)
    ap.add_argument("--spacing", type=float, default=0.5, help="meters between points on a face (0.5)")
    ap.add_argument("--cap", type=int, default=800, help="most points on one placed model (800)")
    ap.add_argument("--reach", type=float, default=1.5, help="meters out a shot comes from (1.5)")
    ap.add_argument("--behind", type=float, default=1.0, help="meters behind a face it's looked for (1.0)")
    ap.add_argument("--list", type=int, default=0, metavar="N", help="the N worst models of each kind per town")
    ap.add_argument("--json", help="write the numbers here")
    ap.add_argument("--compare", help="an earlier --json run, to print beside this one")
    args = ap.parse_args()
    if not os.path.exists(os.path.join(HUBS, "galaxy.ini")):
        sys.exit("run from the repository root")
    planets = [s for s in sections(os.path.join(HUBS, "galaxy.ini")) if s["_"] == "planet"]
    if args.planet and not any(p["Name"][0].lower() == args.planet.lower() for p in planets):
        sys.exit("no planet named %s in galaxy.ini (names: %s)" % (args.planet, ", ".join(p["Name"][0] for p in planets)))
    before = json.load(open(args.compare, encoding="utf-8")) if args.compare else {}
    out = {}
    for p in planets:
        name = p["Name"][0]
        if args.planet and name.lower() != args.planet.lower():
            continue
        print(name + ":")
        res = survey_planet(p, args.assets, args, args.town)
        out[name] = res
        if before.get(name):
            print("  (beside %s)" % args.compare)
            for town, s in res.items():
                print_town(town, s, 0, before[name].get(town))
    if args.json:
        with open(args.json, "w", encoding="utf-8") as f:
            json.dump(out, f, indent=1)
    return 0


if __name__ == "__main__":
    sys.exit(main())
