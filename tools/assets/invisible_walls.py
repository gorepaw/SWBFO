"""Invisible walls at travel points: collision with nothing drawn over it.

  python -I tools/assets/invisible_walls.py [--planet <name>] [--radius <m>] [--list]
                                           [--assets <dir>]

Run from the repository root, after an export (it reads game/imported_assets
only, or --assets: a scratch export laid out the same way). For every
shuttleport's and starport's ticket terminal the hub files place ([service]
Type = travel, starport or camp_travel, galaxy.ini's planets and their Town
files), it measures the planet's map collision (<bake>.collision) within
--radius m (25) against the models drawn there (<bake>.objects.json and
their glTF): a wall (a vertical collision face) counts as invisible where it
stands more than 0.8 m over the highest drawn surface within 0.35 m of it
(the middle of eight samples along it). The towns' own shuttleports (the
structures' civic_shuttleport_*: core Hub puts them up at each start) are
measured the same way, their collision against their model.

Bug reports 54 and 57: Galaxies' shuttleports' floors' uncrossable edges
stood as 3 m walls over knee-high kerbs, and their ramps' sides' boxes over
the sloping blocks drawn there. Prints each point's count and length of
invisible wall; --list, each wall. Also a Galaxies travel or space terminal
within 60 m of a travel point that no [service] or [recruiter] stands on (a
DEAD TERMINAL: drawn, and answering no one; Dathomir's starports' two).
Exit code 1 if any point has an invisible wall or a dead terminal.
"""
import argparse
import json
import math
import os
import struct
import sys

import numpy as np

ASSETS = os.path.join("game", "imported_assets")
HUBS = os.path.join("game", "hubs")
TRAVEL_KINDS = ("travel", "starport", "camp_travel")
TERMINALS = ("shared_terminal_space.iff", "shared_terminal_travel.iff")


def sections(path):
    out, cur = [], None
    for ln in open(path, encoding="utf-8"):
        s = ln.strip()
        if s.startswith("["):
            cur = {"_": s.strip("[]")}
            out.append(cur)
        elif cur is not None and "=" in s and not s.startswith(";"):
            k, v = s.split("=", 1)
            cur.setdefault(k.strip(), []).append(v.strip())
    return out


def gltf_triangles(path):
    """A glTF's triangles (n x 3 x 3), its meshes as they are (one node, no transform)."""
    g = json.load(open(path, encoding="utf-8"))
    data = open(os.path.join(os.path.dirname(path), g["buffers"][0]["uri"]), "rb").read()

    def accessor(i, comps):
        a = g["accessors"][i]
        view = g["bufferViews"][a["bufferView"]]
        offset = view.get("byteOffset", 0) + a.get("byteOffset", 0)
        kind = {5126: "<f4", 5125: "<u4", 5123: "<u2"}[a["componentType"]]
        arr = np.frombuffer(data, dtype=kind, count=a["count"] * comps, offset=offset)
        return arr.reshape(-1, comps) if comps > 1 else arr

    out = []
    for mesh in g["meshes"]:
        for prim in mesh["primitives"]:
            pos = accessor(prim["attributes"]["POSITION"], 3).astype(float)
            idx = accessor(prim["indices"], 1).astype(np.int64)
            out.append(pos[idx.reshape(-1, 3)])
    return np.concatenate(out) if out else np.zeros((0, 3, 3))


def load_collision(path):
    """A map collision file's triangles (game space) and their block flags."""
    data = open(path, "rb").read()
    _magic, version, count = struct.unpack_from("<III", data, 0)
    fields = [("v", "<f4", (9,)), ("blocks", "u1")]
    if version >= 2:
        fields.append(("part", "<i2"))
    arr = np.frombuffer(data, dtype=np.dtype(fields), count=count, offset=12)
    return arr["v"].reshape(-1, 3, 3).astype(float), arr["blocks"]


