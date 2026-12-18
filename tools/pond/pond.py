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
"""
import argparse
import gzip
import hashlib
import http.server
import json
import os
import re
import sys
import threading
import time
import urllib.parse
import urllib.request
import webbrowser

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import derive  # noqa: E402  (computed fields and field types, shared with the wiki)

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
GAME = os.path.join(ROOT, "game")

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
            "roster_kit": "roster_side", "roster_look": "roster_side", "roster_bot": "roster_side"}
# Same section name, different thing, told apart by where it lives.
RENAME = {("imported_assets/maps/", "post"): "command_post", ("hubs/news", "post"): "news_post",
          ("battlefields/", "post"): "battle_post", ("imported_assets/maps/", "vehicle_spawn"): "vehicle_spawn"}
# The bot roster (game/items/bot_roster.ini, edited with tools/roster) shares
# section names with other files ([look], [loadout], [armor]): all its own.
RENAME.update({("items/bot_roster", k): "roster_" + k
               for k in ("rules", "armor", "list", "names", "side", "kit", "look", "bot", "loadout")})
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
        elif r["k"] == "look":
            name = "Sky & light" + (": " + planet if planet else "")
        elif r["k"] == "roster_side":
            name = (first(r, "Faction") or "?").capitalize()
        elif r["k"] == "roster_look":
            name = first(r, "Suit") or name
        elif r["k"] == "roster_rules":
            name = "Bot roster rules"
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
        self.version = 0
        self.files = {}      # rel -> {mtime, size, label, doc, records, error}
        self.changes = []    # newest last
        self.cache = None
        self.planets = []
        self.stats = {}
        self.stats_exe = None

    def load_stats(self):
        """Weapon stats from swbfo_wiki_export (server/wiki_export.cpp), when a build has one."""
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
            self.stats = derive.load_stats(exe=exe, game=GAME)
        except Exception as e:  # a half-saved item file: keep the last stats
            print("weapon stats failed:", type(e).__name__, e, flush=True)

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
        seen = {}
        for rel, path, label in source_files():
            try:
                st = os.stat(path)
            except OSError:
                continue
            seen[rel] = (path, label, st.st_mtime, st.st_size)
        touched = [rel for rel, (p, l, m, s) in seen.items()
                   if rel not in self.files or (self.files[rel]["mtime"], self.files[rel]["size"]) != (m, s)]
        gone = [rel for rel in self.files if rel not in seen]
        if not touched and not gone:
            return None
        if "hubs/galaxy.ini" in touched or not self.planets:
            self.load_planets()
        if not self.files or any(rel.startswith(("items/", "imported_assets/items/")) for rel in touched):
            self.load_stats()
        event = {"t": time.time(), "files": [], "added": [], "removed": [], "changed": []}
        initial = not self.files
        for rel in touched:
            path, label, mtime, size = seen[rel]
            old = {r["key"]: sig(r) for r in self.files.get(rel, {}).get("records", [])}
            try:
                doc, recs = parse_file(rel, path)
                recs = finish(rel, label, doc, recs, self.planets)
                err = None
            except Exception as e:  # a half-saved file: keep going, say so
                doc, recs, err = "", [], "%s: %s" % (type(e).__name__, e)
            self.files[rel] = {"mtime": mtime, "size": size, "label": label, "doc": doc, "records": recs, "error": err}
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
                           "n": len(f["records"]), "error": f["error"]} for rel, f in self.files.items()}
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
                           "files": files, "records": records, "changes": changes, "schema": derived},
                          separators=(",", ":")).encode()
        return (version, body, gzip.compress(body, 6))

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


def make_handler(pond, port):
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

        def reply(self, body, ctype, gz=None):
            use_gz = gz is not None and "gzip" in (self.headers.get("Accept-Encoding") or "")
            self.send_response(200)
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

        def do_GET(self):
            if not self.guard():
                return
            url = urllib.parse.urlsplit(self.path)
            q = urllib.parse.parse_qs(url.query)
            if url.path == "/":
                with open(page_path, "rb") as f:  # read each time: edits to the page show on reload
                    self.reply(f.read(), "text/html; charset=utf-8")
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
    args = ap.parse_args()
    url = "http://127.0.0.1:%d/" % args.port

    pond = Pond()
    pond.stats_exe = args.stats_exe
    if args.dump:
        pond.scan()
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
    httpd.daemon_threads = True
    httpd.RequestHandlerClass = make_handler(pond, args.port)
    threading.Thread(target=pond.watch, args=(max(0.5, args.every),), daemon=True).start()
    if not args.no_open:
        webbrowser.open(url)
    try:
        httpd.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    sys.exit(main())
