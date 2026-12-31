"""Data Pond: every bit of the game's data (quests, items, NPCs, creatures, loot,
professions, crafting, structures, battles, the world) as one live local portal.

  python -I tools/pond/pond.py [--port 8650] [--no-open] [--every 2]

Reads every data .ini under game/ and the imported Battlefront II data the
assets export writes (game/imported_assets/{items,loadouts,vehicles,maps}),
read-only. Serves http://127.0.0.1:<port>/ to this machine only. It looks for
changed files every --every seconds, re-reads only those, and the open page
redraws itself and says what changed. Started a second time, it opens the
running one.

Every [section] is a record; [step]s belong to the [quest] above them, [team]s
to their [battlefield], a vehicle file's [weapon]s and [seat]s to its
[vehicle], and so on (CHILD_OF). The page links any value that names another
record's Id (or an NPC's Name) and lists what refers to each record.

It edits them too: the game's own data files (not the imported Battlefront II
data, which the assets export writes, nor the bot roster, which the Roster
Editor edits). Each edit is kept as a draft (in %LOCALAPPDATA%\\swbfo_pond,
outside the repository) and shown in place of the file until it's committed
or discarded; the drafts are read by the game's own loaders (swbfo_roster
check-game, on a copy of game/ with them in) before Commit writes one commit on
main holding only the drafted files (tools/pond/inidraft.py). Nothing is
pushed: the release loop pushes main's commits with the rest.
"""
import argparse
import gzip
import hashlib
import http.server
import json
import os
import re
import secrets
import subprocess
import sys
import threading
import time
import urllib.parse
import urllib.request
import webbrowser

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import derive  # noqa: E402  (computed fields and field types, shared with the wiki)
import inidraft  # noqa: E402  (drafts and the commit, shared with the Roster Editor)
from inidraft import Refused  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
GAME = os.path.join(ROOT, "game")
STATE = os.environ.get("SWBFO_POND_STATE") or os.path.join(os.environ.get("LOCALAPPDATA") or os.path.expanduser("~"),
                                                       "swbfo_pond")
# Files the pond shows but doesn't edit: the Roster Editor's (tools/roster).
NOT_HERE = {"items/bot_roster.ini": "the Roster Editor edits the bot roster (Desktop: SWBFO Roster Editor)"}
EXE_CANDIDATES = [
    os.path.join(ROOT, "build", "msvc", "server", "Release", "swbfo_roster.exe"),
    r"E:\swbfo_build\roster_build\server\Release\swbfo_roster.exe",
    r"E:\swbfo_build\release_wt\server\Release\swbfo_roster.exe",
]

# (folder under game/, recurse, folders to skip, source label)
SOURCES = [
    ("", True, {"imported_assets", "addons", ".godot", "bin", "tests", "tools", "scenes", "ui", "rendering", "audio"}, "game"),
    ("imported_assets/items", True, set(), "imported"),
    ("imported_assets/loadouts", True, set(), "imported"),
    ("imported_assets/vehicles", True, set(), "imported"),
    ("imported_assets/maps", True, set(), "imported"),
]
# Sections that belong to the nearest open section of one of these kinds in the same file.
CHILD_OF = {
    "step": {"quest"},
    "team": {"battlefield"}, "natives": {"battlefield"},
    "place": {"site"},
    "weapon": {"vehicle"}, "seat": {"vehicle"}, "damage": {"vehicle"},
    "roster_loadout": {"roster_bot"},
}
# Sections that stand alone but name the section they follow (a perk's profession).
PARENTED = {"perk": "profession", "crowd": "town", "ground": "town",
            "roster_bot": "roster_side", "roster_kit": "roster_side"}
# Same section name, different thing, told apart by where it lives.
RENAME = {("imported_assets/maps/", "post"): "command_post", ("hubs/news", "post"): "news_post",
          ("battlefields/", "post"): "battle_post", ("imported_assets/maps/", "vehicle_spawn"): "vehicle_spawn"}
# The bot roster (game/items/bot_roster.ini, edited with tools/roster) shares
# section names with other files ([loadout]): all its own.
RENAME.update({("items/bot_roster", k): "roster_" + k for k in ("side", "kit", "bot", "loadout")})
IGNORED = {"include", "catalog"}
SECTION = re.compile(r"^\[([^\]]+)\]\s*$")


def source_files():
    out = []
    for sub, recurse, skip, label in SOURCES:
        base = os.path.join(GAME, sub)
        if not os.path.isdir(base):
            continue
        for dp, dns, fns in os.walk(base):
            dns[:] = [d for d in dns if d not in skip] if recurse else []
            for fn in fns:
                if fn.endswith(".ini"):
                    p = os.path.join(dp, fn)
                    out.append((os.path.relpath(p, GAME).replace("\\", "/"), p, label))
    return out


