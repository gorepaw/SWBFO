"""Roster Editor: edit the bots each side drafts into battles, and commit the change.

  python -I tools/roster/roster.py [--port 8660] [--no-open] [--exe <swbfo_roster.exe>]

Serves http://127.0.0.1:<port>/ to this machine only. It edits
game/items/bot_roster.ini (core/include/swbfo/core/bot_roster.h): each side's
named loadouts (weapons, shield and armor at their grades, and a look: a
bodysuit, or items shown in place of what's worn), and every bot of every
side, written out: its name, its body (as a player's in the character
creator) and its five loadouts, each one of the named loadouts with what
it has of its own, or its own alone. Every edit is kept as a draft (in %LOCALAPPDATA%\\swbfo_roster,
outside the repository) and checked through the game's own code
(swbfo_roster, server/roster_tool.cpp), which also says what each loadout
shows (its worn models).

Its Civilians tab edits each planet's townspeople's looks (tools/roster/
civilians.py): which Galaxies model each [npc] and [crowd] of the hub files
wears, and colours fixed for a look on a planet (game/hubs/people_looks.ini).
Those are drafts of their files, committed on their own (tools/pond/inidraft.py).

Commit writes one commit on main holding only the roster file, built from HEAD
in a temporary index (commit-tree, then update-ref against the HEAD it was
built on: a peer's commit landing meanwhile makes it try again on the new HEAD,
never reverting anything). It's authored by the repository's git user, with a
message describing the change. It isn't pushed: the release loop pushes and
releases main's commits with the rest (docs/DISTRIBUTION.md), and the server
and game carry the roster they're built with.
"""
import argparse
import hashlib
import http.server
import json
import os
import secrets
import subprocess
import sys
import tempfile
import threading
import time
import urllib.parse
import urllib.request
import webbrowser

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
GAME = os.path.join(ROOT, "game")
REL = "game/items/bot_roster.ini"
PATH = os.path.join(ROOT, *REL.split("/"))
STATE = os.environ.get("SWBFO_ROSTER_STATE") or os.path.join(os.environ.get("LOCALAPPDATA") or os.path.expanduser("~"),
                                                         "swbfo_roster")
DRAFT = os.path.join(STATE, "draft.json")
THUMBS = os.path.join(STATE, "thumbs")
BRANCH = "refs/heads/main"
EXE_CANDIDATES = [
    os.path.join(ROOT, "build", "msvc", "server", "Release", "swbfo_roster.exe"),
    r"E:\swbfo_build\roster_build\server\Release\swbfo_roster.exe",
    r"E:\swbfo_build\release_wt\server\Release\swbfo_roster.exe",
]
SPECIES_DIR = os.path.join(GAME, "imported_assets", "species")

sys.path.insert(0, HERE)
import civilians  # noqa: E402
import describe as describing  # noqa: E402
import rosterfile  # noqa: E402
import species  # noqa: E402


# Something the editor won't do, said to the user as it is (the Civilians tab's too).
Refused = civilians.Refused


# ------------------------------------------------------------------ git

def git(*args, data=None, env=None, check=True):
    r = subprocess.run(["git", "-C", ROOT, *args], input=data, capture_output=True, env=env)
    if check and r.returncode != 0:
        raise Refused("git %s failed: %s" % (args[0], r.stderr.decode(errors="replace").strip()))
    return r.stdout.decode(errors="replace").strip()


def git_bytes(*args):
    r = subprocess.run(["git", "-C", ROOT, *args], capture_output=True)
    if r.returncode != 0:
        raise Refused("git %s failed: %s" % (args[0], r.stderr.decode(errors="replace").strip()))
    return r.stdout


def lf(b):
    return b.replace(b"\r\n", b"\n")


def head_roster():
    """(HEAD sha, the roster's blob sha there, its text)."""
    head = git("rev-parse", "HEAD")
    blob = git("rev-parse", "%s:%s" % (head, REL))
    text = lf(git_bytes("show", "%s:%s" % (head, REL))).decode("utf-8")
    return head, blob, text


