"""No player-facing text points at a design doc (bug report 233: the Politician's
description read "(docs/HOUSING.md, Part 6)").

  python -I tools/pond/player_text_test.py

Scans, for ".md" and "docs/":
  - every value in game/**/*.ini (descriptions, "Earns" lines, quest text, item and
    perk text; comment lines, which start with ; or #, are the docs' own);
  - every string literal in game/**/*.gd (code comments are skipped);
  - every string literal in core/src, core/include and godot/src (.cpp, .h), bar the
    ALLOWED lines below, which are errors for whoever edits the data (a loader's
    message) or the owner's own admin report, never shown to a player.
The wiki and the Data Pond are built from the same files, so they follow.
"""
import os
import re
import sys
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
BAD = re.compile(r"\.md\b|docs/")

# (file under the repo root, text of the literal that may name a doc, why)
ALLOWED = [
    ("core/src/items.cpp", "clothing gives no health or general mitigation (docs/TAILORING.md)",
     "item-data load error"),
    ("core/src/profession.cpp", "as granted (docs/XP_BALANCE.md, 4.1)", "profession-data load error"),
    ("core/src/telemetry.cpp", "Space (docs/SHIPS.md, Monitoring the bottleneck",
     "the owner's telemetry report"),
]


def walk(sub, exts):
    base = os.path.join(ROOT, sub)
    for root, dirs, files in os.walk(base):
        dirs[:] = [d for d in dirs if d not in ("imported_assets", ".godot", "node_modules", "__pycache__")]
        for name in files:
            if name.endswith(exts):
                yield os.path.join(root, name)


def rel(path):
    return os.path.relpath(path, ROOT).replace("\\", "/")


def read(path):
    with open(path, encoding="utf-8", errors="replace") as f:
        return f.read().split("\n")


def literals(line, comment, state):
    """The string literals on a line of GDScript or C++ (comment: '#' or '//'),
    skipping a trailing comment. state is a one-item list: the open triple quote
    of a multi-line GDScript string, or None. Yields the text of each literal."""
    i, n = 0, len(line)
    out = []
    while i < n:
        if state[0]:
            j = line.find(state[0], i)
            if j < 0:
                out.append(line[i:])
                return out
            out.append(line[i:j])
            i = j + 3
            state[0] = None
            continue
        c = line[i]
        if line.startswith(comment, i):
            break
        if comment == "#" and line.startswith(('"""', "'''"), i):
            state[0] = line[i:i + 3]
            i += 3
            continue
        if c in "\"'":
            j = i + 1
            while j < n and line[j] != c:
                j += 2 if line[j] == "\\" else 1
            out.append(line[i + 1:j])
            i = j + 1
            continue
        i += 1
    return out


class PlayerText(unittest.TestCase):
    def test_ini_values_name_no_doc(self):
        bad = []
        for path in walk("game", (".ini",)):
            for no, line in enumerate(read(path), 1):
                if line.lstrip().startswith((";", "#")):
                    continue
                if BAD.search(line):
                    bad.append("%s:%d: %s" % (rel(path), no, line.strip()[:160]))
        self.assertEqual(bad, [], "a design doc named in game data a player can read:\n" + "\n".join(bad))

    def test_gdscript_strings_name_no_doc(self):
        bad = []
        for path in walk("game", (".gd",)):
            state = [None]
            for no, line in enumerate(read(path), 1):
                for lit in literals(line, "#", state):
                    if BAD.search(lit):
                        bad.append("%s:%d: %s" % (rel(path), no, lit[:160]))
        self.assertEqual(bad, [], "a design doc named in a game script's string:\n" + "\n".join(bad))

    def test_core_strings_name_no_doc(self):
        bad = []
        for sub in ("core/src", "core/include", "godot/src"):
            for path in walk(sub, (".cpp", ".h")):
                state = [None]
                for no, line in enumerate(read(path), 1):
                    for lit in literals(line, "//", state):
                        if not BAD.search(lit):
                            continue
                        if any(rel(path) == f and snippet in lit for f, snippet, _ in ALLOWED):
                            continue
                        bad.append("%s:%d: %s" % (rel(path), no, lit[:160]))
        self.assertEqual(bad, [], "a design doc named in a core string:\n" + "\n".join(bad))

    def test_allowed_lines_still_exist(self):
        # An allowance for a string that's gone is a hole for the next one.
        for f, snippet, why in ALLOWED:
            text = "\n".join(read(os.path.join(ROOT, f)))
            self.assertIn(snippet, text, "ALLOWED (%s) no longer in %s: drop it" % (why, f))


if __name__ == "__main__":
    unittest.main()
