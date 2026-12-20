"""Tests for the drafts and commits the Data Pond and the Roster Editor's
civilians share (tools/pond/inidraft.py), and the pond's edits.

  python -I tools/pond/inidraft_test.py

Commits are tried in throwaway repositories, never this one.
"""
import os
import shutil
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import inidraft  # noqa: E402
import pond  # noqa: E402

HUB = """; Mos Testa: the doc.

[hub]
Name = Mos Testa

; The quartermaster.
[npc]
Name = Quartermaster
Template = object/mobile/shared_a.iff
Position = 1 2

[npc]
Name = Trainer
Template = object/mobile/shared_b.iff
Position = 3 4

[crowd]
Count = 5
Area = 0 0 10
Template = object/mobile/shared_a.iff
Template = object/mobile/shared_c.iff
"""

QUESTS = """[quest]
Id = q_one
Name = One
Summary = The first

[step]
Kind = talk
Text = Talk

[step]
Kind = go_to
Text = Go

[quest]
Id = q_two
Name = Two
"""


def run(d, *a, data=None):
    r = subprocess.run(["git", "-C", d, *a], input=data, capture_output=True)
    if r.returncode:
        raise AssertionError("git %s: %s" % (a, r.stderr.decode()))
    return r.stdout.decode().strip()


class Repo(unittest.TestCase):
    """A throwaway repository with game/hubs/mos_testa.ini, on main."""

    def setUp(self):
        self.dir = tempfile.mkdtemp()
        d = self.dir
        run(d, "init", "-q", "-b", "main")
        run(d, "config", "user.name", "Tester")
        run(d, "config", "user.email", "t@example.invalid")
        run(d, "config", "core.autocrlf", "false")
        os.makedirs(os.path.join(d, "game", "hubs"))
        self.write("game/hubs/mos_testa.ini", HUB)
        self.write("game/hubs/quests.ini", QUESTS)
        run(d, "add", ".")
        run(d, "commit", "-q", "-m", "start")
        self.saved = inidraft.ROOT
        inidraft.ROOT = d
        self.drafts = inidraft.Drafts(os.path.join(d, "..", os.path.basename(d) + "_state", "drafts.json"))

    def tearDown(self):
        inidraft.ROOT = self.saved
        shutil.rmtree(self.dir, ignore_errors=True)
        shutil.rmtree(self.dir + "_state", ignore_errors=True)

    def write(self, rel, text):
        with open(os.path.join(self.dir, *rel.split("/")), "w", encoding="utf-8", newline="\n") as f:
            f.write(text)

    def read(self, rel):
        with open(os.path.join(self.dir, *rel.split("/")), encoding="utf-8") as f:
            return f.read()

    def peer_commit(self, rel, text, msg="peer"):
        self.write(rel, text)
        run(self.dir, "add", rel)
        run(self.dir, "commit", "-q", "-m", msg)


class Sections(unittest.TestCase):
    def test_reads_as_the_pond_does(self):
        secs = inidraft.sections(HUB)
        self.assertEqual([s["h"] for s in secs], ["hub", "npc", "npc", "crowd"])
        npc = secs[1]
        self.assertEqual(npc["ns"], npc["l"] - 1)  # its note
        self.assertEqual(secs[0]["ns"], secs[0]["l"])  # the file's doc isn't the first section's
        _, recs = pond.parse_text("hubs/mos_testa.ini", HUB)
        for s, r in zip(secs, recs):
            self.assertEqual(r["l"], s["l"])
            self.assertEqual([[f["k"], f["v"]] for f in s["f"]], r["v"])

    def test_set_add_delete(self):
        t = inidraft.set_field(HUB, 7, 1, "Template", "object/mobile/shared_z.iff", "npc")
        self.assertIn("Template = object/mobile/shared_z.iff\nPosition = 1 2", t)
        self.assertEqual(t.count("\n"), HUB.count("\n"))
        t = inidraft.add_field(t, 7, "Yaw", "90", None, "npc")
        self.assertIn("Position = 1 2\nYaw = 90\n", t)
        t = inidraft.delete_field(t, 7, 2, "npc")
        self.assertNotIn("Position = 1 2", t)
        with self.assertRaises(inidraft.Refused):
            inidraft.set_field(HUB, 8, 0, "Name", "x")  # not a section's line
        with self.assertRaises(inidraft.Refused):
            inidraft.set_field(HUB, 7, 0, "Name", "a\nb")

    def test_blocks(self):
        start, end = inidraft.block_span(HUB, 7)
        self.assertEqual((start, end), (6, 10))
        t = inidraft.replace_block(HUB, start, end, "")
        self.assertNotIn("Quartermaster", t)
        self.assertNotIn("\n\n\n", t)
        t = inidraft.insert_block(HUB, 10, "[npc]\nName = New")
        self.assertIn("Position = 1 2\n\n[npc]\nName = New\n\n[npc]\nName = Trainer", t)
        t = inidraft.insert_block(HUB, 999, "[npc]\nName = Last")
        self.assertTrue(t.endswith("shared_c.iff\n\n[npc]\nName = Last\n"))

    def test_children(self):
        kids = lambda h: h == "step"
        start, end = inidraft.block_span(QUESTS, 1, kids)
        self.assertEqual(QUESTS.split("\n")[end - 1], "Text = Go")
        t = inidraft.replace_block(QUESTS, start, end, "")
        self.assertTrue(t.startswith("[quest]\nId = q_two"))