def commit_roster(text, message, expect_blob, force=False):
    """One commit on main: HEAD with the roster as `text`. Returns its sha."""
    branch = git("symbolic-ref", "-q", "HEAD", check=False)
    if branch != BRANCH:
        raise Refused("the checkout is on %s, not main: switch back to main to commit" % (branch or "a detached HEAD"))
    data = text.encode("utf-8")
    for attempt in range(5):
        base, head_blob, head_text = head_roster()
        if head_blob != expect_blob and not force:
            raise Refused("CHANGED: the roster was committed by someone else since your draft began. "
                          "Commit anyway to replace their version with yours, or discard your draft to start from theirs.")
        try:
            with open(PATH, "rb") as f:
                tree_file = lf(f.read()).decode("utf-8", errors="replace")
        except FileNotFoundError:
            tree_file = head_text
        if tree_file != head_text and tree_file != text:
            raise Refused("%s has uncommitted edits made outside the editor: commit or undo them first "
                          "(git diff -- %s)" % (REL, REL))
        blob = git("hash-object", "-w", "--stdin", "--path", REL, data=data)
        if blob == head_blob:
            raise Refused("nothing to commit: the draft is the roster as committed")
        with tempfile.TemporaryDirectory() as tmp:
            env = dict(os.environ, GIT_INDEX_FILE=os.path.join(tmp, "index"))
            git("read-tree", base, env=env)
            git("update-index", "--add", "--cacheinfo", "100644,%s,%s" % (blob, REL), env=env)
            tree = git("write-tree", env=env)
        commit = git("commit-tree", tree, "-p", base, "-F", "-", data=message.encode("utf-8"))
        moved = subprocess.run(["git", "-C", ROOT, "update-ref", BRANCH, commit, base], capture_output=True)
        if moved.returncode != 0:
            time.sleep(0.5)  # (a peer's commit landed between: build again on it)
            continue
        with open(PATH, "wb") as f:
            f.write(data)
        # The shared index: this one path, to match the new HEAD (a peer may
        # hold the index lock a moment).
        for _ in range(10):
            if subprocess.run(["git", "-C", ROOT, "reset", "-q", "HEAD", "--", REL], capture_output=True).returncode == 0:
                break
            time.sleep(0.3)
        return commit
    raise Refused("main kept moving while committing: try again")


def history(limit=60):
    out = git("log", "-n", str(limit), "--format=%H%x1f%an%x1f%aI%x1f%s", "--", REL)
    rows = []
    for line in out.splitlines():
        sha, author, when, subject = (line.split("\x1f") + ["", "", "", ""])[:4]
        rows.append({"sha": sha, "author": author, "when": when, "subject": subject})
    unpushed = set(git("rev-list", "origin/main..HEAD", "--", REL, check=False).split())
    for r in rows:
        r["unpushed"] = r["sha"] in unpushed
    return rows


# ------------------------------------------------------------------ the C++ side

def find_exe(override=None):
    if override:
        return override if os.path.isfile(override) else None
    found = [p for p in EXE_CANDIDATES if os.path.isfile(p)]
    return max(found, key=os.path.getmtime) if found else None


class Checker:
    """swbfo_roster: the game's reader, check and generator, run on a text."""

    def __init__(self, exe):
        self.exe = exe
        self.cache = {}
        self.lock = threading.Lock()

    def dump(self, text):
        # (keyed to the exe's build too: a rebuilt checker reads the game afresh)
        stamp = os.path.getmtime(self.exe) if self.exe and os.path.isfile(self.exe) else 0
        key = hashlib.sha1(text.encode("utf-8")).hexdigest() + ":%r" % stamp
        with self.lock:
            if key in self.cache:
                return self.cache[key]
        if not self.exe:
            return {"error": "swbfo_roster isn't built: cmake --build build\\msvc --config Release --target swbfo_roster"}
        os.makedirs(STATE, exist_ok=True)
        fd, path = tempfile.mkstemp(suffix=".ini", dir=STATE)
        try:
            with os.fdopen(fd, "wb") as f:
                f.write(text.encode("utf-8"))
            r = subprocess.run([self.exe, "dump", path, "--game", GAME], capture_output=True, timeout=60)
            try:
                out = json.loads(r.stdout.decode("utf-8", errors="replace") or "{}")
            except ValueError:
                out = {"error": "swbfo_roster said: " + (r.stderr or r.stdout).decode(errors="replace")[:400]}
        finally:
            os.remove(path)
        if "error" in out:
            out["error"] = out["error"].replace(path, "the draft")
        with self.lock:
            if len(self.cache) > 40:
                self.cache.clear()
            self.cache[key] = out
        return out


