"""Drafts of the game's data files, and the commit that lands them: shared by
the Data Pond (tools/pond) and the Roster Editor's civilians (tools/roster).

A draft is a file's text as edited, beside the text it was edited from (the
file at HEAD then). Commits (and peers' commits) landing on the file meanwhile
are taken in the way git merges: the draft's edits are merged onto the file's
new HEAD text (git merge-file), so only lines both changed refuse.

commit_files writes one commit on main holding only the drafted files, built
from HEAD in a temporary index (commit-tree, then update-ref against that HEAD:
a peer's commit landing meanwhile makes it build again on the new HEAD, never
reverting anything). The working tree takes the commit's changes merged in
too, so anyone's uncommitted edits to the same files stay, and the shared
index changes only where it held the old HEAD's copy. It's authored by the
repository's git user; nothing is pushed (the release loop pushes main).

The .ini section helpers read a file as the pond does (pond.parse_text): a
section's notes are the comment lines above it, its fields "Key = value"
lines (a line without "=" continues the field above it).
"""
import hashlib
import json
import os
import re
import subprocess
import tempfile
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
BRANCH = "refs/heads/main"


class Refused(Exception):
    """Something the editor won't do, said to the user as it is."""


# ------------------------------------------------------------------ git

def git(*args, data=None, env=None, check=True):
    r = subprocess.run(["git", "-C", ROOT, *args], input=data, capture_output=True, env=env)
    if check and r.returncode != 0:
        raise Refused("git %s failed: %s" % (args[0], r.stderr.decode(errors="replace").strip()))
    return r.stdout.decode(errors="replace").strip()


def git_bytes(*args, check=True):
    r = subprocess.run(["git", "-C", ROOT, *args], capture_output=True)
    if r.returncode != 0:
        if not check:
            return None
        raise Refused("git %s failed: %s" % (args[0], r.stderr.decode(errors="replace").strip()))
    return r.stdout


def lf(b):
    return b.replace(b"\r\n", b"\n")


def rev(text):
    """A text's short hash: what the page saw, so an edit made on an older copy is refused."""
    return hashlib.sha1(text.encode("utf-8")).hexdigest()[:16]


def head_sha():
    return git("rev-parse", "HEAD")


def head_file(rel, head=None):
    """(the file's blob sha at HEAD, its text with LF line ends); (None, None) if HEAD hasn't it."""
    head = head or head_sha()
    out = git_bytes("ls-tree", head, "--", rel)
    if not out.strip():
        return None, None
    blob = out.decode().split()[2]
    return blob, lf(git_bytes("cat-file", "blob", blob)).decode("utf-8", errors="replace")


def tracked(rels=None):
    """The repository's files at HEAD (game/... paths)."""
    out = git_bytes("ls-tree", "-r", "--name-only", "HEAD", "--", *(rels or ["game"]))
    return set(out.decode("utf-8", errors="replace").splitlines())


def merge3(ours, base, theirs):
    """(ours' changes from base merged onto theirs, conflicts): git merge-file."""
    if ours == base:
        return theirs, 0
    if theirs == base or theirs == ours:
        return ours, 0
    with tempfile.TemporaryDirectory() as tmp:
        paths = []
        for name, text in (("ours", ours), ("base", base), ("theirs", theirs)):
            p = os.path.join(tmp, name)
            with open(p, "wb") as f:
                f.write(text.encode("utf-8"))
            paths.append(p)
        r = subprocess.run(["git", "merge-file", "-p", "-q", *paths], capture_output=True)
        if r.returncode < 0 or r.returncode > 127:
            raise Refused("git merge-file failed: " + r.stderr.decode(errors="replace").strip())
        return r.stdout.decode("utf-8", errors="replace"), r.returncode


def history(paths, limit=60):
    out = git("log", "-n", str(limit), "--format=%H%x1f%an%x1f%aI%x1f%s", "--", *paths)
    rows = []
    for line in out.splitlines():
        sha, author, when, subject = (line.split("\x1f") + ["", "", "", ""])[:4]
        rows.append({"sha": sha, "author": author, "when": when, "subject": subject})
    unpushed = set(git("rev-list", "origin/main..HEAD", "--", *paths, check=False).split())
    for r in rows:
        r["unpushed"] = r["sha"] in unpushed
    return rows


# ------------------------------------------------------------------ drafts

