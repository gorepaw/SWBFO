"""The launcher recipe's step keys change exactly when a step's output would
(rebuild_imported_assets.py's step_key and assign_keys): an edit only to what
a step doesn't read re-runs nothing on players' machines, and an edit to what
it reads re-runs it and nothing else.

  python -I tools/assets/recipe_keys_test.py

Works on a copy of the repo's game data in a temp folder; reads no Battlefront
II or Galaxies files.
"""
import os
import re
import shutil
import sys
import tempfile
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "assets"))
import rebuild_imported_assets as r  # noqa: E402

COPIED = [os.path.join("game", d) for d in ("hubs", "items", "professions", "structures", "battlefields", "vehicles")] + \
         [os.path.join("game", "audio", "swg_audio_files.txt"), os.path.join("game", "ui", "swg_ui_files.txt")]


def recipe_keys():
    """{label: key} of every step the recipe would carry that plan() writes
    out (the space maps' and the check aside), keyed as emit_recipe keys them."""
    entries = [{"label": s.label, "argv": s.argv} for s in r.plan(r.DEFAULT_BF2, "{swg}", "{scratch}")
               if s.argv and not s.dev]
    r.assign_keys(entries)
    return {e["label"]: e["key"] for e in entries}


class Edited:
    """A file's lines changed by `edit(lines) -> lines` for a `with` block."""

    def __init__(self, path, edit):
        self.path, self.edit = path, edit

    def __enter__(self):
        with open(self.path, "rb") as f:
            self.before = f.read()
        lines = self.before.decode("latin-1").split("\n")
        after = "\n".join(self.edit(list(lines))).encode("latin-1")
        assert after != self.before, "%s: the edit changed nothing" % self.path
        with open(self.path, "wb") as f:
            f.write(after)

    def __exit__(self, *exc):
        with open(self.path, "wb") as f:
            f.write(self.before)


def set_value(lines, index, value):
    key = lines[index].split("=", 1)[0]
    lines[index] = "%s= %s" % (key, value)
    return lines


def find(lines, pattern, after=0):
    for i in range(after, len(lines)):
        if re.match(pattern, lines[i]):
            return i
    raise AssertionError("no line like %r" % pattern)


def section_line(lines, section, key):
    """The index of the first `key` line inside a [section]."""
    current = None
    for i, ln in enumerate(lines):
        s = ln.strip()
        if s.startswith("["):
            current = s
        elif current == "[%s]" % section and re.match(r"\s*%s\s*=" % key, ln):
            return i
    raise AssertionError("no [%s] with %s" % (section, key))


class RecipeKeysTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.old_cwd = os.getcwd()
        cls.tmp = tempfile.mkdtemp(prefix="swbfo_recipe_keys_")
        for p in COPIED:
            src, dst = os.path.join(ROOT, p), os.path.join(cls.tmp, p)
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            (shutil.copytree if os.path.isdir(src) else shutil.copy2)(src, dst)
        os.chdir(cls.tmp)
        cls.base = recipe_keys()

    @classmethod
    def tearDownClass(cls):
        os.chdir(cls.old_cwd)
        shutil.rmtree(cls.tmp, ignore_errors=True)

    def changed(self):
        now = recipe_keys()
        self.assertEqual(set(now), set(self.base))
        return {label for label in now if now[label] != self.base[label]}

    def path(self, *parts):
        return os.path.join("game", *parts)

    # --- quests ---

    def test_quest_text_changes_no_key(self):
        # Every quest's words, in every planet's Legacy, themepark and dungeon
        # quests: what quests say is read by the server, never exported.
        files = [os.path.join(d, f) for d in (self.path("hubs", "legacy", "quests"), self.path("hubs", "themeparks", "quests"),
                                              self.path("hubs", "dungeons", "quests"))
                 for f in sorted(os.listdir(d)) if f.endswith(".ini")]
        words = re.compile(r"\s*(Summary|Comm|Text|Done|Name|Object|CommFrom)\s*=")
        edits = [Edited(f, lambda ls: [ln + " (edited)" if words.match(ln) else ln for ln in ls]) for f in files]
        for e in edits:
            e.__enter__()
        try:
            self.assertEqual(self.changed(), set())
        finally:
            for e in edits:
                e.__exit__()

    def tatooine_object_step(self, lines):
        return find(lines, r"Template\s*=")  # the first Legacy quest's (Planet = Tatooine) object

    def test_quest_object_position_changes_no_key(self):
        # Quest objects stand where the client puts them (the quest file's
        # Position): export-city exports only their models.
        f = self.path("hubs", "legacy", "quests", "tatooine.ini")
        with Edited(f, lambda ls: set_value(ls, find(ls, r"Position\s*=", self.tatooine_object_step(ls)), "1 2")):
            self.assertEqual(self.changed(), set())

    def test_tatooine_quest_object_look(self):
        # Tatooine's city exports it (and its people and flora run again after
        # the city: assign_keys); no other planet's steps run.
        f = self.path("hubs", "legacy", "quests", "tatooine.ini")
        with Edited(f, lambda ls: set_value(ls, self.tatooine_object_step(ls), "object/static/item/shared_test_look.iff")):
            self.assertEqual(self.changed(), {"city tatooine", "people tatooine", "flora tatooine"})

    def test_naboo_quest_object_look(self):
        f = self.path("hubs", "legacy", "quests", "naboo.ini")
        with Edited(f, lambda ls: set_value(ls, find(ls, r"Template\s*="), "object/static/item/shared_test_look.iff")):
            self.assertEqual(self.changed(), {"city naboo", "people naboo", "flora naboo"})

    def test_escort_look(self):
        # An escort (Follower) is drawn as the town's people: export-people
        # writes it; the city step's own copy is written over by it, so the
        # city doesn't run.
        f = self.path("hubs", "themeparks", "quests", "tatooine.ini")
        with Edited(f, lambda ls: set_value(ls, find(ls, r"Follower\s*="), "object/mobile/shared_test_escort.iff")):
            self.assertEqual(self.changed(), {"people tatooine"})

    # --- spawns, companions, troops ---

    def test_spawn_level_changes_no_key_and_look_runs_people(self):
        f = self.path("hubs", "tatooine_spawns.ini")
        with Edited(f, lambda ls: set_value(ls, section_line(ls, "creature_type", "Level"), "77")):
            self.assertEqual(self.changed(), set())
        with Edited(f, lambda ls: set_value(ls, section_line(ls, "creature_type", "Template"), "object/mobile/shared_test.iff")):
            # (And the Mos Eisley test region's city: no export-people step
            # follows it, so its people are its own.)
            self.assertEqual(self.changed(), {"people tatooine", "mos eisley city"})

    def test_companion_look(self):
        # Every planet's people draw companions; so do the city steps no
        # export-people step follows (the Mos Eisley test region, the
        # Corvettes' void), which read specialists.ini as well.
        f = self.path("professions", "specialists.ini")
        with Edited(f, lambda ls: set_value(ls, section_line(ls, "companion", "Level"), "99")):
            self.assertEqual(self.changed(), set())
        with Edited(f, lambda ls: set_value(ls, section_line(ls, "companion", "Look"), "object/mobile/shared_test_pet.iff")):
            changed = self.changed()
            people = {label for label in self.base if label.startswith("people ")}
            self.assertEqual(changed, people | {"mos eisley city", "city dungeon1"})

    # --- bakes' trails ---

    def test_bake_reads_only_its_trails(self):
        f = self.path("hubs", "theed.ini")
        with Edited(f, lambda ls: set_value(ls, find(ls, r"Name\s*="), "Theed (edited)")):
            self.assertNotIn("bake naboo", self.changed())
        with Edited(f, lambda ls: set_value(ls, section_line(ls, "trail", "Width"), "9")):
            self.assertIn("bake naboo", self.changed())

    # --- action_looks.ini's clips ---

    def test_characters_read_only_animation_lines(self):
        f = self.path("professions", "action_looks.ini")
        with Edited(f, lambda ls: set_value(ls, find(ls, r"Effect\s*="), "test/effect")):
            self.assertEqual(self.changed(), {"action effects"})  # (its argv names the effects)
        with Edited(f, lambda ls: set_value(ls, find(ls, r"Animation\s*="), "test_clip")):
            changed = self.changed()
            self.assertIn("species", changed)
            self.assertTrue(changed and all(label.startswith(("character ", "body ", "species", "stormtrooper", "native "))
                                            for label in changed), changed)

    # --- the catalog ---

    def test_decor_reads_its_catalogs_includes(self):
        f = self.path("items", "dungeons.ini")
        with Edited(f, lambda ls: ls + ["; edited"]):
            self.assertEqual(self.changed(), {"items", "decor"})

    # --- outputs ---

    def test_a_steps_own_output_isnt_an_input(self):
        out = os.path.join(r.OUT, "loadouts")
        os.makedirs(out, exist_ok=True)
        try:
            loadouts = [label[len("loadout "):] for label in self.base if label.startswith("loadout ")]
            self.assertTrue(loadouts)
            with open(os.path.join(out, loadouts[0] + ".ini"), "w") as fh:
                fh.write("[weapon]\n")
            self.assertEqual(self.changed(), set())
        finally:
            shutil.rmtree(r.OUT, ignore_errors=True)


class IniReaderTest(unittest.TestCase):
    def test_reads_as_core_ini_does(self):
        path = os.path.join(tempfile.mkdtemp(prefix="swbfo_ini_"), "x.ini")
        with open(path, "wb") as f:
            f.write(b'top = 1\r\n  ; a comment\n# another\n[ Step ]\nTemplate = "a b"\ntemplate = c;d \nnot a pair\n'
                    b'[step]\n  Planet\t= Yavin 4\r\n')
        s = r.read_ini(path)
        self.assertEqual(s, [["", [["top", "1"]]], ["Step", [["Template", "a b"], ["template", "c;d"]]],
                             ["step", [["Planet", "Yavin 4"]]]])
        self.assertEqual(r.ini_get(s[1][1], "TEMPLATE"), "c;d")  # the last, any case
        self.assertEqual(r.ini_section(s, "STEP"), s[1][1])      # the first, any case
        self.assertEqual(r.normalize_planet("Yavin 4"), "yavin4")
        self.assertIsNone(r.read_ini(path + ".missing"))
        shutil.rmtree(os.path.dirname(path))


if __name__ == "__main__":
    unittest.main()