# ------------------------------------------------------------------ drafts

def read_draft():
    try:
        with open(DRAFT, encoding="utf-8") as f:
            return json.load(f)
    except (FileNotFoundError, ValueError):
        return None


def write_draft(d):
    os.makedirs(STATE, exist_ok=True)
    tmp = DRAFT + ".tmp"
    with open(tmp, "w", encoding="utf-8") as f:
        json.dump(d, f)
    os.replace(tmp, DRAFT)


def clean(model):
    """Refuses a model whose text would break out of its line (a newline in a
    value), so a draft can only ever write the keys the model has."""
    def walk(x, where):
        if isinstance(x, str):
            if "\n" in x or "\r" in x:
                raise Refused("%s has a line break in it" % where)
        elif isinstance(x, list):
            for i, v in enumerate(x):
                walk(v, where)
        elif isinstance(x, dict):
            for k, v in x.items():
                walk(v, "%s.%s" % (where, k))
        elif x is not None and not isinstance(x, (int, float, bool)):
            raise Refused("%s isn't text" % where)
    walk(model, "roster")
    for c in (model.get("header") or []):
        if not c.lstrip().startswith((";", "#")):
            raise Refused("a note line has to start with ;")
    return model


# ------------------------------------------------------------------ the server

class Editor:
    def __init__(self, exe):
        self.checker = Checker(exe)
        self.lock = threading.Lock()
        self.civ = civilians.Civilians(STATE, exe, pictures)
        self.civ_lock = threading.Lock()
        self._committed = (None, None)  # (blob, model)
        self._catalog = None

    def committed(self, blob, text):
        if self._committed[0] != blob:
            self._committed = (blob, rosterfile.parse(text, self.slot_of))
        return self._committed[1]

    def slot_of(self, item_id):
        """An item's worn slot, from the catalog (for reading the roster's old
        form, which wrote armor as a list)."""
        return ((self.catalog().get("items") or {}).get("wearables", {}).get(item_id) or {}).get("slot")

    def item_namer(self, dump):
        items = (dump or {}).get("items") or {}

        def name(i):
            for kind in ("weapons", "suits", "shields", "wearables"):
                if i in items.get(kind, {}):
                    return items[kind][i]["name"]
            return i or "none"
        return name

    def catalog(self):
        """What the page picks from: the catalog's items, species, grades,
        each body's choices, and the name styles (tools/roster/names.json)."""
        # (a catalog the checker couldn't read isn't kept: the next ask tries
        # again, so rebuilding swbfo_roster fixes it without a restart)
        if self._catalog is None or self._catalog.get("error"):
            dump = self.checker.dump("")  # an empty roster: the catalog without any bots
            try:
                with open(os.path.join(HERE, "names.json"), encoding="utf-8") as f:
                    names = json.load(f)
            except (OSError, ValueError):
                names = {}
            self._catalog = {"items": dump.get("items") or {}, "species": dump.get("species") or [],
                             "grades": dump.get("grades") or rosterfile.GRADES, "marks": dump.get("marks") or [],
                             "bodies": species.all_options(SPECIES_DIR), "names": names,
                             "error": dump.get("error")}
        return self._catalog

    def draft(self):
        """The draft, its model in today's shape (one saved by an older editor
        isn't)."""
        d = read_draft()
        if d and isinstance(d.get("model"), dict):
            rosterfile.upgrade(d["model"], self.slot_of)
        return d

    def state(self, with_model=True):
        head, blob, text = head_roster()
        committed = self.committed(blob, text)
        draft = self.draft()
        out = {"head": head, "blob": blob, "exe": self.checker.exe, "is_draft": bool(draft)}
        if draft:
            model = draft["model"]
            dtext = rosterfile.serialize(model)
            dump = self.checker.dump(dtext)
            changes, changed, changed_kits = describing.describe(committed, model, self.item_namer(dump))
            out.update(draft_base=draft.get("base_blob"), stale=draft.get("base_blob") != blob, same=dtext == text,
                       changes=changes, changed=changed, changed_kits=changed_kits)
        else:
            model = committed
            # (as written today: a commit from before named loadouts, read
            # through the old keys, checks as the game would read it now)
            dump = self.checker.dump(rosterfile.serialize(model))
            out.update(stale=False, same=True, changes=[], changed={}, changed_kits={})
        out.update(problems=dump.get("problems") or [], error=dump.get("error"), worn=dump.get("worn") or {})
        pics, kit_pics, jobs = pictures.plan(model, dump)
        pictures.request(jobs)
        out.update(pics=pics, kit_pics=kit_pics, missing=sorted(jobs), pictures_why=pictures.why)
        if with_model:
            out["model"] = model
        return out

    def save(self, model, base_blob=None):
        rosterfile.upgrade(clean(model), self.slot_of)
        with self.lock:
            head, blob, text = head_roster()
            prior = read_draft()
            base = (prior or {}).get("base_blob") or base_blob or blob
            dtext = rosterfile.serialize(model)
            if dtext == text and base == blob:
                try:
                    os.remove(DRAFT)
                except FileNotFoundError:
                    pass
            else:
                write_draft({"base_blob": base, "model": model, "saved": time.time()})
        return self.state(with_model=False)

    def discard(self):
        with self.lock:
            try:
                os.remove(DRAFT)
            except FileNotFoundError:
                pass
        return self.state()

    def commit(self, message, force):
        with self.lock:
            draft = self.draft()
            if not draft:
                raise Refused("there's no draft to commit")
            text = rosterfile.serialize(draft["model"])
            dump = self.checker.dump(text)
            if dump.get("error"):
                raise Refused("the game can't read the draft: " + dump["error"])
            if dump.get("problems"):
                raise Refused("fix the draft's problems first (%d)" % len(dump["problems"]))
            if not message.strip():
                head, blob, committed = head_roster()
                changes = describing.describe(self.committed(blob, committed), draft["model"], self.item_namer(dump))[0]
                message = describing.commit_message(changes)
            sha = commit_roster(text, message.strip() + "\n", draft.get("base_blob"), force)
            os.remove(DRAFT)
        st = self.state()
        st["committed_sha"] = sha
        return st

    def version(self, sha):
        if not all(c in "0123456789abcdef" for c in sha) or not 7 <= len(sha) <= 40:
            raise Refused("not a commit")
        return rosterfile.parse(lf(git_bytes("show", "%s:%s" % (sha, REL))).decode("utf-8"), self.slot_of)