class Drafts:
    """Drafted files, kept in one JSON file outside the repository:
    {rel: {"base_blob", "base": text edited from, "text": as edited}}."""

    def __init__(self, path):
        self.path = path
        self.lock = threading.RLock()

    def load(self):
        try:
            with open(self.path, encoding="utf-8") as f:
                d = json.load(f)
            return d if isinstance(d, dict) else {}
        except (FileNotFoundError, ValueError):
            return {}

    def save(self, d):
        os.makedirs(os.path.dirname(self.path), exist_ok=True)
        if not d:
            try:
                os.remove(self.path)
            except FileNotFoundError:
                pass
            return
        tmp = self.path + ".tmp"
        with open(tmp, "w", encoding="utf-8") as f:
            json.dump(d, f)
        os.replace(tmp, self.path)

    def text(self, rel):
        """The file as drafted, else at HEAD (None if neither has it)."""
        d = self.load().get(rel)
        return d["text"] if d else head_file(rel)[1]

    def put(self, rel, text):
        """The file's draft is `text` (none if that's the file at HEAD)."""
        with self.lock:
            d = self.load()
            blob, head_text = head_file(rel)
            if rel in d:
                d[rel]["text"] = text
                if text == d[rel]["base"] and d[rel].get("base_blob") == blob:
                    del d[rel]
            elif text != (head_text or ""):
                d[rel] = {"base_blob": blob, "base": head_text or "", "text": text, "new": head_text is None}
            self.save(d)

    def discard(self, rel=None):
        with self.lock:
            d = self.load()
            if rel is None:
                d = {}
            else:
                d.pop(rel, None)
            self.save(d)

    def rebase(self):
        """Merges each draft onto its file's current HEAD text, where a commit
        has landed on it since. {rel: conflicts} for those that can't be."""
        with self.lock:
            d = self.load()
            head = head_sha()
            stuck, changed = {}, False
            for rel, f in list(d.items()):
                blob, head_text = head_file(rel, head)
                if blob == f.get("base_blob"):
                    continue
                merged, conflicts = merge3(f["text"], f["base"], head_text or "")
                if conflicts:
                    stuck[rel] = conflicts
                    continue
                f.update(base_blob=blob, base=head_text or "", text=merged)
                if merged == f["base"]:
                    del d[rel]  # (the same edit was committed: nothing left)
                changed = True
            if changed:
                self.save(d)
            return stuck


def worktree_text(rel):
    p = os.path.join(ROOT, *rel.split("/"))
    try:
        with open(p, "rb") as f:
            raw = f.read()
    except FileNotFoundError:
        return None, False
    return lf(raw).decode("utf-8", errors="replace"), b"\r\n" in raw


def commit_files(drafts, message, refuse_untracked=True):
    """One commit on main with each drafted file's text (drafts: Drafts). Returns its sha."""
    branch = git("symbolic-ref", "-q", "HEAD", check=False)
    if branch != BRANCH:
        raise Refused("the checkout is on %s, not main: switch back to main to commit" % (branch or "a detached HEAD"))
    with drafts.lock:
        for attempt in range(5):
            stuck = drafts.rebase()
            if stuck:
                raise Refused("a commit since your draft changed the same lines in %s: discard that file's draft "
                              "and edit it again" % ", ".join(sorted(stuck)))
            d = drafts.load()
            if not d:
                raise Refused("nothing to commit: the drafts are the files as committed")
            base = head_sha()
            plan = []  # (rel, new text, old HEAD text, worktree text after, crlf)
            for rel, f in sorted(d.items()):
                blob, head_text = head_file(rel, base)
                if blob != f.get("base_blob"):
                    break  # (HEAD moved since the rebase: again)
                wt, crlf = worktree_text(rel)
                old = head_text or ""
                if wt is None and head_text is not None:
                    raise Refused("game file %s is deleted in the working tree: restore it first" % rel)
                if wt is None or wt == old:
                    after = f["text"]
                elif wt == f["text"]:
                    after = wt
                else:
                    after, conflicts = merge3(f["text"], old, wt)
                    if conflicts:
                        raise Refused("%s has uncommitted edits (someone else's) on the same lines as yours: "
                                      "wait for them to be committed, then try again (git diff -- %s)" % (rel, rel))
                plan.append((rel, f["text"], head_text, after, crlf))
            else:
                with tempfile.TemporaryDirectory() as tmp:
                    env = dict(os.environ, GIT_INDEX_FILE=os.path.join(tmp, "index"))
                    git("read-tree", base, env=env)
                    blobs = {}
                    for rel, text, _, _, _ in plan:
                        blobs[rel] = git("hash-object", "-w", "--stdin", "--path", rel, data=text.encode("utf-8"))
                        git("update-index", "--add", "--cacheinfo", "100644,%s,%s" % (blobs[rel], rel), env=env)
                    tree = git("write-tree", env=env)
                if tree == git("rev-parse", base + "^{tree}"):
                    raise Refused("nothing to commit: the drafts are the files as committed")
                commit = git("commit-tree", tree, "-p", base, "-F", "-", data=message.encode("utf-8"))
                moved = subprocess.run(["git", "-C", ROOT, "update-ref", BRANCH, commit, base], capture_output=True)
                if moved.returncode != 0:
                    time.sleep(0.5)  # (a peer's commit landed between: build again on it)
                    continue
                for rel, text, head_text, after, crlf in plan:
                    write_worktree(rel, after, crlf)
                    sync_index(rel, head_text, blobs[rel])
                drafts.discard()
                return commit
            time.sleep(0.3)
    raise Refused("main kept moving while committing: try again")


