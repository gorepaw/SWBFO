"""Terrain holes no building covers: where the street is cut away for nothing.

  python -I tools/assets/uncovered_holes.py [<bake prefix>...] [--min <m2>]
                                            [--assets <dir>]

Run from the repository root, after an export (it reads game/imported_assets
only, or --assets: a scratch export laid out the same way). With no prefix,
every planet bake that has a <bake>.holes. A town's terrain holes
(<bake>.holes: taken away or hidden over its rooms, swgtool export-city) are
measured against what its buildings draw above the ground (<bake>.objects.json
and their glTF: every triangle reaching more than 0.5 m over the bake's
ground, seen from above). A hole no such triangle covers shows what lies under
the street (a cellar's roof) or nothing at all: bug report 92, a ragged patch
round the foot of every small Tatooine house, where the house's cellar 5 m
down reached out under its walls. Cave mouths and some bunkers' entrances are
holes with nothing over them by design, so a few remain on most planets.

Prints each patch of uncovered holes of --min m2 (0.5) or more, the largest
first, and the building nearest it. Exit code 1 if any.
"""
import argparse
import json
import math
import os
import struct
import sys
from collections import deque

import numpy as np
from PIL import Image, ImageDraw

ASSETS = os.path.join("game", "imported_assets")
ABOVE = 0.5  # m over the ground a building's triangle reaches to cover the ground under it


def load_bake(prefix):
    meta = json.load(open(prefix + ".json"))
    n = int(meta["samples"])
    return meta, np.fromfile(prefix + ".r32", dtype=np.float32).reshape(n, n)


def ground_at(bake, xs, zs):
    """Bilinear heights at game x z (arrays)."""
    meta, h = bake
    s = meta["spacing"]
    n = h.shape[0]
    c = np.clip((-np.asarray(xs) - meta["origin_x"]) / s, 0, n - 1.001)
    r = np.clip((np.asarray(zs) - meta["origin_z"]) / s, 0, n - 1.001)
    c0, r0 = np.floor(c).astype(int), np.floor(r).astype(int)
    fc, fr = c - c0, r - r0
    return (h[r0, c0] * (1 - fc) * (1 - fr) + h[r0, c0 + 1] * fc * (1 - fr) +
            h[r0 + 1, c0] * (1 - fc) * fr + h[r0 + 1, c0 + 1] * fc * fr)


def load_holes(path):
    data = open(path, "rb").read()
    head = struct.Struct("<IIdddii")
    out, at = [], 0
    while at + head.size <= len(data):
        _, _, x0, z0, cell, w, h = head.unpack_from(data, at)
        at += head.size
        out.append((x0, z0, cell, w, h, np.frombuffer(data, dtype=np.uint8, count=w * h, offset=at).reshape(h, w)))
        at += w * h
    return out


_models = {}


