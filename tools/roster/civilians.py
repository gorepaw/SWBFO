"""The Roster Editor's Civilians tab: each planet's townspeople, as the hub
files place them, and the Galaxies models they're drawn as.

A town's [npc]s (quest givers, trainers, vendors...) each name one look
(Template, a Galaxies mobile template, or "characters/<name>" for a Battlefront
II one); its [crowd]s list several, taken in turn. Every person of a look gets
its colours at random within its palettes; game/hubs/people_looks.ini fixes
some of them for a look on a planet (game/rendering/people_looks.gd).

Edits are drafts of those files (tools/pond/inidraft.py, the Data Pond's
drafts too), kept in the editor's state folder; Commit writes one commit on
main holding only them, after the game's loaders read them (swbfo_roster
check-game). A look picked from another planet's export is drawn from that
export until the next town export draws it for this planet too.
"""
import hashlib
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
GAME = os.path.join(ROOT, "game")
TERRAIN = os.path.join(GAME, "imported_assets", "terrain")
CHARACTERS = os.path.join(GAME, "imported_assets", "characters")
LOOKS = "game/hubs/people_looks.ini"
GALAXY = "game/hubs/galaxy.ini"

sys.path.insert(0, os.path.join(ROOT, "tools", "pond"))
import inidraft  # noqa: E402
from inidraft import Refused  # noqa: E402

VARIED_ENTRIES = 64   # swg_colors.gd: a random colour is one of a palette's first this many
SMALLEST_VARIED = 8   # ...and a smaller palette keeps its default


def stem_of(template):
    return template.rsplit("/", 1)[-1].replace("shared_", "", 1).replace(".iff", "")


def template_of(stem):
    return stem if stem.startswith("characters/") else "object/mobile/shared_%s.iff" % stem


def label_of(template):
    """A look's name for people: "Commoner tatooine rodian male 01"."""
    if template.startswith("characters/"):
        return "Battlefront II: " + template.split("/", 1)[1].replace("_", " ")
    s = stem_of(template)
    for p in ("dressed_", "object_"):
        if s.startswith(p):
            s = s[len(p):]
    s = s.replace("_", " ").strip()
    return s[:1].upper() + s[1:]


def material_label(material):
    """"shirt_s27_hsb14" -> "shirt"; "rod_m_body" -> "body"."""
    parts = [p for p in material.split("_") if p and not re.fullmatch(r"(s\d+|hsb\d+|\d+|[mf]|[a-z]{3})", p)]
    if not parts:
        parts = [material.split("_")[-1]]
    return " ".join(parts)