def planet_of(rel, planets):
    name = rel.rsplit("/", 1)[-1][:-4]
    for p in planets:
        if name == p or name.startswith(p + "_"):
            return p
    return None


def kind_of(rel, header):
    """A section's kind, as parse_text names it (RENAME)."""
    kind = header.strip()
    for (prefix, k), new in RENAME.items():
        if k == kind and rel.startswith(prefix):
            kind = new
    return kind


def parse_file(rel, path):
    with open(path, encoding="utf-8", errors="replace") as f:
        return parse_text(rel, f.read())


def parse_text(rel, text):
    """[section]s as records: kind, line, fields [[key, value]], children, the comment above it.
    (Also the website's wiki's reader: tools/wiki/build_wiki.py.)"""
    lines = text.splitlines()
    doc, records, comments = [], [], []
    cur = None
    open_by_kind = {}
    seen_section = False
    for n, raw in enumerate(lines, 1):
        s = raw.strip()
        if not s:
            continue
        if s.startswith(";") or s.startswith("#"):
            text = s.lstrip(";#").strip()
            (comments if seen_section else doc).append(text)
            continue
        m = SECTION.match(s)
        if m:
            kind = m.group(1).strip()
            for (prefix, k), new in RENAME.items():
                if k == kind and rel.startswith(prefix):
                    kind = new
            rec = {"k": kind, "l": n, "v": [], "note": "\n".join(comments).strip()}
            comments = []
            seen_section = True
            parent_kinds = CHILD_OF.get(kind)
            parent = None
            if parent_kinds:
                for pk in parent_kinds:
                    if pk in open_by_kind:
                        parent = open_by_kind[pk]
            if parent is not None:
                parent.setdefault("ch", []).append(rec)
            else:
                if kind in PARENTED:
                    p = open_by_kind.get(PARENTED[kind]) or (open_by_kind.get("hub") if PARENTED[kind] == "town" else None)
                    if p is not None:
                        rec["parent"] = p
                records.append(rec)
                open_by_kind[kind] = rec
            cur = rec
            continue
        if cur is None:
            continue
        if "=" in s:
            k, v = s.split("=", 1)
            cur["v"].append([k.strip(), v.strip()])
            comments = []
        elif cur["v"]:  # a continuation line
            cur["v"][-1][1] += " " + s
    return "\n".join(doc).strip(), [r for r in records if r["k"] not in IGNORED]


def first(rec, *keys):
    for k in keys:
        for kk, v in rec["v"]:
            if kk == k and v:
                return v
    return None


def finish(rel, label, doc, records, planets):
    """Ids, names, keys and context for one file's records."""
    town = None
    for r in records:
        if r["k"] in ("hub", "town"):
            town = first(r, "Name")
            break
    planet = planet_of(rel, planets)
    out = []
    for r in records:
        rid = first(r, "Id")
        if rid is None and r["k"] in ("weapon", "loadout", "vehicle", "group", "action") and label == "imported":
            rid = first(r, "Name")
        if rid is None and r["k"] in ("vehicle", "loadout", "battlefield", "gear"):
            rid = rel.rsplit("/", 1)[-1][:-4] if r["k"] != "gear" else first(r, "Name")
        name = first(r, "Name", "Title", "Label")
        if r["k"] == "lair":
            name = "Lair: " + (first(r, "Type") or "?")
        elif r["k"] == "fare":
            name = "%s → %s" % (first(r, "From"), first(r, "To"))
        elif r["k"] == "crowd":
            name = "Crowd" + (" in " + town if town else "")
        elif r["k"] == "people_look":
            t = (first(r, "Template") or "?").rsplit("/", 1)[-1].replace("shared_", "").replace(".iff", "")
            name = "%s on %s" % (t, first(r, "Planet") or "?")
        elif r["k"] == "look":
            name = "Sky & light" + (": " + planet if planet else "")
        elif r["k"] == "roster_side":
            name = (first(r, "Faction") or "?").capitalize()
        elif r["k"] in ("place", "ground") and not name:
            t = first(r, "Template") or "?"
            name = t.rsplit("/", 1)[-1].replace("shared_", "").replace(".iff", "")
        elif r["k"] == "spawns" and not name:
            name = "Resource spawn rules"
        elif r["k"] == "curve" and not name:
            name = "Experience curve"
        elif r["k"] in ("offer", "sabacc_offer", "blueprint") and not name:
            name = "%s · %s" % (first(r, "Town") or first(r, "Faction") or first(r, "Group") or "?", first(r, "Rank") or "")
        elif r["k"] == "basic":
            name = "Basic blueprints"
        elif r["k"] == "family" and not name:
            what = first(r, "Match") or first(r, "Archetype") or first(r, "ArmorClass") or first(r, "Kind") or "?"
            name = "%s: %s" % (first(r, "Group") or "?", what if len(what) <= 48 else what[:46] + "…")
        name = name or rid or "%s line %d" % (r["k"], r["l"])
        ctx = town or (first(r, "Planet")) or planet
        key = "%s:%s" % (r["k"], rid) if rid else "%s:%s#%d" % (r["k"], rel, r["l"])
        rec = {"key": key, "k": r["k"], "i": rid, "n": name, "f": rel, "l": r["l"], "c": ctx, "src": label,
               "v": r["v"], "note": r["note"]}
        if r.get("ch"):
            rec["ch"] = [{"k": c["k"], "l": c["l"], "v": c["v"], "note": c["note"]} for c in r["ch"]]
        out.append(rec)
    # a perk names its profession, a crowd its town: the parent section's key
    key_of = {id(r): rec["key"] for r, rec in zip(records, out)}
    for r, rec in zip(records, out):
        if r.get("parent") is not None and id(r["parent"]) in key_of:
            rec["pk"] = key_of[id(r["parent"])]
    return out


