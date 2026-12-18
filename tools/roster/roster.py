"""Roster Editor: edit the bots each side drafts into battles, and commit the change.

  python -I tools/roster/roster.py [--port 8660] [--no-open] [--exe <swbfo_roster.exe>]

Serves http://127.0.0.1:<port>/ to this machine only. It edits
game/items/bot_roster.ini (core/include/swbfo/core/bot_roster.h): each side's
kits, looks, name styles, armor and shields, the rates they're drawn by, and
hand-made bots. Every edit is kept as a draft (in %LOCALAPPDATA%\\swbfo_roster,
outside the repository) and checked and previewed through the game's own code
(swbfo_roster, server/roster_tool.cpp): the pool of bots each side would have.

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
FACTION_NAMES = {"rebellion": "the Rebellion", "empire": "the Empire", "republic": "the Republic",
                 "separatists": "the Separatists"}

sys.path.insert(0, HERE)
import rosterfile  # noqa: E402


class Refused(Exception):
    """Something the editor won't do, said to the user as it is."""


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
        key = hashlib.sha1(text.encode("utf-8")).hexdigest()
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


# ------------------------------------------------------------------ describing a change

def _by(items, key):
    return {i.get(key): i for i in items}


def _list(xs):
    xs = [x for x in xs if x]
    return xs[0] if len(xs) == 1 else ", ".join(xs[:-1]) + " and " + xs[-1] if xs else ""