def make_handler(editor, port, token):
    allowed = {"127.0.0.1:%d" % port, "localhost:%d" % port}
    page_path = os.path.join(HERE, "roster.html")

    class Handler(http.server.BaseHTTPRequestHandler):
        server_version = "swbfo-roster"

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

        def reply(self, body, ctype, status=200, cache="no-store"):
            self.send_response(status)
            self.send_header("Content-Type", ctype)
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", cache)
            self.send_header("X-Content-Type-Options", "nosniff")
            self.send_header("Referrer-Policy", "no-referrer")
            self.send_header("Content-Security-Policy", "default-src 'none'; script-src 'unsafe-inline'; "
                             "style-src 'unsafe-inline'; connect-src 'self'; img-src 'self' data:; frame-ancestors 'none'")
            self.end_headers()
            self.wfile.write(body)

        def json_reply(self, obj, status=200):
            self.reply(json.dumps(obj).encode("utf-8"), "application/json", status)

        def do_GET(self):
            if not self.guard():
                return
            url = urllib.parse.urlsplit(self.path)
            q = urllib.parse.parse_qs(url.query)
            try:
                if url.path == "/":
                    with open(page_path, "rb") as f:  # read each time: edits to the page show on reload
                        self.reply(f.read().replace(b"__ROSTER_TOKEN__", token.encode()), "text/html; charset=utf-8")
                elif url.path == "/api/state":
                    self.json_reply(editor.state())
                elif url.path == "/api/catalog":
                    self.json_reply(editor.catalog())
                elif url.path == "/api/history":
                    self.json_reply(history())
                elif url.path == "/api/pictures":
                    keys = [k for k in q.get("keys", [""])[0].split(",") if k]
                    self.json_reply({"missing": [k for k in keys if not Pictures.ready(k)], "why": pictures.why})
                elif url.path.startswith("/api/civ"):
                    planet = q.get("planet", [""])[0]
                    with editor.civ_lock:
                        editor.civ.fresh()
                        if url.path == "/api/civ":
                            self.json_reply(editor.civ.state(planet))
                        elif url.path == "/api/civ/catalog":
                            self.json_reply(editor.civ.catalog())
                        elif url.path == "/api/civ/model":
                            self.json_reply(editor.civ.model(planet, q.get("t", [""])[0]))
                        elif url.path == "/api/civ/preview":
                            self.json_reply(editor.civ.preview(planet, q.get("t", [""])[0]))
                        else:
                            self.send_error(404)
                elif url.path == "/api/version":
                    self.json_reply({"model": editor.version(q.get("sha", [""])[0])})
                elif url.path.startswith("/thumb/") and url.path.endswith(".png"):
                    name = url.path[len("/thumb/"):-4]
                    p = os.path.join(THUMBS, name + ".png")
                    if not name.replace("_", "").isalnum() or not os.path.isfile(p):
                        self.send_error(404)
                        return
                    with open(p, "rb") as f:
                        self.reply(f.read(), "image/png", cache="max-age=3600")
                elif url.path == "/health":
                    self.reply(b"swbfo-roster", "text/plain")
                else:
                    self.send_error(404)
            except Refused as e:
                self.json_reply({"refused": str(e)}, 409)
            except Exception as e:  # say what broke, not a dropped connection
                self.json_reply({"refused": "the editor failed: %s: %s" % (type(e).__name__, e)}, 500)

        def do_POST(self):
            if not self.guard():
                return
            if self.headers.get("X-Roster-Token") != token or \
                    not (self.headers.get("Content-Type") or "").startswith("application/json"):
                self.send_error(403)
                return
            try:
                n = int(self.headers.get("Content-Length") or 0)
                body = json.loads(self.rfile.read(n) or b"{}") if n < 8_000_000 else None
                if not isinstance(body, dict):
                    raise Refused("bad request")
                path = urllib.parse.urlsplit(self.path).path
                if path == "/api/draft":
                    self.json_reply(editor.save(body.get("model") or {}, body.get("base_blob")))
                elif path == "/api/discard":
                    self.json_reply(editor.discard())
                elif path == "/api/commit":
                    self.json_reply(editor.commit(str(body.get("message") or ""), bool(body.get("force"))))
                elif path.startswith("/api/civ/"):
                    with editor.civ_lock:
                        editor.civ.fresh()
                        if path == "/api/civ/edit":
                            self.json_reply(editor.civ.edit(body))
                        elif path == "/api/civ/discard":
                            self.json_reply(editor.civ.discard(body.get("planet")))
                        elif path == "/api/civ/commit":
                            self.json_reply(editor.civ.commit(str(body.get("message") or ""), body.get("planet")))
                        else:
                            self.send_error(404)
                else:
                    self.send_error(404)
            except Refused as e:
                self.json_reply({"refused": str(e)}, 409)
            except rosterfile.RosterFileError as e:
                self.json_reply({"refused": "the roster file: %s" % e}, 409)
            except Exception as e:
                self.json_reply({"refused": "the editor failed: %s: %s" % (type(e).__name__, e)}, 500)

    return Handler