def write_worktree(rel, text, crlf):
    p = os.path.join(ROOT, *rel.split("/"))
    cur, _ = worktree_text(rel)
    if cur == text:
        return
    os.makedirs(os.path.dirname(p), exist_ok=True)
    data = text.replace("\n", "\r\n") if crlf else text
    tmp = p + ".swbfo-draft"
    with open(tmp, "wb") as f:
        f.write(data.encode("utf-8"))
    os.replace(tmp, p)


def sync_index(rel, old_text, new_blob):
    """The shared index's entry for `rel` becomes the commit's, only where it held
    the old HEAD's copy (or none, for a new file): a peer's staged change stays."""
    out = git("ls-files", "-s", "--", rel, check=False)
    staged = out.split()[1] if out else None
    old_blob = git("hash-object", "--stdin", "--path", rel, data=old_text.encode("utf-8")) if old_text is not None else None
    if staged is not None and staged != old_blob:
        return
    for _ in range(10):
        r = subprocess.run(["git", "-C", ROOT, "update-index", "--add", "--cacheinfo", "100644,%s,%s" % (new_blob, rel)],
                           capture_output=True)
        if r.returncode == 0:
            return
        time.sleep(0.3)  # (a peer holds the index lock a moment)


# ------------------------------------------------------------------ the game's check