def sig(rec):
    return hashlib.sha1(json.dumps([rec["v"], rec.get("ch"), rec["n"]], sort_keys=True).encode()).hexdigest()[:12]


class Pond:
    def __init__(self):
        self.cond = threading.Condition()
        self.scan_lock = threading.RLock()
        self.drafts = inidraft.Drafts(os.path.join(STATE, "drafts.json"))
        self.head = None
        self.tracked = set()
        self.stuck = {}
        self._draft_names = set()
        self._merged = {}
        self.version = 0
        self.files = {}      # rel -> {mtime, size, label, doc, records, error}
        self.changes = []    # newest last
        self.cache = None
        self.planets = []
        self.stats = {}
        self.stats_exe = None
        self.foes_thread = None
        self.foes_stale = False

    def load_stats(self, foes=False):
        """Weapon stats from swbfo_wiki_export (server/wiki_export.cpp), when a build has one; with `foes`,
        the hubs' placed foes too (seconds: load_foes runs that aside)."""
        exe = self.stats_exe
        if not exe:
            for cand in (os.path.join(ROOT, "build", "msvc", "server", "Release", "swbfo_wiki_export.exe"),
                         os.path.join(ROOT, "build", "server", "swbfo_wiki_export")):
                if os.path.exists(cand):
                    exe = cand
                    break
        if not exe:
            return
        try:
            self.stats = derive.load_stats(exe=exe, game=GAME, spawns=foes)
        except Exception as e:  # a half-saved item file: keep the last stats
            print("weapon stats failed:", type(e).__name__, e, flush=True)

    def load_foes(self):
        """Foes as they stand in the game, in the background; the page reloads when they're in."""
        with self.cond:
            self.foes_stale = True
            if self.foes_thread:
                return

            def run():
                while True:
                    with self.cond:
                        if not self.foes_stale:
                            self.foes_thread = None
                            return
                        self.foes_stale = False
                    self.load_stats(foes=True)
                    with self.cond:
                        self.version += 1
                        self.cache = None
                        self.cond.notify_all()

            self.foes_thread = threading.Thread(target=run, daemon=True)
            self.foes_thread.start()

    def load_planets(self):
        p = os.path.join(GAME, "hubs", "galaxy.ini")
        names = []
        if os.path.exists(p):
            _, recs = parse_file("hubs/galaxy.ini", p)
            names = [(first(r, "Name") or "").lower().replace(" ", "") for r in recs if r["k"] == "planet"]
        self.planets = sorted([n for n in names if n], key=len, reverse=True) or \
            ["tatooine", "corellia", "naboo", "rori", "talus", "lok", "dantooine", "dathomir", "endor", "yavin4"]

    def scan(self):
        """Re-read changed files; returns the change event, or None."""
        with self.scan_lock:
            return self._scan()

    def _scan(self):
        head = inidraft.git("rev-parse", "HEAD", check=False)
        if head != self.head:  # a commit: the tracked files, and the drafts merged onto it
            self.head = head
            self.tracked = {p[len("game/"):] for p in inidraft.tracked(["game"])}
            self.stuck = self.drafts.rebase()
        drafted = {rel[len("game/"):]: self.view_text(rel[len("game/"):], f)
                   for rel, f in self.drafts.load().items() if rel.startswith("game/")}
        seen = {}
        for rel, path, label in source_files():
            try:
                st = os.stat(path)
            except OSError:
                continue
            seen[rel] = (path, label, st.st_mtime, st.st_size)
        for rel, text in drafted.items():
            p = seen.get(rel, (os.path.join(GAME, *rel.split("/")), "game", 0, 0))
            seen[rel] = (p[0], p[1], p[2], len(text), inidraft.rev(text))
        sigs = {rel: v[2:] for rel, v in seen.items()}
        touched = [rel for rel, v in seen.items() if rel not in self.files or self.files[rel]["sig"] != sigs[rel]]
        gone = [rel for rel in self.files if rel not in seen]
        if not touched and not gone:
            if self._draft_names != set(drafted):
                self._draft_names = set(drafted)
                with self.cond:
                    self.version += 1
                    self.cache = None
                    self.cond.notify_all()
            return None
        self._draft_names = set(drafted)
        if "hubs/galaxy.ini" in touched or not self.planets:
            self.load_planets()
        if not self.files or any(rel.startswith(("items/", "imported_assets/items/")) for rel in touched):
            self.load_stats()
        if not self.files or any(rel.startswith("hubs/") for rel in touched):
            self.load_foes()
        event = {"t": time.time(), "files": [], "added": [], "removed": [], "changed": []}
        initial = not self.files
        for rel in touched:
            path, label, mtime, size = seen[rel][:4]
            old = {r["key"]: sig(r) for r in self.files.get(rel, {}).get("records", [])}
            try:
                if rel in drafted:
                    text = drafted[rel]
                else:
                    with open(path, encoding="utf-8", errors="replace") as f:
                        text = f.read()
                doc, recs = parse_text(rel, text)
                recs = finish(rel, label, doc, recs, self.planets)
                err = None
            except Exception as e:  # a half-saved file: keep going, say so
                text, doc, recs, err = "", "", [], "%s: %s" % (type(e).__name__, e)
            self.files[rel] = {"mtime": mtime, "size": size, "label": label, "doc": doc, "records": recs, "error": err,
                               "sig": sigs[rel], "draft": rel in drafted, "rev": inidraft.rev(text.replace("\r\n", "\n"))}
            new = {r["key"]: sig(r) for r in recs}
            if not initial:
                a = [k for k in new if k not in old]
                d = [k for k in old if k not in new]
                c = [k for k in new if k in old and new[k] != old[k]]
                if a or d or c:
                    event["files"].append(rel)
                    event["added"] += a
                    event["removed"] += d
                    event["changed"] += c
        for rel in gone:
            event["files"].append(rel)
            event["removed"] += [r["key"] for r in self.files[rel]["records"]]
            del self.files[rel]
        with self.cond:
            if not initial and event["files"]:
                self.changes.append(event)
                del self.changes[:-40]
            self.version += 1
            self.cache = None
            self.cond.notify_all()
        return event

    def payload(self):
        with self.cond:
            if self.cache is not None:
                return self.cache
            version = self.version
            files = {rel: {"mtime": f["mtime"], "size": f["size"], "src": f["label"], "doc": f["doc"],
                           "n": len(f["records"]), "error": f["error"], "draft": f["draft"], "rev": f["rev"],
                           "ed": self.editable(rel, f["label"]), "why": NOT_HERE.get(rel)}
                     for rel, f in self.files.items()}
            records = [dict(r) for f in self.files.values() for r in f["records"]]
            changes = list(self.changes)
        # Outside the lock: derive takes seconds, and /wait shouldn't.
        cache = self.build(version, files, records, changes)
        with self.cond:
            if self.version == version:
                self.cache = cache
        return cache

    def build(self, version, files, records, changes):
        count = {}
        for r in records:
            count[r["key"]] = count.get(r["key"], 0) + 1
        # the same id in two files (one creature on two planets): tell them apart
        records = [dict(r, key="%s@%s" % (r["key"], r["f"])) if count[r["key"]] > 1 else r for r in records]
        count = {}
        for r in records:
            count[r["key"]] = count.get(r["key"], 0) + 1
        # ...and twice in one file, by line
        records = [dict(r, key="%s:%d" % (r["key"], r["l"])) if count[r["key"]] > 1 else r for r in records]
        try:
            derived = derive.derive(records, self.stats)
        except Exception as e:  # a half-saved file can break a rule: show the records anyway
            print("derive failed:", type(e).__name__, e, flush=True)
            derived = {"kinds": {}, "labels": derive.LABELS, "stock": {}, "error": str(e)}
        body = json.dumps({"version": version, "generated": time.time(), "root": GAME.replace("\\", "/"),
                           "files": files, "records": records, "changes": changes, "schema": derived,
                           "stuck": {k[len("game/"):]: v for k, v in self.stuck.items()}},
                          separators=(",", ":")).encode()
        return (version, body, gzip.compress(body, 6))

    def view_text(self, rel, draft=None):
        """A file as the pond shows it: the working tree, with its draft's edits
        merged in (the draft alone, where they clash); None if there's no file."""
        d = draft if draft is not None else self.drafts.load().get("game/" + rel)
        wt, _ = inidraft.worktree_text("game/" + rel)
        if not d:
            return wt
        if wt is None or wt == d["base"] or wt == d["text"]:
            return d["text"]
        key = (rel, inidraft.rev(d["text"]), inidraft.rev(d["base"]), inidraft.rev(wt))
        if key not in self._merged:
            if len(self._merged) > 200:
                self._merged.clear()
            merged, conflicts = inidraft.merge3(d["text"], d["base"], wt)
            self._merged[key] = d["text"] if conflicts else merged
        return self._merged[key]

    def editable(self, rel, label="game"):
        return label == "game" and rel in self.tracked and rel not in NOT_HERE

    def wait(self, after, timeout):
        with self.cond:
            self.cond.wait_for(lambda: self.version > after, timeout=timeout)
            return {"version": self.version, "changes": self.changes[-5:]}

    def watch(self, every):
        while True:
            time.sleep(every)
            try:
                ev = self.scan()
                if ev and ev["files"]:
                    print("%s  %s: +%d ~%d -%d" % (time.strftime("%H:%M:%S"), ", ".join(ev["files"][:4]),
                                                    len(ev["added"]), len(ev["changed"]), len(ev["removed"])), flush=True)
            except Exception as e:
                print("scan failed:", e, flush=True)