class Merges(Repo):
    def test_merge3(self):
        base = "a\nb\nc\nd\ne\nf\n"
        out, c = inidraft.merge3("a\nB\nc\nd\ne\nf\n", base, "a\nb\nc\nd\ne\nF\n")
        self.assertEqual((out, c), ("a\nB\nc\nd\ne\nF\n", 0))
        _, c = inidraft.merge3("a\nX\nc\nd\ne\nf\n", base, "a\nY\nc\nd\ne\nf\n")
        self.assertGreater(c, 0)

    def test_draft_rebases_onto_a_later_commit(self):
        rel = "game/hubs/mos_testa.ini"
        self.drafts.put(rel, HUB.replace("Position = 1 2", "Position = 9 9"))
        self.peer_commit(rel, HUB.replace("Position = 3 4", "Position = 5 5"))
        self.assertEqual(self.drafts.rebase(), {})
        text = self.drafts.load()[rel]["text"]
        self.assertIn("Position = 9 9", text)
        self.assertIn("Position = 5 5", text)

    def test_draft_back_to_head_is_no_draft(self):
        rel = "game/hubs/mos_testa.ini"
        self.drafts.put(rel, HUB + "\n")
        self.assertIn(rel, self.drafts.load())
        self.drafts.put(rel, HUB)
        self.assertNotIn(rel, self.drafts.load())

    def test_clash_is_stuck(self):
        rel = "game/hubs/mos_testa.ini"
        self.drafts.put(rel, HUB.replace("Position = 1 2", "Position = 9 9"))
        self.peer_commit(rel, HUB.replace("Position = 1 2", "Position = 7 7"))
        self.assertIn(rel, self.drafts.rebase())