class GameCheck:
    """The game's own loaders on the drafts (swbfo_roster check-game), on a copy
    of game/'s data files at HEAD (in the state folder, imported_assets joined
    in) with the drafts written over it. What it reports that HEAD alone doesn't
    is what the drafts broke. Runs in the background after each edit."""
    EXTS = (".ini", ".json", ".txt", ".csv", ".tsv", ".cfg")

    def __init__(self, exe, drafts, folder, game):
        self.exe = exe
        self.drafts = drafts
        self.dir = folder              # the copy: <folder>/game
        self.source_game = game        # the checkout's game/ (its imported_assets joined in)
        self.game = os.path.join(self.dir, "game")
        self.lock = threading.Lock()
        self.wake = threading.Event()
        self.result = None      # {"key", "ok", "problems", "secs", "at"}
        self.baseline = None    # (head, problems at HEAD)
        self.why = None if exe else ("swbfo_roster isn't built, so drafts aren't checked by the game's loaders "
                                     "(cmake --build build\\\\msvc --config Release --target swbfo_roster)")
        self.manifest = {}

    @staticmethod
    def key(d, head):
        return rev(head + json.dumps({k: v["text"] for k, v in sorted(d.items())}))

    def sync(self, head, d):
        """The copy: game/'s data files as at HEAD, then the drafts."""
        os.makedirs(self.game, exist_ok=True)
        link = os.path.join(self.game, "imported_assets")
        if not os.path.exists(link):
            # (a junction: never delete the copy whole, only the junction itself first: rmdir, no /s)
            subprocess.run(["cmd", "/c", "mklink", "/J", os.path.normpath(link), os.path.normpath(os.path.join(self.source_game, "imported_assets"))],
                           capture_output=True)
        listing = git_bytes("ls-tree", "-r", head, "--", "game").decode("utf-8", errors="replace")
        want = {}
        for line in listing.splitlines():
            meta, path = line.split("\t", 1)
            if path.endswith(self.EXTS) and not path.startswith("game/imported_assets/"):
                want[path] = meta.split()[2]
        fetch = [(p, b) for p, b in want.items() if self.manifest.get(p) != b]
        if fetch:
            r = subprocess.run(["git", "-C", ROOT, "cat-file", "--batch"], capture_output=True,
                               input="".join(b + "\n" for _, b in fetch).encode())
            out, at = r.stdout, 0
            for p, b in fetch:
                nl = out.index(b"\n", at)
                size = int(out[at:nl].split()[2])
                data = out[nl + 1:nl + 1 + size]
                at = nl + 1 + size + 1
                dest = os.path.join(self.dir, *p.split("/"))
                os.makedirs(os.path.dirname(dest), exist_ok=True)
                with open(dest, "wb") as f:
                    f.write(data)
                self.manifest[p] = b
        for rel, f in d.items():
            dest = os.path.join(self.dir, *rel.split("/"))
            os.makedirs(os.path.dirname(dest), exist_ok=True)
            with open(dest, "wb") as fh:
                fh.write(f["text"].encode("utf-8"))
            self.manifest[rel] = "draft"

    def run_check(self):
        r = subprocess.run([self.exe, "check-game", self.game], capture_output=True, timeout=600,
                           creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        lines = [x.strip() for x in r.stdout.decode("utf-8", errors="replace").splitlines() if x.strip()]
        if r.returncode == 2 and not lines:
            raise Refused("this swbfo_roster build predates check-game: rebuild it "
                          "(cmake --build build\\\\msvc --config Release --target swbfo_roster)")
        return lines

    def check(self):
        """Checks the drafts as they are now (if not checked already); the result."""
        with self.lock:
            head = head_sha()
            d = self.drafts.load()
            key = self.key(d, head)
            if self.result and self.result["key"] == key:
                return self.result
            if not self.exe:
                return {"key": key, "ok": None, "problems": [], "why": self.why}
            t = time.time()
            try:
                if not self.baseline or self.baseline[0] != head:
                    self.sync(head, {})
                    self.baseline = (head, self.run_check())
                self.sync(head, d)
                now = self.run_check()
                new = [x for x in now if x not in self.baseline[1]]
                self.result = {"key": key, "ok": not new, "problems": new, "secs": round(time.time() - t, 1),
                               "at": time.time(), "already": len(self.baseline[1])}
            except Refused as e:
                self.result = {"key": key, "ok": None, "problems": [], "why": str(e)}
            except Exception as e:
                self.result = {"key": key, "ok": None, "problems": [], "why": "the check failed: %s: %s" % (type(e).__name__, e)}
            return self.result

    def current(self):
        if not self.exe:
            return {"ok": None, "problems": [], "why": self.why}
        r = self.result
        if r and r["key"] == self.key(self.drafts.load(), head_sha()):
            return r
        return {"ok": None, "pending": True, "problems": [], "why": self.why}

    def loop(self):
        while True:
            self.wake.wait()
            time.sleep(1.0)  # (a run of edits: check once after)
            self.wake.clear()
            try:
                self.check()
            except Exception as e:  # keep checking later edits
                print("check failed:", e, flush=True)


# ------------------------------------------------------------------ .ini sections

SECTION = re.compile(r"^\[([^\]]+)\]\s*$")


def sections(text):
    """Each [section]: {"h": its name, "l": its line (from 1), "ns": the first line of
    the notes above it, "e": its last line, "f": [{"k", "v", "l", "e"}]}."""
    out, cur, note_start = [], None, None
    for n, raw in enumerate(text.split("\n"), 1):
        s = raw.strip()
        if not s:
            continue
        if s.startswith(";") or s.startswith("#"):
            if note_start is None:
                note_start = n
            continue
        m = SECTION.match(s)
        if m:
            cur = {"h": m.group(1).strip(), "l": n, "ns": note_start or n, "e": n, "f": []}
            out.append(cur)
            note_start = None
            continue
        if cur is None:
            continue
        if "=" in s:
            k, v = s.split("=", 1)
            cur["f"].append({"k": k.strip(), "v": v.strip(), "l": n, "e": n})
            cur["e"] = n
            note_start = None
        elif cur["f"]:
            cur["f"][-1]["v"] += " " + s
            cur["f"][-1]["e"] = n
            cur["e"] = n
            note_start = None
    # Comments before the first section are the file's own (its doc), not that section's.
    if out:
        out[0]["ns"] = out[0]["l"]
    return out


def section_at(text, line, header=None):
    for s in sections(text):
        if s["l"] == line:
            if header is not None and s["h"] != header:
                break
            return s
    raise Refused("that section isn't at line %d any more: the file changed (reload)" % line)


def clean_value(v, what="a value"):
    v = str(v)
    if "\n" in v or "\r" in v:
        raise Refused("%s can't hold a line break" % what)
    return v.strip()


def clean_key(k):
    k = str(k).strip()
    if not re.fullmatch(r"[A-Za-z_][\w.]*", k):
        raise Refused("a field's name is letters, digits and _ (not %r)" % k)
    return k


def _lines(text):
    return text.split("\n")


def set_field(text, line, i, key, value, header=None):
    s = section_at(text, line, header)
    if not 0 <= i < len(s["f"]):
        raise Refused("no such field")
    f = s["f"][i]
    key, value = clean_key(key), clean_value(value)
    L = _lines(text)
    old = L[f["l"] - 1]
    m = re.match(r"^(\s*)[^=]*?(\s*=\s*)", old)
    indent, sep = (m.group(1), m.group(2)) if m else ("", " = ")
    if not sep.strip() == "=":
        sep = " = "
    L[f["l"] - 1:f["e"]] = [indent + key + (sep if value else sep.rstrip()) + value]
    return "\n".join(L)


def add_field(text, line, key, value, after=None, header=None):
    """A new field, after field `after` (index), else at the section's end."""
    s = section_at(text, line, header)
    key, value = clean_key(key), clean_value(value)
    at = s["f"][after]["e"] if after is not None and 0 <= after < len(s["f"]) else s["e"]
    indent = ""
    if s["f"]:
        m = re.match(r"^(\s*)", _lines(text)[s["f"][0]["l"] - 1])
        indent = m.group(1)
    L = _lines(text)
    L[at:at] = [indent + key + " = " + value if value else indent + key + " ="]
    return "\n".join(L)


def delete_field(text, line, i, header=None):
    s = section_at(text, line, header)
    if not 0 <= i < len(s["f"]):
        raise Refused("no such field")
    f = s["f"][i]
    L = _lines(text)
    del L[f["l"] - 1:f["e"]]
    return "\n".join(L)


def block_span(text, line, through=None):
    """(first line, last line) of the section at `line` with its notes, and
    through the last of the sections after it that `through(header)` claims
    (a quest's steps)."""
    secs = sections(text)
    for j, s in enumerate(secs):
        if s["l"] == line:
            end = s["e"]
            k = j + 1
            while through and k < len(secs) and through(secs[k]["h"]):
                end = secs[k]["e"]
                k += 1
            return s["ns"], end
    raise Refused("that section isn't at line %d any more: the file changed (reload)" % line)


def replace_block(text, start, end, new_text):
    """Lines start..end (from 1) become new_text (nothing, if it's blank)."""
    L = _lines(text)
    new = new_text.replace("\r\n", "\n").strip("\n").split("\n") if new_text.strip() else []
    L[start - 1:end] = new
    at = start - 1  # where the join is: a blank line either side of it, not two
    if not new:
        while 0 < at < len(L) and not L[at].strip() and not L[at - 1].strip():
            del L[at]
        if at == 0:
            while L and len(L) > 1 and not L[0].strip():
                del L[0]
    return "\n".join(L)


def insert_block(text, after_line, new_text):
    """A block after line `after_line` (0: the top), with a blank line between it and its neighbours."""
    L = _lines(text)
    new = new_text.replace("\r\n", "\n").strip("\n").split("\n")
    after_line = max(0, min(after_line, len(L) - 1 if L and L[-1] == "" else len(L)))  # (before the last newline)
    if after_line > 0 and L[after_line - 1].strip():
        new = [""] + new
    if after_line < len(L) and L[after_line].strip():
        new = new + [""]
    L[after_line:after_line] = new
    return "\n".join(L)