# ------------------------------------------------------------------ thumbnails

class Pictures:
    """Each loadout's picture, as a battle shows it: its bodysuit, or its body
    in what it wears. Drawn by a Godot worker (game/tools/roster_thumbs.gd,
    its window off the screen) from job files in %LOCALAPPDATA%\\swbfo_roster\\
    render_jobs into thumbs: made from Battlefront II's and Galaxies' models, so
    never in the repository. A picture's name is its look's (a suit's id, else
    a hash of the body and what's worn), so each look is drawn once."""
    # (SWBFO_GODOT: another Godot, or "none" for no pictures, as the tests run it.)
    GODOT = os.environ.get("SWBFO_GODOT") or r"E:\godot\godot-4.7.2\bin\godot.windows.editor.double.x86_64.exe"
    JOBS = os.path.join(STATE, "render_jobs")

    def __init__(self):
        self.running = None
        self.lock = threading.Lock()
        self.why = None  # why nothing is drawn, if it can't be

    @staticmethod
    def key(suit, bot, worn, appearance):
        if suit:
            return suit
        h = hashlib.sha1("|".join([bot.get("species") or "human", bot.get("gender") or "male", appearance or "",
                                   worn or ""]).encode("utf-8")).hexdigest()[:20]
        return "look_" + h

    @staticmethod
    def ready(key):
        return os.path.isfile(os.path.join(THUMBS, key + ".png"))

    def plan(self, model, dump):
        """{bot name: [each loadout's picture]}, {faction: {named loadout: its
        picture (on a human man)}}, and the jobs for those not drawn."""
        worn, looks = dump.get("worn") or {}, dump.get("appearance") or {}
        pics, kit_pics, jobs = {}, {}, {}
        for side in model.get("sides") or []:
            for b in side.get("bots") or []:
                ws = worn.get(b.get("name")) or []
                row = []
                for i, lo in enumerate(b.get("loadouts") or []):
                    w = ws[i] if i < len(ws) else ""
                    if not w:
                        row.append("")
                        continue
                    suit_id = rosterfile.resolved(side, lo)[0]["suit"]["id"]
                    k = self.key(suit_id, b, w, looks.get(b.get("name"), ""))
                    row.append(k)
                    if k not in jobs and not self.ready(k):
                        suit = bool(suit_id)
                        jobs[k] = {"species": "human" if suit else (b.get("species") or "human"),
                                   "gender": "male" if suit else (b.get("gender") or "male"),
                                   "appearance": "" if suit else looks.get(b.get("name"), ""), "worn": w}
                pics[b.get("name")] = row
            kit_worn = (dump.get("kit_worn") or {}).get(side.get("faction")) or {}
            row = kit_pics.setdefault(side.get("faction"), {})
            for k in side.get("kits") or []:
                w = kit_worn.get(k.get("name")) or ""
                if not w:
                    continue
                suit_id = rosterfile.resolve(k, None)["suit"]["id"]
                key = self.key(suit_id, {}, w, "")
                row[k.get("name")] = key
                if key not in jobs and not self.ready(key):
                    jobs[key] = {"species": "human", "gender": "male", "appearance": "", "worn": w}
        return pics, kit_pics, jobs

    def request(self, jobs):
        """Queues what isn't drawn and starts the worker if it's needed."""
        if not jobs:
            return
        with self.lock:
            os.makedirs(self.JOBS, exist_ok=True)
            os.makedirs(THUMBS, exist_ok=True)
            for k, job in jobs.items():
                path = os.path.join(self.JOBS, k + ".json")
                if self.ready(k) or os.path.exists(path):
                    continue
                tmp = path + ".part"
                with open(tmp, "w", encoding="utf-8") as f:
                    json.dump(job, f)
                os.replace(tmp, path)
            if self.running and self.running.poll() is None:
                return
            if not os.path.isfile(self.GODOT):
                self.why = "Godot isn't at " + self.GODOT + ", so there are no pictures"
                return
            log = open(os.path.join(STATE, "pictures.log"), "ab")
            flags = getattr(subprocess, "CREATE_NO_WINDOW", 0)
            self.running = subprocess.Popen(
                [self.GODOT, "--path", GAME, "--position", "-6000,-6000", "--resolution", "368x528",
                 "--script", "res://tools/roster_thumbs.gd", "--", self.JOBS, THUMBS],
                stdout=log, stderr=subprocess.STDOUT, cwd=GAME, creationflags=flags)
            self.why = None