class Commits(Repo):
    rel = "game/hubs/mos_testa.ini"

    def test_commits_only_the_drafts(self):
        self.write("game/hubs/quests.ini", QUESTS + "\n; a peer's uncommitted note\n")
        self.drafts.put(self.rel, HUB.replace("Position = 1 2", "Position = 9 9"))
        base = run(self.dir, "rev-parse", "HEAD")
        sha = inidraft.commit_files(self.drafts, "Data Pond: test.\n")
        self.assertEqual(run(self.dir, "rev-parse", "HEAD"), sha)
        self.assertEqual(run(self.dir, "rev-parse", "HEAD~1"), base)
        self.assertEqual(run(self.dir, "diff", "--name-only", "HEAD~1", "HEAD"), self.rel)
        self.assertEqual(run(self.dir, "log", "-1", "--format=%an|%s"), "Tester|Data Pond: test.")
        self.assertIn("Position = 9 9", self.read(self.rel))
        self.assertIn("a peer's uncommitted note", self.read("game/hubs/quests.ini"))  # untouched
        self.assertEqual(run(self.dir, "status", "--porcelain", "--", self.rel), "")
        self.assertEqual(self.drafts.load(), {})

    def test_keeps_a_peers_uncommitted_edit_in_the_same_file(self):
        self.write(self.rel, HUB.replace("Position = 3 4", "Position = 3 4\nYaw = 45"))
        self.drafts.put(self.rel, HUB.replace("Position = 1 2", "Position = 9 9"))
        inidraft.commit_files(self.drafts, "test\n")
        wt = self.read(self.rel)
        self.assertIn("Position = 9 9", wt)
        self.assertIn("Yaw = 45", wt)  # still theirs, uncommitted
        self.assertNotIn("Yaw = 45", run(self.dir, "show", "HEAD:" + self.rel))
        self.assertIn("Yaw = 45", run(self.dir, "diff", "--", self.rel))

    def test_refuses_a_peers_edit_on_the_same_lines(self):
        self.write(self.rel, HUB.replace("Position = 1 2", "Position = 7 7"))
        self.drafts.put(self.rel, HUB.replace("Position = 1 2", "Position = 9 9"))
        head = run(self.dir, "rev-parse", "HEAD")
        with self.assertRaises(inidraft.Refused):
            inidraft.commit_files(self.drafts, "test\n")
        self.assertEqual(run(self.dir, "rev-parse", "HEAD"), head)
        self.assertIn("Position = 7 7", self.read(self.rel))

    def test_leaves_a_peers_staged_change(self):
        q = "game/hubs/quests.ini"
        self.write(q, QUESTS.replace("Text = Go", "Text = Go now"))
        run(self.dir, "add", q)
        self.write(self.rel, HUB.replace("Position = 3 4", "Position = 3 5"))
        run(self.dir, "add", self.rel)  # staged in the very file the draft edits
        staged = run(self.dir, "ls-files", "-s", "--", self.rel).split()[1]
        self.drafts.put(self.rel, HUB.replace("Position = 1 2", "Position = 9 9"))
        inidraft.commit_files(self.drafts, "test\n")
        self.assertEqual(run(self.dir, "ls-files", "-s", "--", self.rel).split()[1], staged)
        self.assertEqual(run(self.dir, "diff", "--cached", "--name-only"), "\n".join(sorted([q, self.rel])))

    def test_lands_on_a_peers_new_commit(self):
        self.drafts.put(self.rel, HUB.replace("Position = 1 2", "Position = 9 9"))
        self.peer_commit("game/hubs/quests.ini", QUESTS + "\n[quest]\nId = q_three\n")
        peer = run(self.dir, "rev-parse", "HEAD")
        inidraft.commit_files(self.drafts, "test\n")
        self.assertEqual(run(self.dir, "rev-parse", "HEAD~1"), peer)
        self.assertIn("q_three", run(self.dir, "show", "HEAD:game/hubs/quests.ini"))

    def test_only_on_main(self):
        run(self.dir, "checkout", "-q", "-b", "other")
        self.drafts.put(self.rel, HUB + "\n[npc]\nName = X\n")
        with self.assertRaises(inidraft.Refused):
            inidraft.commit_files(self.drafts, "test\n")

    def test_a_new_file(self):
        rel = "game/hubs/people_looks.ini"
        self.drafts.put(rel, "[people_look]\nPlanet = tatooine\n")
        inidraft.commit_files(self.drafts, "test\n")
        self.assertIn("Planet = tatooine", run(self.dir, "show", "HEAD:" + rel))
        self.assertIn("Planet = tatooine", self.read(rel))