def surface_points(tris, spacing=0.25):
    """Points over triangles about `spacing` apart."""
    out = []
    for t in tris:
        longest = max(np.linalg.norm(t[1] - t[0]), np.linalg.norm(t[2] - t[1]), np.linalg.norm(t[0] - t[2]))
        n = int(min(max(math.ceil(longest / spacing), 1), 200))
        u, v = np.meshgrid(np.arange(n + 1), np.arange(n + 1))
        keep = (u + v) <= n
        fu, fv = u[keep] / n, v[keep] / n
        out.append(t[0] * (1 - fu - fv)[:, None] + t[1] * fu[:, None] + t[2] * fv[:, None])
    return np.concatenate(out) if out else np.zeros((0, 3))


def walls_of(tris):
    """Vertical faces grouped by their foot (xz end to end): (p, q) -> [low, high]."""
    n = np.cross(tris[:, 1] - tris[:, 0], tris[:, 2] - tris[:, 0])
    length = np.linalg.norm(n, axis=1)
    vertical = (length > 1e-9) & (np.abs(n[:, 1]) < 0.05 * length + 1e-12)
    walls = {}
    for t in tris[vertical]:
        ends = sorted({(round(p[0], 2), round(p[2], 2)) for p in t})
        if len(ends) < 2:
            continue
        w = walls.setdefault((ends[0], ends[-1]), [1e9, -1e9])
        w[0] = min(w[0], t[:, 1].min())
        w[1] = max(w[1], t[:, 1].max())
    return walls


def invisible_walls(tris, drawn, over=0.8):
    """Walls standing more than `over` m over what's drawn along them."""
    pts = surface_points(drawn) if len(drawn) else np.zeros((0, 3))
    out = []
    for (p, q), (low, high) in walls_of(tris).items():
        p, q = np.array(p), np.array(q)
        span = np.linalg.norm(q - p)
        if span < 0.4:
            continue
        d = q - p
        box = ((pts[:, 0] > min(p[0], q[0]) - 0.5) & (pts[:, 0] < max(p[0], q[0]) + 0.5) &
               (pts[:, 2] > min(p[1], q[1]) - 0.5) & (pts[:, 2] < max(p[1], q[1]) + 0.5))
        w = pts[box]
        t = ((w[:, [0, 2]] - p) @ d) / (span * span)
        across = np.abs((w[:, 0] - p[0]) * d[1] - (w[:, 2] - p[1]) * d[0]) / span
        near = (t > -0.02) & (t < 1.02) & (across < 0.35) & (w[:, 1] > low - 0.5) & (w[:, 1] < high + 0.5)
        tops = []
        for k in range(8):
            here = near & (t >= k / 8) & (t < (k + 1) / 8)
            tops.append(w[here, 1].max() if here.any() else low)
        top = float(np.median(tops))
        if high - top > over:
            out.append((span, p, q, low, high, top))
    return out


def drawn_near(objects, model_dir, x, z, radius, cache):
    """The drawn triangles (game space) of the objects within radius + 40 m of Galaxies x z."""
    out = []
    for o in objects:
        ox, oy, oz = o["position"]
        if math.hypot(-ox - x, oz - z) > radius + 40:
            continue
        if o["model"] not in cache:
            path = os.path.join(model_dir, o["model"])
            try:
                cache[o["model"]] = gltf_triangles(path) if path.endswith(".gltf") else np.zeros((0, 3, 3))
            except (OSError, KeyError, ValueError):
                cache[o["model"]] = np.zeros((0, 3, 3))
        tris = cache[o["model"]]
        if len(tris):
            basis = np.array(o["basis"]).reshape(3, 3)
            out.append(tris @ basis.T + np.array([ox, oy, oz]))
    return np.concatenate(out) if out else np.zeros((0, 3, 3))


