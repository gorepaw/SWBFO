"""Tests for the Roster Editor's file model, change descriptions and commits.

  python -I tools/roster/roster_test.py

Commits are tried in a throwaway repository, never this one.
"""
import copy
import os
import shutil
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import roster  # noqa: E402
import rosterfile  # noqa: E402

REAL = os.path.join(HERE, "..", "..", "game", "items", "bot_roster.ini")


def read_real():
    with open(REAL, "rb") as f:
        return f.read().replace(b"\r\n", b"\n").decode("utf-8")


class FileModel(unittest.TestCase):
    def test_round_trip(self):
        text = read_real()
        self.assertEqual(rosterfile.serialize(rosterfile.parse(text)), text)

    def test_comments_stay_with_their_section(self):
        model = rosterfile.parse(read_real())
        seps = model["sides"][3]
        sentry = next(k for k in seps["kits"] if k["name"] == "Droideka Sentry")
        self.assertTrue(sentry["comment"] and sentry["comment"][0].startswith(";"))
        self.assertTrue(model["header"][0].startswith("; The stock bots"))

    def test_hand_made_bots(self):
        model = rosterfile.parse(read_real())
        model["sides"][0]["bots_hand"].append({
            "comment": [], "name": "Kell Dorne", "look": "suit_all_soldier", "species": "", "gender": "",
            "height": "0.6", "muscle": "", "gear_tier": "0.8", "rotation": "every_match",
            "loadouts": [{"comment": [], "kit": "Rebel Soldier"},
                         {"comment": [], "kit": "", "name": "Own", "weapons": ["a", "b", "c"], "role": "sniper",
                          "shield": "", "armor": "padded"}]})
        text = rosterfile.serialize(model)
        self.assertIn("[bot]\nName = Kell Dorne\nLook = suit_all_soldier\nHeight = 0.6\nGearTier = 0.8\n"
                      "Rotation = every_match\n\n[loadout]\nKit = Rebel Soldier\n\n[loadout]\nName = Own\n"
                      "Weapons = a b c\nRole = sniper\nArmor = padded\n", text)
        again = rosterfile.parse(text)
        self.assertEqual(again["sides"][0]["bots_hand"], model["sides"][0]["bots_hand"])
        self.assertEqual(rosterfile.serialize(again), text)

    def test_refuses_what_it_cannot_read(self):
        with self.assertRaises(rosterfile.RosterFileError):
            rosterfile.parse("[kit]\nName = x\n")
        with self.assertRaises(rosterfile.RosterFileError):
            rosterfile.parse("[weather]\n")
        with self.assertRaises(roster.Refused):
            roster.clean({"sides": [{"faction": "empire\n[rules]"}]})


class Describe(unittest.TestCase):
    def test_changes_in_words(self):
        old = rosterfile.parse(read_real())
        new = copy.deepcopy(old)
        emp = new["sides"][1]
        emp["looks"][3]["weight"] = "24"
        emp["kits"][0]["weight"] = "11"
        new["sides"][0]["kits"].append({"comment": [], "name": "Pathfinder", "weapons": ["x", "y", "z"],
                                        "role": "sniper", "weight": "2", "only": [], "shield": ""})
        del new["sides"][3]["kits"][0]
        new["lists"][0]["words"].append("Zed")
        changes = roster.describe(old, new, None, None)
        self.assertIn("the Empire's look suit_imp_scout_trooper weighs 24 (was 12), ? of its 250 bots (was ?)", changes)
        self.assertIn("the Empire's kit Stormtrooper weighs 11 (was 10)", changes)
        self.assertIn("the Rebellion has a new kit, Pathfinder (x, y and z)", changes)
        self.assertIn("the Separatists' kit B1 Battle Droid is gone", changes)
        self.assertIn("name list given: 1 words added", changes)
        self.assertEqual(len(changes), 5)
        self.assertEqual(roster.describe(old, copy.deepcopy(old), None, None), [])

    def test_a_rename_is_said_once(self):
        old = rosterfile.parse(read_real())
        new = copy.deepcopy(old)
        rep = new["sides"][2]
        rep["kits"][0]["name"] = "Clone Rifleman"
        for look in rep["looks"]:
            if look["signature"] == "Clone Trooper":
                look["signature"] = "Clone Rifleman"
        self.assertEqual(roster.describe(old, new, None, None), ["the Republic's kit Clone Trooper is called Clone Rifleman now"])


def run(*args, cwd):
    return subprocess.run(args, cwd=cwd, check=True, capture_output=True).stdout.decode().strip()