class Civilians:
    def __init__(self, state, exe, pictures):
        self.drafts = inidraft.Drafts(os.path.join(state, "civ_drafts.json"))
        self.check = inidraft.GameCheck(exe, self.drafts, os.path.join(state, "civ_check"), GAME)
        self.pictures = pictures
        self._exports = None
        self._texts = {}  # (one request's) file texts: draft or HEAD
        import threading
        threading.Thread(target=self.check.loop, daemon=True).start()

    # ---------------------------------------------------------------- what's there

    def text(self, rel):
        if rel not in self._texts:
            self._texts[rel] = self.drafts.text(rel) or ""
        return self._texts[rel]

    def fresh(self):
        """A new request: read the files again."""
        self._texts = {}

    def worlds(self):
        """[{id: its bake's name, name, kind, files: [its hub files]}]: the galaxy's planets, then its instances."""
        out = []
        current = None
        for s in inidraft.sections(self.text(GALAXY)):
            if s["h"] not in ("planet", "instance"):
                continue
            v = {f["k"]: f["v"] for f in s["f"]}
            if not v.get("Bake") or not v.get("Hub"):
                continue
            hub = os.path.normpath(os.path.join("game/hubs", v["Hub"])).replace("\\", "/")
            files = [hub]
            for hs in inidraft.sections(self.text(hub)):
                if hs["h"] == "hub":
                    for f in hs["f"]:
                        if f["k"] == "Town":
                            files.append(os.path.normpath(os.path.join(os.path.dirname(hub), f["v"])).replace("\\", "/"))
            current = {"id": v["Bake"].replace("\\", "/").rstrip("/").rsplit("/", 1)[-1].lower(),
                       "name": v.get("Name") or v.get("Id") or "?", "kind": s["h"], "files": files}
            if any(w["id"] == current["id"] for w in out):  # (an instance on a planet's ground: its people are the planet's export's)
                next(w for w in out if w["id"] == current["id"])["files"] += files
                continue
            out.append(current)
        return out

    def exports(self):
        """{stem: [planet ids whose town export drew it]}, and the Battlefront II characters."""
        if self._exports is None:
            ex = {}
            if os.path.isdir(TERRAIN):
                for d in sorted(os.listdir(TERRAIN)):
                    people = os.path.join(TERRAIN, d, "people")
                    if not d.endswith("_city") or not os.path.isdir(people):
                        continue
                    for fn in os.listdir(people):
                        if fn.endswith(".gltf"):
                            ex.setdefault(fn[:-5], []).append(d[:-len("_city")])
            if os.path.isdir(CHARACTERS):
                for d in sorted(os.listdir(CHARACTERS)):
                    if os.path.isfile(os.path.join(CHARACTERS, d, d + ".gltf")):
                        ex["characters/" + d] = ["*"]
            self._exports = ex
        return self._exports

    def model_path(self, planet, template):
        """Where the game reads the look from on that planet: its own export, else another's."""
        if template.startswith("characters/"):
            return template, True
        stem = stem_of(template)
        own = os.path.join(TERRAIN, planet + "_city", "people", stem + ".gltf")
        if os.path.isfile(own):
            return own, True
        for p in self.exports().get(stem, []):
            path = os.path.join(TERRAIN, p + "_city", "people", stem + ".gltf")
            if os.path.isfile(path):
                return path, False
        return None, False

    def people(self, world):
        """The [npc]s and [crowd]s of a world's files."""
        npcs, crowds = [], []
        for rel in world["files"]:
            text = self.text(rel)
            town = None
            for s in inidraft.sections(text):
                v = {f["k"]: f["v"] for f in s["f"]}
                if s["h"] in ("hub", "town") and town is None:
                    town = v.get("Name")
                if s["h"] == "npc":
                    ti = next((i for i, f in enumerate(s["f"]) if f["k"] == "Template"), None)
                    if ti is not None:
                        npcs.append({"f": rel, "l": s["l"], "name": v.get("Name") or "(no name)", "town": town or "",
                                     "t": s["f"][ti]["v"], "ti": ti})
                elif s["h"] == "crowd":
                    crowds.append({"f": rel, "l": s["l"], "town": town or "", "count": v.get("Count", ""),
                                   "t": [[f["v"], i] for i, f in enumerate(s["f"]) if f["k"] == "Template"]})
        return npcs, crowds

    def fixed_all(self):
        """{"planet|template": {key: index}} from people_looks.ini (as drafted)."""
        out = {}
        for s in inidraft.sections(self.text(LOOKS)):
            if s["h"] != "people_look":
                continue
            v = {f["k"]: f["v"] for f in s["f"]}
            if not v.get("Planet") or not v.get("Template"):
                continue
            colors = {}
            for pair in (v.get("Colors") or "").split():
                k, _, n = pair.partition("=")
                if n.lstrip("-").isdigit():
                    colors[k] = int(n)
            out["%s|%s" % (v["Planet"].lower(), v["Template"])] = colors
        return out

    # ---------------------------------------------------------------- pictures

    def pic(self, planet, template, fixed):
        """A look's picture on a planet: (key, job or None if it's drawn)."""
        path, _ = self.model_path(planet, template)
        if not path:
            return "", None
        key = "civ_" + hashlib.sha1(("%s|%s|%s" % (planet, template, json.dumps(fixed, sort_keys=True))).encode()).hexdigest()[:20]
        if self.pictures.ready(key):
            return key, None
        person = template if template.startswith("characters/") else \
            "res://" + os.path.relpath(path, GAME).replace("\\", "/")
        return key, {"person": person, "fixed": fixed}

    # ---------------------------------------------------------------- the page's state

    def state(self, planet=None):
        worlds = self.worlds()
        world = next((w for w in worlds if w["id"] == planet), worlds[0] if worlds else None)
        fixed = self.fixed_all()
        out = {"worlds": [{k: w[k] for k in ("id", "name", "kind")} for w in worlds], "planet": world and world["id"]}
        if world:
            npcs, crowds = self.people(world)
            used = []
            for t in [n["t"] for n in npcs] + [t for c in crowds for t, _ in c["t"]]:
                if t not in used:
                    used.append(t)
            pics, jobs = {}, {}
            for t in used:
                key, job = self.pic(world["id"], t, fixed.get("%s|%s" % (world["id"], t), {}))
                pics[t] = key
                if job:
                    jobs[key] = job
            self.pictures.request(jobs)
            ex = self.exports()
            out.update(npcs=npcs, crowds=crowds, pics=pics, missing=sorted(jobs),
                       fixed={t: fixed.get("%s|%s" % (world["id"], t), {}) for t in used},
                       models={t: {"label": label_of(t), "own": world["id"] in ex.get(stem_of(t), []) or t.startswith("characters/"),
                                   "drawn": bool(self.model_path(world["id"], t)[0])} for t in used})
        out["revs"] = {rel: inidraft.rev(self.text(rel)) for rel in (world["files"] + [LOOKS] if world else [LOOKS])}
        out["drafts"] = self.draft_state()
        out["pictures_why"] = self.pictures.why
        return out

    def catalog(self):
        """Every look the game has a model for: [[template, label, planets]]."""
        rows = []
        for stem, planets in self.exports().items():
            t = template_of(stem)
            rows.append([t, label_of(t), planets])
        rows.sort(key=lambda r: r[1].lower())
        return {"models": rows}

    def model(self, planet, template):
        """A look's colours, for fixing them: [{key, label, palette: [#rrggbb], default, varies}]."""
        path, own = self.model_path(planet, template)
        out = {"template": template, "label": label_of(template), "own": own, "vars": []}
        if not path or template.startswith("characters/"):
            return out
        try:
            with open(path[:-5] + ".colors.json", encoding="utf-8") as f:
                data = json.load(f)
        except (OSError, ValueError):
            return out
        palettes = data.get("palettes") or {}
        seen = set()

        def add(factor, material, second=False):
            if not isinstance(factor, dict) or "variable" not in factor:
                return
            var = factor["variable"]
            key = var if factor.get("shared") or not material else "%s/%s" % (material, var)
            if key in seen:
                return
            seen.add(key)
            hexes = palettes.get(factor.get("palette") or "", "")
            pal = ["#" + hexes[i:i + 6] for i in range(0, len(hexes) - 5, 6)]
            if not pal:
                return
            what = "skin" if "skin" in var else ("whole body" if factor.get("shared") else material_label(material or "face"))
            out["vars"].append({"key": key, "label": what + (" (second colour)" if second else ""),
                                "palette_name": (factor.get("palette") or "").rsplit("/", 1)[-1],
                                "palette": pal, "default": int(factor.get("index") or 0),
                                "varies": len(pal) >= SMALLEST_VARIED, "range": min(len(pal), VARIED_ENTRIES)})

        for material, entry in sorted((data.get("materials") or {}).items()):
            if not isinstance(entry, dict):
                continue
            if "layers" in entry:
                for layer in entry["layers"]:
                    add(layer.get("color"), None)
                continue
            add(entry.get("MAIN"), material)
            add(entry.get("HUEB"), material, True)
        out["vars"].sort(key=lambda v: (v["key"] != "index_color_skin" and "skin" not in v["label"], v["label"]))
        fixed = self.fixed_all().get("%s|%s" % (planet, template), {})
        out["fixed"] = fixed
        key, job = self.pic(planet, template, fixed)
        if job:
            self.pictures.request({key: job})
        out["pic"] = key
        return out

    def preview(self, planet, template):
        key, job = self.pic(planet, template, self.fixed_all().get("%s|%s" % (planet, template), {}))
        if job:
            self.pictures.request({key: job})
        return {"key": key, "drawn": job is None}

    # ---------------------------------------------------------------- edits

    def _edit_file(self, rel, rev, change):
        with self.drafts.lock:
            cur = self.text(rel)
            if rev is not None and rev != inidraft.rev(cur):
                raise Refused("CHANGED: %s changed since the page read it: reload" % rel)
            new = change(cur)
            if new != cur:
                self.drafts.put(rel, new)
                self._texts[rel] = new

    def _known(self, template):
        t = inidraft.clean_value(template, "a look")
        if t.startswith("characters/"):
            if t not in self.exports():
                raise Refused("there's no Battlefront II character %s" % t)
            return t
        stem = stem_of(t)
        if t != template_of(stem) or stem not in self.exports():
            raise Refused("there's no model for %s: pick one from the list" % t)
        return t

    def edit(self, b):
        op = b.get("op")
        rev = b.get("rev")
        f = str(b.get("f") or "")
        if op in ("npc", "crowd_add", "crowd_set", "crowd_remove"):
            world = next((w for w in self.worlds() if f in w["files"]), None)
            if not world:
                raise Refused("%s isn't a planet's hub file" % f)
            line = int(b.get("l") or 0)
            if op == "npc":
                t = self._known(b.get("t", ""))

                def change(text):
                    s = inidraft.section_at(text, line, "npc")
                    i = next((i for i, x in enumerate(s["f"]) if x["k"] == "Template"), None)
                    if i is None:
                        raise Refused("that NPC has no Template")
                    return inidraft.set_field(text, line, i, "Template", t, "npc")
            elif op == "crowd_add":
                t = self._known(b.get("t", ""))

                def change(text):
                    s = inidraft.section_at(text, line, "crowd")
                    idx = [i for i, x in enumerate(s["f"]) if x["k"] == "Template"]
                    if any(s["f"][i]["v"] == t for i in idx):
                        raise Refused("the crowd has that look already")
                    return inidraft.add_field(text, line, "Template", t, idx[-1] if idx else None, "crowd")
            elif op == "crowd_set":
                t = self._known(b.get("t", ""))

                def change(text):
                    s = inidraft.section_at(text, line, "crowd")
                    i = int(b["i"])
                    if not 0 <= i < len(s["f"]) or s["f"][i]["k"] != "Template":
                        raise Refused("that look isn't in the crowd any more: reload")
                    return inidraft.set_field(text, line, i, "Template", t, "crowd")
            else:
                def change(text):
                    s = inidraft.section_at(text, line, "crowd")
                    i = int(b["i"])
                    if not 0 <= i < len(s["f"]) or s["f"][i]["k"] != "Template":
                        raise Refused("that look isn't in the crowd any more: reload")
                    if sum(1 for x in s["f"] if x["k"] == "Template") <= 1:
                        raise Refused("a crowd needs at least one look")
                    return inidraft.delete_field(text, line, i, "crowd")
            self._edit_file(f, rev, change)
        elif op == "replace":  # a look, everywhere on a planet (its NPCs and crowds)
            world = next((w for w in self.worlds() if w["id"] == b.get("planet")), None)
            if not world:
                raise Refused("no such planet")
            old, new = str(b.get("from") or ""), self._known(b.get("t", ""))
            n = 0
            for rel in world["files"]:
                def change(text):
                    nonlocal n
                    for s in reversed(inidraft.sections(text)):
                        if s["h"] not in ("npc", "crowd"):
                            continue
                        idx = [i for i, x in enumerate(s["f"]) if x["k"] == "Template"]
                        has_new = any(s["f"][i]["v"] == new for i in idx)
                        for i in reversed(idx):
                            if s["f"][i]["v"] != old:
                                continue
                            n += 1
                            if s["h"] == "crowd" and has_new:
                                text = inidraft.delete_field(text, s["l"], i, "crowd")
                            else:
                                text = inidraft.set_field(text, s["l"], i, "Template", new, s["h"])
                                has_new = True
                    return text
                self._edit_file(rel, None, change)
            if not n:
                raise Refused("nobody on %s wears that look" % world["name"])
        elif op == "colors":
            planet = str(b.get("planet") or "").lower()
            if not any(w["id"] == planet for w in self.worlds()):
                raise Refused("no such planet")
            template = inidraft.clean_value(b.get("t", ""), "a look")
            colors = b.get("colors") or {}
            if not isinstance(colors, dict):
                raise Refused("bad colours")
            pairs = []
            for k, v in sorted(colors.items()):
                if not re.fullmatch(r"[A-Za-z0-9_./-]+", str(k)) or not isinstance(v, int) or not 0 <= v < 1024:
                    raise Refused("bad colour %r" % k)
                pairs.append("%s=%d" % (k, v))
            value = " ".join(pairs)

            def change(text):
                for s in inidraft.sections(text):
                    if s["h"] != "people_look":
                        continue
                    v = {f["k"]: f["v"] for f in s["f"]}
                    if (v.get("Planet") or "").lower() == planet and v.get("Template") == template:
                        if not value:
                            start, end = inidraft.block_span(text, s["l"])
                            return inidraft.replace_block(text, start, end, "")
                        i = next((i for i, f in enumerate(s["f"]) if f["k"] == "Colors"), None)
                        if i is None:
                            return inidraft.add_field(text, s["l"], "Colors", value, None, "people_look")
                        return inidraft.set_field(text, s["l"], i, "Colors", value, "people_look")
                if not value:
                    return text
                block = "[people_look]\nPlanet = %s\nTemplate = %s\nColors = %s" % (planet, template, value)
                return inidraft.insert_block(text, len(text.split("\n")), block)
            self._edit_file(LOOKS, rev, change)
        else:
            raise Refused("no such edit")
        self.check.wake.set()
        return self.state(b.get("planet") or b.get("p"))

    def discard(self, planet=None):
        self.drafts.discard()
        self.check.wake.set()
        return self.state(planet)

    # ---------------------------------------------------------------- describing and committing

    def changes(self):
        """What the drafts change, a line each, as people say it."""
        out = []
        d = self.drafts.load()
        names = {w["id"]: w["name"] for w in self.worlds()}
        for rel, f in sorted(d.items()):
            if rel == LOOKS:
                def looks(text):
                    r = {}
                    for s in inidraft.sections(text):
                        v = {x["k"]: x["v"] for x in s["f"]}
                        if s["h"] == "people_look" and v.get("Planet") and v.get("Template"):
                            r[(v["Planet"].lower(), v["Template"])] = v.get("Colors", "")
                    return r
                a, b2 = looks(f["base"]), looks(f["text"])
                for k in sorted(set(a) | set(b2)):
                    if a.get(k) == b2.get(k):
                        continue
                    where = "%s on %s" % (label_of(k[1]), names.get(k[0], k[0]))
                    if not b2.get(k):
                        out.append("%s: colours random again" % where)
                    else:
                        n = len(b2[k].split())
                        out.append("%s: %d colour%s fixed" % (where, n, "" if n == 1 else "s"))
                continue

            def people(text):
                npcs, crowds, town = [], [], None
                for s in inidraft.sections(text):
                    v = {x["k"]: x["v"] for x in s["f"]}
                    if s["h"] in ("hub", "town") and town is None:
                        town = v.get("Name")
                    if s["h"] == "npc":
                        npcs.append((v.get("Name") or "?", v.get("Template", "")))
                    elif s["h"] == "crowd":
                        crowds.append([x["v"] for x in s["f"] if x["k"] == "Template"])
                return npcs, crowds, town or rel.rsplit("/", 1)[-1][:-4]
            n0, c0, town = people(f["base"])
            n1, c1, _ = people(f["text"])
            for (name, t0), (_, t1) in zip(n0, n1):
                if t0 != t1:
                    out.append("%s's %s is %s (was %s)" % (town, name, label_of(t1), label_of(t0)))
            for i, (a, b2) in enumerate(zip(c0, c1)):
                plus = [label_of(t) for t in b2 if t not in a]
                minus = [label_of(t) for t in a if t not in b2]
                if plus or minus:
                    out.append("%s's crowd%s: %s" % (town, " %d" % (i + 1) if len(c1) > 1 else "",
                                                     ", ".join(["+ " + x for x in plus] + ["- " + x for x in minus])))
        return out

    def draft_state(self):
        d = self.drafts.load()
        return {"files": sorted(d), "changes": self.changes() if d else [], "check": self.check.current() if d else {}}

    def commit(self, message, planet=None):
        with self.drafts.lock:
            if not self.drafts.load():
                raise Refused("there's nothing to commit")
            result = self.check.check()
            if result.get("ok") is False:
                raise Refused("the game can't read the drafts: %s" % "; ".join(result["problems"][:5]))
            if not message.strip():
                ch = self.changes()
                message = "Civilians: %s." % "; ".join(ch) if ch else "Civilians: edited."
            sha = inidraft.commit_files(self.drafts, message.strip() + "\n")
        st = self.state(planet)
        st["committed_sha"] = sha
        st["unchecked"] = result.get("ok") is None
        return st