def report(name, kind, x, z, found, show):
    length = sum(f[0] for f in found)
    print("  %-36s %-11s (%8.1f %8.1f): %s" % (name, kind, x, z, "ok" if not found else
          "%d invisible walls, %.0f m" % (len(found), length)))
    if show:
        for span, p, q, low, high, top in sorted(found, key=lambda f: -f[0]):
            print("      %.1f m from (%.1f, %.1f) to (%.1f, %.1f): %.1f..%.1f m, drawn to %.1f" %
                  (span, -p[0], p[1], -q[0], q[1], low, high, top))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--planet", help="galaxy.ini's planet Name (all by default)")
    ap.add_argument("--radius", type=float, default=25.0)
    ap.add_argument("--list", action="store_true", help="each invisible wall")
    ap.add_argument("--assets", default=ASSETS, help="the exports' folder (%s)" % ASSETS)
    args = ap.parse_args()
    bad = 0
    # The towns' own shuttleports: each structure's collision against its model.
    structures = os.path.join(args.assets, "structures")
    print("civic shuttleports (structures):")
    for f in sorted(os.listdir(structures)) if os.path.isdir(structures) else []:
        if not (f.startswith("civic_shuttleport_") and f.endswith(".collision")):
            continue
        sid = f[:-len(".collision")]
        objects = json.load(open(os.path.join(structures, sid + ".objects.json"), encoding="utf-8"))["objects"]
        drawn = np.concatenate([gltf_triangles(os.path.join(structures, o["model"])) for o in objects])
        tris, _ = load_collision(os.path.join(structures, f))
        found = invisible_walls(tris, drawn)
        bad += bool(found)
        report(sid, "structure", 0, 0, found, args.list)
    planets = [s for s in sections(os.path.join(HUBS, "galaxy.ini")) if s["_"] == "planet"]
    for p in planets:
        name = p["Name"][0]
        if args.planet and name.lower() != args.planet.lower():
            continue
        slug = p["Bake"][0].rsplit("/", 1)[-1]
        hub = os.path.join(HUBS, p["Hub"][0])
        files = [hub] + [os.path.join(HUBS, t) for s in sections(hub) if s["_"] == "hub" for t in s.get("Town", [])]
        points, prompts = [], []
        for f in files:
            if not os.path.exists(f):
                continue
            for s in sections(f):
                if s["_"] in ("service", "recruiter") and "Position" in s:
                    prompts.append(tuple(map(float, s["Position"][0].split()[:2])))
                if s["_"] == "service" and s.get("Type", [""])[0] in TRAVEL_KINDS:
                    x, z = map(float, s["Position"][0].split()[:2])
                    points.append((s["Name"][0], s["Type"][0], x, z))
        if not points:
            continue
        terrain = os.path.join(args.assets, "terrain")
        tris, _ = load_collision(os.path.join(terrain, slug + ".collision"))
        middles = tris.mean(axis=1)
        objects = json.load(open(os.path.join(terrain, slug + ".objects.json"), encoding="utf-8"))["objects"]
        print("%s: %d travel points" % (name, len(points)))
        cache = {}
        for pname, kind, x, z in points:
            near = np.hypot(-middles[:, 0] - x, middles[:, 2] - z) < args.radius
            drawn = drawn_near(objects, terrain, x, z, args.radius, cache)
            found = invisible_walls(tris[near], drawn)
            bad += bool(found)
            report(pname, kind, x, z, found, args.list)
        # Galaxies' travel and space terminals by a travel point with no
        # prompt on them: drawn, and answering no one.
        for o in objects:
            if not any(t in o.get("template", "") for t in TERMINALS):
                continue
            gx, gz = -o["position"][0], o["position"][2]
            if min(math.hypot(gx - x, gz - z) for _, _, x, z in points) > 60:
                continue
            if not prompts or min(math.hypot(gx - x, gz - z) for x, z in prompts) > 1.5:
                bad += 1
                print("  DEAD TERMINAL %s at %.2f %.2f: no [service] or [recruiter] on it" %
                      (o["template"].rsplit("/", 1)[-1], gx, gz))
    print("%d with invisible walls or dead terminals" % bad)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
