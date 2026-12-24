"""No GDScript `% <list>.size()` without a guard against an empty list.

  python -I tools/lint/gd_modulo_test.py

An integer `% 0` (or `/ 0`) in GDScript kills the release build outright: Godot
4.7.2's release VM caches the unchecked int-by-int evaluator, where the editor's
debug VM logs "Modulo by zero" and carries on. Exit to Title crashed to the
desktop on one (2026.12.23.3: UiSounds played a click into a disposed Bf2Audio,
whose emptied 2D pool was wrapped with `% _players_2d.size()`).

Every `% X.size()` in game/**/*.gd (not addons, not tests) must show that X
isn't empty. Any of these within the 15 lines before it (or on its line) counts:
  - X.is_empty() checked, or X.size() compared above zero;
  - a loop over X that it's inside (`for i in X.size()`, `in mini(X.size(), ...)`);
  - X made from a literal with something in it (`var X := [0]`, `[""] + ...`);
  - X a constant (UPPER_CASE).
Otherwise mark the line with a `# nonzero: <why>` comment.
"""
import os
import re
import sys
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
GAME = os.path.join(ROOT, "game")
LOOKBACK = 15
SKIP_DIRS = {"addons", "imported_assets", "tests", ".godot"}
MODULO_SIZE = re.compile(r"%=?\s*\(?\s*([A-Za-z_][A-Za-z0-9_.]*)\.size\(\)")


def strip_code(line):
    """The line with its string literals blanked and its comment cut."""
    out = []
    quote = None
    i = 0
    while i < len(line):
        c = line[i]
        if quote:
            if c == "\\":
                out.append("  ")
                i += 2
                continue
            out.append(c if c == quote else " ")
            if c == quote:
                quote = None
        elif c == "#":
            break
        else:
            if c in "\"'":
                quote = c
            out.append(c)
        i += 1
    return "".join(out)


def _indent(text):
    return len(text) - len(text.lstrip("\t ")) if text.strip() else None


def guarded(name, here, before):
    """`before`: the lines above `here`, nearest last (indentation kept)."""
    if re.fullmatch(r"[A-Z][A-Z0-9_]*", name.split(".")[-1]):
        return True
    n = re.escape(name)
    checks = [
        r"(?<![\w.])" + n + r"\.is_empty\(\)",
        r"(?<![\w.])" + n + r"\.size\(\)\s*(>\s*[0-9]|>=\s*[1-9]|!=\s*0)",
        r"\b" + n + r"\s*(:\s*[\w\[\]]+\s*)?:?=\s*\[\s*[^\]\s]",
    ]
    # A loop over X guards only what's inside it (a loop that runs out falls through).
    loop = re.compile(r"^\s*for\s+\w+(\s*:\s*\w+)?\s+in\s+(range\()?(mini\()?" + n + r"(\.size\(\))?\b")
    if any(re.search(c, here) for c in checks):
        return True
    inner = _indent(here) or 0
    for text in reversed(before):
        if any(re.search(c, text) for c in checks):
            return True
        depth = _indent(text)
        if depth is None:
            continue
        if depth < inner:
            if loop.search(text):
                return True
            inner = depth
    return False


def findings():
    out = []
    for dirpath, dirnames, filenames in os.walk(GAME):
        dirnames[:] = [d for d in dirnames if d not in SKIP_DIRS]
        for f in filenames:
            if not f.endswith(".gd"):
                continue
            path = os.path.join(dirpath, f)
            with open(path, encoding="utf-8", errors="replace") as fh:
                raw = fh.read().splitlines()
            code = [strip_code(l) for l in raw]
            for i, line in enumerate(code):
                for m in MODULO_SIZE.finditer(line):
                    left = line[:m.start()].rstrip()
                    if left.endswith(("\"", "'")):
                        continue  # (string formatting)
                    if "# nonzero:" in raw[i]:
                        continue
                    if not guarded(m.group(1), line, code[max(0, i - LOOKBACK):i]):
                        out.append("%s:%d: %s" % (os.path.relpath(path, ROOT), i + 1, raw[i].strip()))
    return out


class GdModuloTest(unittest.TestCase):
    def test_every_modulo_by_a_size_is_guarded(self):
        found = findings()
        self.assertEqual(found, [], "`% X.size()` with X possibly empty (an integer `% 0` crashes the release build):\n"
                         + "\n".join(found))

    def test_the_checker_flags_an_unguarded_one(self):
        self.assertFalse(guarded("_pool", "\t_i = (_i + 1) % _pool.size()", ["\tfor p in _pool:", "\t\tif not p.playing:",
                                                                         "\t\t\treturn p", "\tvar p := _pool[_i]"]))
        self.assertTrue(guarded("_pool", "_i = (_i + 1) % _pool.size()", ["if _pool.is_empty():", "\treturn null"]))
        self.assertTrue(guarded("swings", "\t\tvar t = swings[(k + i) % swings.size()]", ["\tfor i in swings.size():"]))
        self.assertTrue(guarded("ids", "x = ids[(at + 1) % ids.size()]", ["var ids: Array = [0]"]))
        self.assertTrue(guarded("DEATHS", "var d = DEATHS[randi() % DEATHS.size()]", []))


if __name__ == "__main__":
    unittest.main(argv=sys.argv[:1] + sys.argv[1:])