# ------------------------------------------------------------------ editing

def find_exe(override=None):
    if override:
        return override if os.path.isfile(override) else None
    found = [p for p in EXE_CANDIDATES if os.path.isfile(p)]
    return max(found, key=os.path.getmtime) if found else None


def describe_file(rel, base, text, planets):
    """What changed in one file, record by record: [line]."""
    def recs(t):
        # By Id; one without, by its kind and name and which of those it is (its line moves with any edit above it).
        _, rs = parse_text(rel, t)
        out, seen = {}, {}
        for r in finish(rel, "game", "", rs, planets):
            k = r["key"] if r.get("i") else "%s:%s" % (r["k"], r["n"])
            seen[k] = seen.get(k, 0) + 1
            out[k if seen[k] == 1 else "%s~%d" % (k, seen[k])] = r
        return out
    old, new = recs(base or ""), recs(text)
    short = lambda v: v if len(v) <= 70 else v[:67] + "..."
    named = lambda r: r["n"] + (" (%s)" % r["c"] if r.get("c") and r["c"] != r["n"] else "")
    lines = []
    for k, r in new.items():
        if k not in old:
            lines.append("added %s %s" % (r["k"], named(r)))
            continue
        o = old[k]
        diffs = []
        ok_, nk_ = {}, {}
        for kk, v in o["v"]:
            ok_.setdefault(kk, []).append(v)
        for kk, v in r["v"]:
            nk_.setdefault(kk, []).append(v)
        for kk in list(nk_) + [x for x in ok_ if x not in nk_]:
            a, b = ok_.get(kk), nk_.get(kk)
            if a == b:
                continue
            if a is None:
                diffs.append("%s %s (new)" % (kk, short(", ".join(b))))
            elif b is None:
                diffs.append("no %s (was %s)" % (kk, short(", ".join(a))))
            else:
                diffs.append("%s %s (was %s)" % (kk, short(", ".join(b)), short(", ".join(a))))
        och, nch = o.get("ch") or [], r.get("ch") or []
        for i in range(max(len(och), len(nch))):
            a = och[i]["v"] if i < len(och) else None
            b = nch[i]["v"] if i < len(nch) else None
            if a != b:
                kind = (nch[i] if i < len(nch) else och[i])["k"]
                diffs.append("%s %d %s" % (kind, i + 1, "added" if a is None else "removed" if b is None else "edited"))
        if diffs or o["note"] != r["note"]:
            lines.append("%s: %s" % (named(r), "; ".join(diffs) if diffs else "its note"))
    for k, o in old.items():
        if k not in new:
            lines.append("removed %s %s" % (o["k"], named(o)))
    if not lines and base != text:
        lines.append("comments and spacing")
    return lines