def model_triangles(path):
    """A glTF's drawn triangles (not its collision-only _floor/_walls nodes), its own space."""
    if path in _models:
        return _models[path]
    g = json.load(open(path))
    data = open(path[:-5] + ".bin", "rb").read()

    def accessor(i):
        a = g["accessors"][i]
        v = g["bufferViews"][a["bufferView"]]
        off = v.get("byteOffset", 0) + a.get("byteOffset", 0)
        n = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}[a["type"]]
        dt = np.dtype({5126: np.float32, 5125: np.uint32, 5123: np.uint16, 5121: np.uint8}[a["componentType"]])
        stride = v.get("byteStride", 0)
        if stride and stride != n * dt.itemsize:
            raw = np.frombuffer(data, dtype=np.uint8, count=stride * a["count"], offset=off).reshape(a["count"], stride)
            return raw[:, :n * dt.itemsize].copy().view(dt).reshape(a["count"], n)
        return np.frombuffer(data, dtype=dt, count=a["count"] * n, offset=off).reshape(a["count"], n)

    def local(n):
        if "matrix" in n:
            return np.array(n["matrix"]).reshape(4, 4).T
        m = np.eye(4)
        x, y, z, w = n.get("rotation", [0, 0, 0, 1])
        r = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                      [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                      [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])
        m[:3, :3] = r * np.array(n.get("scale", [1, 1, 1]))
        m[:3, 3] = n.get("translation", [0, 0, 0])
        return m

    out = []

    def walk(i, parent):
        n = g["nodes"][i]
        m = parent @ local(n)
        name = n.get("name", "")
        if "mesh" in n and not name.endswith("_floor") and not name.endswith("_walls"):
            for prim in g["meshes"][n["mesh"]]["primitives"]:
                pos = accessor(prim["attributes"]["POSITION"]).astype(float)
                pos = pos @ m[:3, :3].T + m[:3, 3]
                ind = accessor(prim["indices"]).reshape(-1) if "indices" in prim else np.arange(len(pos))
                out.append(pos[ind[: len(ind) // 3 * 3].reshape(-1, 3)])
        for c in n.get("children", []):
            walk(c, m)

    for root in g["scenes"][g.get("scene", 0)]["nodes"]:
        walk(root, np.eye(4))
    _models[path] = np.concatenate(out) if out else np.zeros((0, 3, 3))
    return _models[path]


def audit(prefix, min_area):
    objects = json.load(open(prefix + ".objects.json"))["objects"]
    bake = load_bake(prefix)
    found = []
    for x0, z0, cell, w, h, cells in load_holes(prefix + ".holes"):
        # (Not a lid, 3: the ground is drawn there from outside.)
        holed = (cells == 1) | (cells == 2)
        if not holed.any():
            continue
        cover = Image.new("L", (w, h), 0)
        draw = ImageDraw.Draw(cover)
        buildings = []
        for o in objects:
            x, _, z = o["position"]
            model = o.get("model", "")
            if not model.endswith(".gltf") or o.get("creature") or o.get("particles"):
                continue
            if not (x0 - 80 <= x <= x0 + w * cell + 80 and z0 - 80 <= z <= z0 + h * cell + 80):
                continue
            try:
                t = model_triangles(os.path.join(os.path.dirname(prefix), model))
            except (OSError, ValueError, KeyError):
                continue
            if o.get("building"):
                buildings.append((model, x, z))
            if not len(t):
                continue
            basis = np.array(o["basis"]).reshape(3, 3)
            wt = (o["position"] + t.reshape(-1, 3) @ basis.T).reshape(-1, 3, 3)
            cx, cz = (wt[:, :, 0] - x0) / cell, (wt[:, :, 2] - z0) / cell
            keep = (cx.max(1) >= -2) & (cx.min(1) <= w + 2) & (cz.max(1) >= -2) & (cz.min(1) <= h + 2)
            if not keep.any():
                continue
            mid = wt[keep].mean(1)
            high = wt[keep][:, :, 1].max(1) > ground_at(bake, mid[:, 0], mid[:, 2]) + ABOVE
            for tx, tz in zip(cx[keep][high], cz[keep][high]):
                draw.polygon([(tx[0], tz[0]), (tx[1], tz[1]), (tx[2], tz[2])], fill=255, outline=255)
        bare = holed & ~(np.array(cover) > 0)
        seen = np.zeros_like(bare)
        for r0, c0 in zip(*np.nonzero(bare)):
            if seen[r0, c0]:
                continue
            queue, patch = deque([(r0, c0)]), []
            seen[r0, c0] = True
            while queue:
                r, c = queue.popleft()
                patch.append((r, c))
                for rr, cc in ((r + 1, c), (r - 1, c), (r, c + 1), (r, c - 1)):
                    if 0 <= rr < h and 0 <= cc < w and bare[rr, cc] and not seen[rr, cc]:
                        seen[rr, cc] = True
                        queue.append((rr, cc))
            area = len(patch) * cell * cell
            if area < min_area:
                continue
            p = np.array(patch)
            mx, mz = x0 + (p[:, 1].mean() + 0.5) * cell, z0 + (p[:, 0].mean() + 0.5) * cell
            cut = int((cells[p[:, 0], p[:, 1]] == 1).sum()) * cell * cell
            near = min(buildings, key=lambda b: (b[1] - mx) ** 2 + (b[2] - mz) ** 2) if buildings else ("?", mx, mz)
            found.append((area, cut, mx, mz, os.path.basename(near[0]), math.hypot(near[1] - mx, near[2] - mz)))
    found.sort(reverse=True)
    for area, cut, mx, mz, near, dist in found:
        print("  %6.1f m2 (%5.1f taken away) at Galaxies %8.1f %8.1f, %s %.0f m off" % (area, cut, -mx, mz, near, dist))
    print("%s: %d patches of uncovered holes, %.1f m2" % (os.path.basename(prefix), len(found), sum(f[0] for f in found)))
    return bool(found)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("prefixes", nargs="*")
    parser.add_argument("--min", type=float, default=0.5)
    parser.add_argument("--assets", default=ASSETS)
    args = parser.parse_args()
    prefixes = args.prefixes
    if not prefixes:
        terrain = os.path.join(args.assets, "terrain")
        prefixes = sorted(os.path.join(terrain, f[:-6]) for f in os.listdir(terrain)
                          if f.endswith(".holes") and os.path.exists(os.path.join(terrain, f[:-6] + ".objects.json")))
    bad = False
    for prefix in prefixes:
        bad = audit(prefix, args.min) or bad
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