class Commits(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.mkdtemp()
        d = self.dir
        run("git", "init", "-q", "-b", "main", cwd=d)
        run("git", "config", "user.name", "Tester", cwd=d)
        run("git", "config", "user.email", "tester@example.invalid", cwd=d)
        run("git", "config", "core.autocrlf", "false", cwd=d)
        os.makedirs(os.path.join(d, "game", "items"))
        self.text = read_real()
        with open(os.path.join(d, "game", "items", "bot_roster.ini"), "w", encoding="utf-8", newline="\n") as f:
            f.write(self.text)
        for name in ("peer.txt", "staged.txt"):
            with open(os.path.join(d, name), "w") as f:
                f.write("base\n")
        run("git", "add", "-A", cwd=d)
        run("git", "commit", "-q", "-m", "base", cwd=d)
        self.saved = roster.ROOT, roster.PATH
        roster.ROOT = d
        roster.PATH = os.path.join(d, "game", "items", "bot_roster.ini")
        self.blob = run("git", "rev-parse", "HEAD:game/items/bot_roster.ini", cwd=d)
        # A peer's work in the same checkout: an unstaged edit, a staged one.
        with open(os.path.join(d, "peer.txt"), "w") as f:
            f.write("peer's edit\n")
        with open(os.path.join(d, "staged.txt"), "w") as f:
            f.write("peer's staged edit\n")
        run("git", "add", "staged.txt", cwd=d)

    def tearDown(self):
        roster.ROOT, roster.PATH = self.saved
        shutil.rmtree(self.dir, ignore_errors=True)

    def changed(self, weight="31"):
        model = rosterfile.parse(self.text)
        model["sides"][0]["looks"][0]["weight"] = weight
        return rosterfile.serialize(model)

    def test_commits_only_the_roster(self):
        d = self.dir
        new = self.changed()
        sha = roster.commit_roster(new, "Bot roster: a change.\n", self.blob)
        self.assertEqual(run("git", "rev-parse", "HEAD", cwd=d), sha)
        self.assertEqual(run("git", "show", "--name-only", "--format=", "HEAD", cwd=d), "game/items/bot_roster.ini")
        self.assertEqual(run("git", "log", "-1", "--format=%an|%s", cwd=d), "Tester|Bot roster: a change.")
        with open(roster.PATH, encoding="utf-8") as f:
            self.assertEqual(f.read(), new)
        # The peer's work is as it was: its edit unstaged, its staged one staged.
        self.assertEqual(run("git", "diff", "--name-only", cwd=d), "peer.txt")
        self.assertEqual(run("git", "diff", "--cached", "--name-only", cwd=d), "staged.txt")
        self.assertEqual(run("git", "show", "HEAD:staged.txt", cwd=d), "base")

    def test_lands_on_a_peers_new_commit(self):
        d = self.dir
        # A peer commits something else after the draft began: the roster
        # commit goes on top of theirs, which stays.
        run("git", "commit", "-q", "-m", "peer", cwd=d)
        peer = run("git", "rev-parse", "HEAD", cwd=d)
        sha = roster.commit_roster(self.changed(), "Bot roster: on top.\n", self.blob)
        self.assertEqual(run("git", "rev-parse", sha + "~1", cwd=d), peer)
        self.assertEqual(run("git", "show", "HEAD:staged.txt", cwd=d), "peer's staged edit")

    def test_refuses_when_someone_else_committed_the_roster(self):
        d = self.dir
        with open(roster.PATH, "w", encoding="utf-8", newline="\n") as f:
            f.write(self.changed("40"))
        run("git", "commit", "-q", "-m", "other roster", "--", "game/items/bot_roster.ini", cwd=d)
        with self.assertRaises(roster.Refused) as e:
            roster.commit_roster(self.changed(), "x\n", self.blob)
        self.assertTrue(str(e.exception).startswith("CHANGED"))
        roster.commit_roster(self.changed(), "Bot roster: mine wins.\n", self.blob, force=True)
        self.assertIn("Weight = 31", run("git", "show", "HEAD:game/items/bot_roster.ini", cwd=d))

    def test_refuses_outside_edits_and_no_change(self):
        with open(roster.PATH, "a", encoding="utf-8") as f:
            f.write("; someone's edit\n")
        with self.assertRaises(roster.Refused) as e:
            roster.commit_roster(self.changed(), "x\n", self.blob)
        self.assertIn("uncommitted edits", str(e.exception))
        with open(roster.PATH, "w", encoding="utf-8", newline="\n") as f:
            f.write(self.text)
        with self.assertRaises(roster.Refused) as e:
            roster.commit_roster(self.text, "x\n", self.blob)
        self.assertIn("nothing to commit", str(e.exception))

    def test_refuses_off_main(self):
        run("git", "checkout", "-q", "--detach", cwd=self.dir)
        with self.assertRaises(roster.Refused) as e:
            roster.commit_roster(self.changed(), "x\n", self.blob)
        self.assertIn("not main", str(e.exception))


if __name__ == "__main__":
    unittest.main()