class Editing:
    """The page's edits, on the pond's drafts."""

    def __init__(self, pond, exe):
        self.pond = pond
        self.check = inidraft.GameCheck(exe, pond.drafts, os.path.join(STATE, "check"), GAME)
        threading.Thread(target=self.check.loop, daemon=True).start()

    def target(self, f):
        rel = str(f or "")
        if rel not in self.pond.files:
            raise Refused("there's no data file %s" % rel)
        if not self.pond.editable(rel, self.pond.files[rel]["label"]):
            raise Refused(NOT_HERE.get(rel) or "%s isn't the game's own data (imported, or not committed yet): "
                                               "the pond doesn't edit it" % rel)
        return rel

    def block(self, f, line):
        rel = self.target(f)
        text = self.pond.view_text(rel) or ""
        s = inidraft.section_at(text, int(line))
        kind = kind_of(rel, s["h"])
        start, end = inidraft.block_span(text, s["l"])
        L = text.split("\n")
        test = self.child_test(rel, kind)
        return {"f": rel, "l": s["l"], "rev": inidraft.rev(text), "text": "\n".join(L[start - 1:end]),
                "children": bool(test) and inidraft.block_span(text, s["l"], test)[1] != end}

    def child_test(self, rel, kind):
        kids = {k for k, parents in CHILD_OF.items() if kind in parents}
        return (lambda h: kind_of(rel, h) in kids) if kids else None

    def edit(self, b):
        rel = self.target(b.get("f"))
        with self.pond.drafts.lock:
            gr = "game/" + rel
            d = self.pond.drafts.load().get(gr)
            cur = self.pond.view_text(rel, d)
            if cur is None:
                raise Refused("%s isn't there any more" % rel)
            if b.get("rev") != inidraft.rev(cur):
                raise Refused("CHANGED: %s changed since the page read it: it's reloading, try again" % rel)
            op, line = b.get("op"), int(b.get("l") or 0)
            header = None
            if line:
                s = inidraft.section_at(cur, line)
                header = s["h"]
                kind = kind_of(rel, header)
            if op == "set":
                new = inidraft.set_field(cur, line, int(b["i"]), b.get("k"), b.get("v", ""), header)
            elif op == "add":
                after = b.get("after")
                new = inidraft.add_field(cur, line, b.get("k"), b.get("v", ""), None if after is None else int(after), header)
            elif op == "del":
                new = inidraft.delete_field(cur, line, int(b["i"]), header)
            elif op == "block":  # the section's text, as typed (its notes, header and fields)
                start, end = inidraft.block_span(cur, line)
                new = inidraft.replace_block(cur, start, end, self.clean_block(b.get("text", "")))
            elif op == "delete":  # the section, its notes, and its own sections (a quest's steps)
                start, end = inidraft.block_span(cur, line, self.child_test(rel, kind))
                new = inidraft.replace_block(cur, start, end, "")
            elif op == "copy":
                start, end = inidraft.block_span(cur, line, self.child_test(rel, kind))
                L = cur.split("\n")
                copy = "\n".join(L[start - 1:end])
                new_id = (b.get("id") or "").strip()
                if new_id:
                    inidraft.clean_value(new_id, "an Id")
                    s0 = inidraft.sections(copy)
                    idx = [i for i, f in enumerate(s0[0]["f"]) if f["k"] == "Id"] if s0 else []
                    if idx:
                        copy = inidraft.set_field(copy, s0[0]["l"], idx[0], "Id", new_id)
                    if any(r.get("i") == new_id and r["k"] == kind for f in self.pond.files.values() for r in f["records"]):
                        raise Refused("there's already a %s with the Id %s" % (kind, new_id))
                new = inidraft.insert_block(cur, end, copy)
            elif op == "new":  # a section typed in, after the section at `l` (its own sections too), else at the end
                text = self.clean_block(b.get("text", ""))
                if not inidraft.sections(text):
                    raise Refused("a new section starts with its [name] line")
                at = inidraft.block_span(cur, line, self.child_test(rel, kind))[1] if line else len(cur.split("\n"))
                new = inidraft.insert_block(cur, at, text)
            else:
                raise Refused("no such edit")
            base_blob, head_text = inidraft.head_file(gr)
            target = d["text"] if d else (head_text or "")
            moved = line
            if op == "block" and line:  # its header's line now (its notes may have grown or shrunk)
                typed = inidraft.sections(self.clean_block(b.get("text", "")))
                moved = inidraft.block_span(cur, line)[0] + typed[0]["l"] - 1 if typed else 0
            draft, conflicts = inidraft.merge3(new, cur, target)
            if conflicts:
                raise Refused("%s has someone else's uncommitted edits on the lines you changed: wait for them to "
                              "commit theirs, then try again" % rel)
            self.pond.drafts.put(gr, draft)
        self.pond.scan()
        self.check.wake.set()
        return {"ok": True, "rev": inidraft.rev(self.pond.view_text(rel) or ""), "l": moved}

    @staticmethod
    def clean_block(text):
        text = str(text).replace("\r\n", "\n")
        if "\r" in text:
            raise Refused("stray carriage return")
        if len(text) > 400_000:
            raise Refused("too much text for one section")
        return text

    def discard(self, f=None):
        self.pond.drafts.discard(("game/" + f) if f else None)
        self.pond.scan()
        self.check.wake.set()
        return self.state()

    def state(self):
        d = self.pond.drafts.load()
        planets = self.pond.planets
        files = []
        changes = []
        for gr, f in sorted(d.items()):
            rel = gr[len("game/"):]
            lines = describe_file(rel, f["base"], f["text"], planets)
            changes += [(rel, x) for x in lines]
            files.append({"f": rel, "changes": lines, "diff": udiff(f["base"], f["text"], gr),
                          "stuck": gr in self.pond.stuck})
        return {"files": files, "message": message_for(changes), "check": self.check.current(),
                "history": [h for h in inidraft.history(["game"], 300) if h["subject"].startswith("Data Pond:")][:30]}

    def commit(self, message):
        with self.pond.drafts.lock:
            d = self.pond.drafts.load()
            if not d:
                raise Refused("there's nothing to commit")
            result = self.check.check()
            if result.get("ok") is False:
                raise Refused("the game can't read the drafts: %s" % "; ".join(result["problems"][:5]))
            if not message.strip():
                changes = [(gr[len("game/"):], x) for gr, f in sorted(d.items())
                           for x in describe_file(gr[len("game/"):], f["base"], f["text"], self.pond.planets)]
                message = message_for(changes)
            sha = inidraft.commit_files(self.pond.drafts, message.strip() + "\n")
        self.pond.scan()
        st = self.state()
        st["committed_sha"] = sha
        st["unchecked"] = result.get("ok") is None
        return st