def describe(old, new, old_dump, new_dump):
    """The changes from `old` to `new`, each a clause in plain words ("the
    Empire's look Scout Trooper Armor weighs 24 (was 12), 52 of its 250 bots
    (was 30)"), for the page and the commit message."""
    items = (new_dump or {}).get("items") or (old_dump or {}).get("items") or {}

    def item(i):
        for kind in ("weapons", "suits", "shields"):
            if i in items.get(kind, {}):
                return items[kind][i]["name"]
        return i or "none"

    def counts(dump, faction):
        for s in (dump or {}).get("sides") or []:
            if s["faction"] == faction:
                return {l["suit"]: l["count"] for l in s["looks"]}
        return {}

    out = []
    orules = dict((k, v) for k, v in (old.get("rules") or {}).get("values") or [])
    for k, v in (new.get("rules") or {}).get("values") or []:
        if orules.get(k) != v:
            out.append("rule %s is %s (was %s)" % (k, v, orules.get(k, "unset")))
    for kind, label, field, changed in (("names", "name style", "patterns", "has new patterns"),
                                        ("lists", "name list", "words", None),
                                        ("armor", "armor set", "pieces", "has new pieces")):
        o, n = _by(old.get(kind) or [], "id"), _by(new.get(kind) or [], "id")
        for i in n:
            if i not in o:
                out.append("new %s %s" % (label, i))
            elif o[i].get(field) != n[i].get(field):
                if kind == "lists":
                    a, b = set(o[i]["words"]), set(n[i]["words"])
                    out.append("name list %s: %s" % (i, _list(["%d words added" % len(b - a) if b - a else "",
                                                               "%d taken out" % len(a - b) if a - b else ""]) or "reordered"))
                else:
                    out.append("%s %s %s" % (label, i, changed))
        out += ["%s %s is gone" % (label, i) for i in o if i not in n]
    os_, ns = _by(old.get("sides") or [], "faction"), _by(new.get("sides") or [], "faction")
    for f, s in ns.items():
        side = FACTION_NAMES.get(f, f)
        pos = side + ("'" if side.endswith("s") else "'s")  # (the Separatists')
        o = os_.get(f)
        if o is None:
            out.append("new side %s" % f)
            continue
        if o.get("bots") != s.get("bots"):
            out.append("%s generates %s bots (was %s)" % (side, s.get("bots"), o.get("bots")))
        for role in rosterfile.ROLES:
            a, b = (o.get("armor") or {}).get(role), (s.get("armor") or {}).get(role)
            if a != b:
                out.append("%s %ss wear %s armor (was %s)" % (pos, role, b, a))
            a, b = (o.get("shield") or {}).get(role), (s.get("shield") or {}).get(role)
            if a != b:
                out.append("%s %ss carry the %s (was the %s)" % (pos, role, item(b), item(a)))
        ok, nk = _by(o.get("kits") or [], "name"), _by(s.get("kits") or [], "name")
        # A kit renamed and nothing else: said once, and what names it follows.
        body = lambda k: {x: v for x, v in k.items() if x not in ("name", "comment")}  # noqa: E731
        renamed = {}
        for gone in [n for n in ok if n not in nk]:
            for name in [n for n in nk if n not in ok and n not in renamed.values()]:
                if body(ok[gone]) == body(nk[name]):
                    renamed[gone] = name
                    out.append("%s kit %s is called %s now" % (pos, gone, name))
                    break
        follows = lambda v: renamed.get(v, v)  # noqa: E731
        for name, k in nk.items():
            if name in renamed.values():
                continue
            if name not in ok:
                out.append("%s has a new kit, %s (%s)" % (side, name, _list([item(w) for w in k["weapons"]])))
                continue
            p = ok[name]
            bits = []
            if p["weapons"] != k["weapons"]:
                bits.append("carries %s" % _list([item(w) for w in k["weapons"]]))
            if p.get("weight") != k.get("weight"):
                bits.append("weighs %s (was %s)" % (k.get("weight"), p.get("weight")))
            if p.get("role") != k.get("role"):
                bits.append("is a %s's (was a %s's)" % (k.get("role"), p.get("role")))
            if p.get("shield") != k.get("shield"):
                bits.append("has its own %s" % item(k["shield"]) if k.get("shield") else "takes its role's shield")
            if p.get("only") != k.get("only"):
                bits.append("is only for %s" % _list([item(x) for x in k["only"]]) if k.get("only") else "is for any look")
            if bits:
                out.append("%s kit %s %s" % (pos, name, ", ".join(bits)))
        out += ["%s kit %s is gone" % (pos, n) for n in ok if n not in nk and n not in renamed]
        ol, nl = _by(o.get("looks") or [], "suit"), _by(s.get("looks") or [], "suit")
        oc, nc = counts(old_dump, f), counts(new_dump, f)
        for suit, l in nl.items():
            if suit not in ol:
                out.append("%s has a new look, %s (%s bots)" % (side, item(suit), nc.get(suit, "?")))
                continue
            p = ol[suit]
            bits = []
            if p.get("weight") != l.get("weight"):
                bits.append("weighs %s (was %s), %s of its %s bots (was %s)" % (
                    l.get("weight"), p.get("weight"), nc.get(suit, "?"), s.get("bots"), oc.get(suit, "?")))
            if follows(p.get("signature")) != l.get("signature"):
                bits.append("carries %s first" % l.get("signature"))
            if p.get("names") != l.get("names"):
                bits.append("is named in the %s style" % l.get("names"))
            if p.get("species") != l.get("species"):
                bits.append("is a %s" % (l.get("species") or "human"))
            if p.get("special") != l.get("special"):
                bits.append("is a special unit" if l.get("special") else "is no longer a special unit")
            if bits:
                out.append("%s look %s %s" % (pos, item(suit), ", ".join(bits)))
        out += ["%s look %s is gone" % (pos, item(x)) for x in ol if x not in nl]
        ob, nb = _by(o.get("bots_hand") or [], "name"), _by(s.get("bots_hand") or [], "name")
        for name, b in nb.items():
            kits = _list([lo.get("kit") or lo.get("name") for lo in b.get("loadouts") or []])
            if name not in ob:
                out.append("%s has a new hand-made bot, %s (%s%s; %s)" % (
                    side, name, item(b.get("look")), ", in every battle" if b.get("rotation") == "every_match" else "", kits))
                continue
            p = ob[name]
            bits = []
            if any(p.get(k) != b.get(k) for k in ("look", "species", "gender")):
                bits.append("looks different (%s)" % item(b.get("look")))
            if any(p.get(k) != b.get(k) for k in ("height", "muscle")):
                bits.append("is built differently")
            if p.get("gear_tier") != b.get("gear_tier"):
                bits.append("has gear graded %s (was %s)" % (b.get("gear_tier"), p.get("gear_tier")))
            if [dict(lo, kit=follows(lo.get("kit"))) for lo in p.get("loadouts") or []] != b.get("loadouts"):
                bits.append("carries %s" % kits)
            if p.get("rotation") != b.get("rotation"):
                bits.append("is in every battle" if b.get("rotation") == "every_match" else "is drafted at random")
            if bits:
                out.append("%s hand-made bot %s %s" % (pos, name, ", ".join(bits)))
        out += ["%s hand-made bot %s is gone" % (pos, n) for n in ob if n not in nb]
    if old.get("header") != new.get("header"):
        out.append("the file's notes changed")
    return out