pictures = Pictures()


def already_running(port):
    try:
        with urllib.request.urlopen("http://127.0.0.1:%d/health" % port, timeout=3) as r:
            return r.read() == b"swbfo-roster"
    except Exception:
        return False


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--port", type=int, default=8660)
    ap.add_argument("--no-open", action="store_true")
    ap.add_argument("--exe", help="swbfo_roster.exe (default: the newest built)")
    args = ap.parse_args()
    url = "http://127.0.0.1:%d/" % args.port
    try:
        httpd = http.server.ThreadingHTTPServer(("127.0.0.1", args.port), None)
    except OSError:
        if already_running(args.port):
            print("The Roster Editor is already running: opening %s" % url)
            if not args.no_open:
                webbrowser.open(url)
            return
        raise
    exe = find_exe(args.exe)
    editor = Editor(exe)
    token = secrets.token_urlsafe(24)
    print("Roster Editor live at %s  (Ctrl+C or close this window to stop)" % url)
    print("  checking with %s" % (exe or "nothing: build swbfo_roster (cmake --build build\\msvc --config Release "
                                         "--target swbfo_roster)"), flush=True)
    httpd.daemon_threads = True
    httpd.RequestHandlerClass = make_handler(editor, args.port, token)
    if not args.no_open:
        webbrowser.open(url)
    try:
        httpd.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    sys.exit(main())