def udiff(a, b, name):
    import difflib
    out = list(difflib.unified_diff((a or "").split("\n"), b.split("\n"), "a/" + name, "b/" + name, n=2, lineterm=""))
    return "\n".join(out[:4000])


def message_for(changes):
    """The commit's message: what changed, record by record."""
    if not changes:
        return ""
    files = []
    for rel, _ in changes:
        if rel not in files:
            files.append(rel)
    heads = [x for _, x in changes]
    if len(heads) == 1:
        subject = heads[0]
    else:
        subject = "; ".join(heads[:3]) + (" and %d more" % (len(heads) - 3) if len(heads) > 3 else "")
    if len(subject) > 150:
        subject = subject[:147] + "..."
    names = ", ".join(f.rsplit("/", 1)[-1] for f in files[:4]) + (" +%d" % (len(files) - 4) if len(files) > 4 else "")
    body = []
    for rel in files:
        body.append("game/%s:" % rel)
        body += ["- " + x for r, x in changes if r == rel]
    return "Data Pond: %s (%s).\n\n%s" % (subject.rstrip("."), names, "\n".join(body))


def make_handler(pond, port, editing=None, token=""):
    allowed = {"127.0.0.1:%d" % port, "localhost:%d" % port}
    page_path = os.path.join(HERE, "pond.html")

    class Handler(http.server.BaseHTTPRequestHandler):
        server_version = "swbfo-pond"

        def log_message(self, *a):
            pass

        def guard(self):
            # This machine's browser only, by its own name (blocks DNS-rebinding pages).
            if self.headers.get("Host") not in allowed:
                self.send_error(403)
                return False
            origin = self.headers.get("Origin")
            if origin and urllib.parse.urlsplit(origin).netloc not in allowed:
                self.send_error(403)
                return False
            return True

        def reply(self, body, ctype, gz=None, status=200):
            use_gz = gz is not None and "gzip" in (self.headers.get("Accept-Encoding") or "")
            self.send_response(status)
            self.send_header("Content-Type", ctype)
            if use_gz:
                self.send_header("Content-Encoding", "gzip")
                body = gz
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-store")
            self.send_header("X-Content-Type-Options", "nosniff")
            self.send_header("Referrer-Policy", "no-referrer")
            self.send_header("Content-Security-Policy", "default-src 'none'; script-src 'unsafe-inline'; "
                             "style-src 'unsafe-inline'; connect-src 'self'; img-src data:; frame-ancestors 'none'")
            self.end_headers()
            self.wfile.write(body)

        def json_reply(self, obj, status=200):
            self.reply(json.dumps(obj).encode("utf-8"), "application/json", status=status)

        def do_POST(self):
            if not self.guard():
                return
            if editing is None or self.headers.get("X-Pond-Token") != token or \
                    not (self.headers.get("Content-Type") or "").startswith("application/json"):
                self.send_error(403)
                return
            try:
                n = int(self.headers.get("Content-Length") or 0)
                body = json.loads(self.rfile.read(n) or b"{}") if n < 2_000_000 else None
                if not isinstance(body, dict):
                    raise Refused("bad request")
                path = urllib.parse.urlsplit(self.path).path
                if path == "/api/edit":
                    self.json_reply(editing.edit(body))
                elif path == "/api/discard":
                    self.json_reply(editing.discard(body.get("f") or None))
                elif path == "/api/commit":
                    self.json_reply(editing.commit(str(body.get("message") or "")))
                else:
                    self.send_error(404)
            except Refused as e:
                self.json_reply({"refused": str(e)}, 409)
            except Exception as e:  # say what broke, not a dropped connection
                self.json_reply({"refused": "the pond failed: %s: %s" % (type(e).__name__, e)}, 500)

        def do_GET(self):
            if not self.guard():
                return
            url = urllib.parse.urlsplit(self.path)
            q = urllib.parse.parse_qs(url.query)
            if url.path.startswith("/api/"):
                try:
                    if editing is None:
                        raise Refused("this pond doesn't edit")
                    if url.path == "/api/drafts":
                        self.json_reply(editing.state())
                    elif url.path == "/api/block":
                        self.json_reply(editing.block(q.get("f", [""])[0], q.get("l", ["0"])[0]))
                    else:
                        self.send_error(404)
                except Refused as e:
                    self.json_reply({"refused": str(e)}, 409)
                except Exception as e:
                    self.json_reply({"refused": "the pond failed: %s: %s" % (type(e).__name__, e)}, 500)
                return
            if url.path == "/":
                with open(page_path, "rb") as f:  # read each time: edits to the page show on reload
                    self.reply(f.read().replace(b"__POND_TOKEN__", token.encode()), "text/html; charset=utf-8")
            elif url.path == "/data.json":
                _, body, gz = pond.payload()
                self.reply(body, "application/json", gz)
            elif url.path == "/wait":
                try:
                    after = int(q.get("after", ["-1"])[0])
                except ValueError:
                    after = -1
                self.reply(json.dumps(pond.wait(after, 25)).encode(), "application/json")
            elif url.path == "/health":
                self.reply(b"swbfo-pond", "text/plain")
            else:
                self.send_error(404)

    return Handler