class PondEdits(Repo):
    """The pond's edits, as the page sends them, on a pond over the throwaway repository."""

    def setUp(self):
        super().setUp()
        self.saved_pond = pond.ROOT, pond.GAME, pond.STATE, pond.SOURCES
        pond.ROOT = self.dir
        pond.GAME = os.path.join(self.dir, "game")
        pond.STATE = self.dir + "_state"
        pond.SOURCES = [("", True, set(), "game")]
        self.pond = pond.Pond()
        self.pond.drafts = self.drafts
        self.pond.planets = ["tatooine"]
        self.pond.scan()
        self.ed = pond.Editing.__new__(pond.Editing)
        self.ed.pond = self.pond
        self.ed.check = inidraft.GameCheck(None, self.drafts, self.dir + "_state/check", pond.GAME)

    def tearDown(self):
        pond.ROOT, pond.GAME, pond.STATE, pond.SOURCES = self.saved_pond
        super().tearDown()

    def edit(self, **b):
        b.setdefault("f", "hubs/mos_testa.ini")
        b["rev"] = self.pond.files[b["f"]]["rev"]
        return self.ed.edit(b)

    def test_set_shows_as_a_draft(self):
        self.edit(op="set", l=7, i=1, k="Template", v="object/mobile/shared_z.iff")
        f = self.pond.files["hubs/mos_testa.ini"]
        self.assertTrue(f["draft"])
        qm = next(r for r in f["records"] if r["n"] == "Quartermaster")
        self.assertIn(["Template", "object/mobile/shared_z.iff"], qm["v"])
        self.assertEqual(self.read("game/hubs/mos_testa.ini"), HUB)  # the file itself isn't touched
        st = self.ed.state()
        self.assertIn("Quartermaster (Mos Testa): Template object/mobile/shared_z.iff (was object/mobile/shared_a.iff)",
                      st["files"][0]["changes"])
        self.assertTrue(st["message"].startswith("Data Pond: Quartermaster (Mos Testa): Template"))

    def test_a_line_added_above_others_changes_only_its_record(self):
        res = self.edit(op="add", l=7, k="Yaw", v="90")
        st = self.ed.state()
        self.assertEqual(st["files"][0]["changes"], ["Quartermaster (Mos Testa): Yaw 90 (new)"])
        self.assertEqual(res["l"], 7)
        res = self.edit(op="block", l=7, text="; a longer note\n; on two lines\n[npc]\nName = Quartermaster\nTemplate = object/mobile/shared_a.iff")
        self.assertEqual(res["l"], 8)  # its header, a line further down now
        qm = next(r for r in self.pond.files["hubs/mos_testa.ini"]["records"] if r["n"] == "Quartermaster")
        self.assertEqual(qm["l"], 8)

    def test_stale_page_is_refused(self):
        b = {"f": "hubs/mos_testa.ini", "rev": "nope", "op": "set", "l": 7, "i": 0, "k": "Name", "v": "X"}
        with self.assertRaises(inidraft.Refused):
            self.ed.edit(b)

    def test_copy_delete_new(self):
        self.edit(f="hubs/quests.ini", op="copy", l=1, id="q_one_b")
        recs = [r for r in self.pond.files["hubs/quests.ini"]["records"] if r["k"] == "quest"]
        self.assertEqual([r["i"] for r in recs], ["q_one", "q_one_b", "q_two"])
        self.assertEqual(len(recs[1]["ch"]), 2)  # its steps came along
        with self.assertRaises(inidraft.Refused):
            self.edit(f="hubs/quests.ini", op="copy", l=1, id="q_two")  # taken
        line = recs[1]["l"]
        self.edit(f="hubs/quests.ini", op="delete", l=line)
        self.assertEqual([r["i"] for r in self.pond.files["hubs/quests.ini"]["records"]], ["q_one", "q_two"])
        self.edit(f="hubs/quests.ini", op="new", l=0, text="[quest]\nId = q_new\nName = New")
        self.assertEqual(self.pond.files["hubs/quests.ini"]["records"][-1]["i"], "q_new")

    def test_edit_under_a_peers_uncommitted_change(self):
        # The page shows the working tree (a peer's uncommitted line in it); the draft is HEAD's plus the edit.
        self.write("game/hubs/mos_testa.ini", HUB.replace("Position = 3 4", "Position = 3 4\nYaw = 45"))
        self.pond.scan()
        self.edit(op="set", l=7, i=2, k="Position", v="8 8")
        d = self.drafts.load()["game/hubs/mos_testa.ini"]
        self.assertIn("Position = 8 8", d["text"])
        self.assertNotIn("Yaw = 45", d["text"])
        shown = self.pond.view_text("hubs/mos_testa.ini")
        self.assertIn("Position = 8 8", shown)
        self.assertIn("Yaw = 45", shown)

    def test_roster_and_imported_are_not_edited(self):
        os.makedirs(os.path.join(self.dir, "game", "items"))
        self.peer_commit("game/items/bot_roster.ini", "[side]\nFaction = empire\n")
        self.pond.scan()
        with self.assertRaises(inidraft.Refused):
            self.edit(f="items/bot_roster.ini", op="set", l=1, i=0, k="Faction", v="rebellion")


if __name__ == "__main__":
    unittest.main()