def commit_message(changes):
    if not changes:
        return "Bot roster: no changes."
    return "Bot roster: " + "; ".join(changes) + "."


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

    def state(self):
        head, blob, text = head_roster()
        committed = rosterfile.parse(text)
        cdump = self.checker.dump(text)
        draft = read_draft()
        out = {"head": head, "blob": blob, "committed": committed, "committed_dump": cdump,
               "exe": self.checker.exe, "draft": None}
        if draft:
            dtext = rosterfile.serialize(draft["model"])
            ddump = self.checker.dump(dtext)
            out.update(draft=draft["model"], draft_base=draft.get("base_blob"), dump=ddump,
                       stale=draft.get("base_blob") != blob, changes=describe(committed, draft["model"], cdump, ddump),
                       same=dtext == text)
        else:
            out.update(dump=cdump, changes=[], same=True, stale=False)
        return out

    def save(self, model, base_blob=None):
        clean(model)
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
        return self.state()

    def discard(self):
        with self.lock:
            try:
                os.remove(DRAFT)
            except FileNotFoundError:
                pass
        return self.state()

    def commit(self, message, force):
        with self.lock:
            draft = read_draft()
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
                message = commit_message(describe(rosterfile.parse(committed), draft["model"],
                                                  self.checker.dump(committed), dump))
            sha = commit_roster(text, message.strip() + "\n", draft.get("base_blob"), force)
            os.remove(DRAFT)
        st = self.state()
        st["committed_sha"] = sha
        return st

    def version(self, sha):
        if not all(c in "0123456789abcdef" for c in sha) or not 7 <= len(sha) <= 40:
            raise Refused("not a commit")
        return rosterfile.parse(lf(git_bytes("show", "%s:%s" % (sha, REL))).decode("utf-8"))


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

        def reply(self, body, ctype, status=200):
            self.send_response(status)
            self.send_header("Content-Type", ctype)
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-store")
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
                elif url.path == "/api/history":
                    self.json_reply(history())
                elif url.path == "/api/version":
                    self.json_reply({"model": editor.version(q.get("sha", [""])[0])})
                elif url.path.startswith("/thumb/") and url.path.endswith(".png"):
                    name = url.path[len("/thumb/"):-4]
                    p = os.path.join(THUMBS, name + ".png")
                    if not name.replace("_", "").isalnum() or not os.path.isfile(p):
                        self.send_error(404)
                        return
                    with open(p, "rb") as f:
                        self.reply(f.read(), "image/png")
                elif url.path == "/health":
                    self.reply(b"swbfo-roster", "text/plain")
                else:
                    self.send_error(404)
            except Refused as e:
                self.json_reply({"refused": str(e)}, 409)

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
                elif path == "/api/thumbs":
                    self.json_reply(thumbs.start(body.get("suits") or {}))
                else:
                    self.send_error(404)
            except Refused as e:
                self.json_reply({"refused": str(e)}, 409)
            except rosterfile.RosterFileError as e:
                self.json_reply({"refused": "the roster file: %s" % e}, 409)

    return Handler


# ------------------------------------------------------------------ thumbnails

class Thumbs:
    """Bodysuit pictures, rendered by Godot (game/tools/suit_thumbs.gd) into
    %LOCALAPPDATA%\\swbfo_roster\\thumbs: made from Battlefront II's models, so
    never in the repository."""
    GODOT = r"E:\godot\godot-4.7.2\bin\godot.windows.editor.double.x86_64.exe"

    def __init__(self):
        self.running = None

    def start(self, suits):
        if self.running and self.running.poll() is None:
            return {"started": False, "why": "already rendering"}
        missing = {i: m for i, m in suits.items() if isinstance(m, str) and i.replace("_", "").isalnum()
                   and not os.path.isfile(os.path.join(THUMBS, i + ".png"))}
        if not missing:
            return {"started": False, "why": "every look has its picture"}
        if not os.path.isfile(self.GODOT):
            return {"started": False, "why": "Godot isn't at " + self.GODOT}
        os.makedirs(THUMBS, exist_ok=True)
        listing = os.path.join(STATE, "thumbs.txt")
        with open(listing, "w", encoding="utf-8") as f:
            for i, m in missing.items():
                f.write("%s\t%s\n" % (i, m))
        log = open(os.path.join(STATE, "thumbs.log"), "wb")
        self.running = subprocess.Popen([self.GODOT, "--path", GAME, "--script", "res://tools/suit_thumbs.gd", "--",
                                         listing, THUMBS], stdout=log, stderr=subprocess.STDOUT, cwd=GAME)
        return {"started": True, "count": len(missing)}


thumbs = Thumbs()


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