def already_running(port):
    try:
        with urllib.request.urlopen("http://127.0.0.1:%d/health" % port, timeout=3) as r:
            return r.read() == b"swbfo-pond"
    except Exception:
        return False


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--port", type=int, default=8650)
    ap.add_argument("--every", type=float, default=2.0, help="seconds between looks for changed files")
    ap.add_argument("--no-open", action="store_true")
    ap.add_argument("--dump", metavar="FILE", help="write the data as JSON and exit")
    ap.add_argument("--stats-exe", metavar="EXE", help="swbfo_wiki_export for weapon stats (default: build/msvc's, if built)")
    ap.add_argument("--exe", metavar="EXE", help="swbfo_roster for checking drafts (default: the newest built)")
    args = ap.parse_args()
    url = "http://127.0.0.1:%d/" % args.port

    pond = Pond()
    pond.stats_exe = args.stats_exe
    if args.dump:
        pond.scan()
        foes = pond.foes_thread
        if foes:
            foes.join()
        with open(args.dump, "wb") as f:
            f.write(pond.payload()[1])
        print("wrote %s: %d records from %d files" % (args.dump, sum(len(f["records"]) for f in pond.files.values()), len(pond.files)))
        return
    try:
        httpd = http.server.ThreadingHTTPServer(("127.0.0.1", args.port), None)
    except OSError:
        if already_running(args.port):
            print("The Data Pond is already running: opening %s" % url)
            if not args.no_open:
                webbrowser.open(url)
            return
        raise
    t = time.time()
    pond.scan()
    print("Data Pond live at %s  (Ctrl+C or close this window to stop)" % url)
    print("  %d records from %d files in %.1fs; watching for changes every %gs"
          % (sum(len(f["records"]) for f in pond.files.values()), len(pond.files), time.time() - t, args.every), flush=True)
    exe = find_exe(args.exe)
    editing = Editing(pond, exe)
    print("  drafts in %s; checked with %s" % (STATE, exe or "nothing (build swbfo_roster)"), flush=True)
    httpd.daemon_threads = True
    httpd.RequestHandlerClass = make_handler(pond, args.port, editing, secrets.token_urlsafe(24))
    threading.Thread(target=pond.watch, args=(max(0.5, args.every),), daemon=True).start()
    if not args.no_open:
        webbrowser.open(url)
    try:
        httpd.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    sys.exit(main())
