"""Tests for the Roster Editor's file model, change descriptions and commits.

  python -I tools/roster/roster_test.py

Commits are tried in a throwaway repository, never this one.
"""
import copy
import os
import random
import shutil
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import describe  # noqa: E402
import roster  # noqa: E402
import rosterfile  # noqa: E402
import species  # noqa: E402

REAL = os.path.join(HERE, "..", "..", "game", "items", "bot_roster.ini")


def read_real():
    with open(REAL, "rb") as f:
        return f.read().replace(b"\r\n", b"\n").decode("utf-8")


class FileModel(unittest.TestCase):
    def test_round_trip(self):
        text = read_real()
        self.assertEqual(rosterfile.serialize(rosterfile.parse(text)), text)

    def test_every_bot_written_out(self):
        model = rosterfile.parse(read_real())
        self.assertEqual([s["faction"] for s in model["sides"]], ["rebellion", "empire", "republic", "separatists"])
        for s in model["sides"]:
            self.assertGreaterEqual(len(s["bots"]), 100, s["faction"])
            for b in s["bots"]:
                self.assertEqual(len(b["loadouts"]), 5, b["name"])
                self.assertTrue(all(lo["weapons"][0]["id"] for lo in b["loadouts"]), b["name"])
        self.assertTrue(model["header"][0].startswith("; The bots"))
        # Every side but the droids has bodies to show without a suit.
        for s in model["sides"][:3]:
            self.assertTrue(all(b["shape"] and b["colors"] for b in s["bots"]), s["faction"])

    def test_a_bot_and_its_grades(self):
        model = {"header": [], "sides": [{"comment": [], "faction": "empire", "fallback": "x.gltf", "bots": []}]}
        b = rosterfile.new_bot("Kell Dorne")
        b.update(height=61, shape=[["muscle", 70]], colors=[["index_color_skin", 3]], hair="hum_m_hair_s01",
                 every_battle=True, mark=4)
        lo = rosterfile.new_loadout("Rifleman")
        lo["weight"] = 35
        lo["weapons"] = [rosterfile.new_item("wp_rifle_e11", "Fine"), rosterfile.new_item("wp_pistol_dl44"),
                         rosterfile.new_item()]
        lo["shield"] = rosterfile.new_item("psg_mark2_kinetic", "Legendary")
        lo["armor"] = [rosterfile.new_item("armor_helmet", "Standard"), rosterfile.new_item("armor_boots", "Flawed")]
        lo["looks"] = ["look_chest"]
        b["loadouts"] = [lo]
        model["sides"][0]["bots"].append(b)
        text = rosterfile.serialize(model)
        self.assertIn("[bot]\nName = Kell Dorne\nSpecies = human\nGender = male\nHeight = 61\nShape = muscle 70\n"
                      "Colors = index_color_skin 3\nHair = hum_m_hair_s01\nMk = 4\nEveryBattle = yes\n\n[loadout]\n"
                      "Name = Rifleman\nWeight = 35\nWeapons = wp_rifle_e11 Fine, wp_pistol_dl44, none\n"
                      "Shield = psg_mark2_kinetic Legendary\nArmor = armor_helmet, armor_boots Flawed\n"
                      "Look = look_chest\n", text)
        again = rosterfile.parse(text)
        self.assertEqual(rosterfile.serialize(again), text)
        lo2 = again["sides"][0]["bots"][0]["loadouts"][0]
        self.assertEqual(lo2["weapons"][0], {"id": "wp_rifle_e11", "grade": "Fine"})
        self.assertEqual(lo2["weapons"][2]["id"], "")
        self.assertEqual(lo2["armor"][1], {"id": "armor_boots", "grade": "Flawed"})
        self.assertEqual((again["sides"][0]["bots"][0]["mark"], lo2["weight"]), (4, 35))
        # Unwritten: Mk 0, Weight 10.
        plain = rosterfile.parse("[side]\nFaction = empire\n[bot]\nName = x\n[loadout]\nName = y\n")
        self.assertEqual(plain["sides"][0]["bots"][0]["mark"], 0)
        self.assertEqual(plain["sides"][0]["bots"][0]["loadouts"][0]["weight"], rosterfile.DEFAULT_WEIGHT)
        self.assertNotIn("Weight", rosterfile.serialize(plain))
        self.assertNotIn("Mk", rosterfile.serialize(plain))

    def test_refuses_what_it_cannot_read(self):
        for bad in ("[kit]\nName = x\n", "[weather]\n", "[side]\nFaction = empire\nWeight = 3\n",
                    "[side]\nFaction = empire\n[bot]\nName = a\n[loadout]\nWeapons = a Shiny\n"):
            with self.assertRaises(rosterfile.RosterFileError, msg=bad):
                rosterfile.parse(bad)
        with self.assertRaises(roster.Refused):
            roster.clean({"sides": [{"faction": "empire\n[rules]"}]})


class Bodies(unittest.TestCase):
    def test_species_choices(self):
        if not os.path.isdir(roster.SPECIES_DIR):
            self.skipTest("no exported species")
        opts = species.all_options(roster.SPECIES_DIR)
        human = opts["human_male"]
        self.assertTrue(any(s["name"] == "muscle" for s in human["sliders"]))
        self.assertTrue(human["hairs"] and human["colors"])
        for c in human["colors"]:
            self.assertTrue(all(len(x) == 7 and x[0] == "#" for x in c["swatches"]), c["variable"])
        body = species.random_body(human, random.Random(4), 50)
        self.assertEqual(body["height"], 50)
        self.assertTrue(all(0 <= v <= 100 for _, v in body["shape"]))


def lo_of(model, side, bot, i=0):
    return model["sides"][side]["bots"][bot]["loadouts"][i]


class Describe(unittest.TestCase):
    def setUp(self):
        self.old = rosterfile.parse(read_real())
        self.new = copy.deepcopy(self.old)

    def say(self):
        return describe.describe(self.old, self.new)

    def test_nothing(self):
        self.assertEqual(self.say(), ([], {}))

    def test_one_bot(self):
        b = self.new["sides"][1]["bots"][2]
        lo = b["loadouts"][1]
        lo["weapons"][0] = {"id": "wp_new_rifle", "grade": "Legendary"}
        lo["suit"] = ""
        lo["looks"] = ["look_chest"]
        changes, changed = self.say()
        who = "%s %s" % (describe._possessive(b["name"]), lo["name"])
        self.assertIn(who + " carries the Legendary wp_new_rifle in place of the %s" %
                      lo_of(self.old, 1, 2, 1)["weapons"][0]["id"], changes)
        self.assertIn(who + " shows its own body, out of the %s" % lo_of(self.old, 1, 2, 1)["suit"], changes)
        self.assertIn(who + " shows the look_chest", changes)
        self.assertEqual(changed, {"empire": [b["name"]]})

    def test_the_same_change_across_bots_is_said_once(self):
        old_id = lo_of(self.old, 2, 0)["shield"]["id"]
        n = 0
        for b in self.new["sides"][2]["bots"][:6]:
            for lo in b["loadouts"]:
                if lo["shield"]["id"] == old_id and lo["shield"]["grade"] != "Exceptional":
                    lo["shield"]["grade"] = "Exceptional"
                    n += 1
        changes, changed = self.say()
        self.assertEqual(len(changes), 1, changes)
        self.assertRegex(changes[0], r"^%d loadouts of \d Republic bots have their %s at Exceptional" % (n, old_id))
        self.assertEqual(len(changed["republic"]), len({c for c in changed["republic"]}))

    def test_renames(self):
        bots = self.new["sides"][0]["bots"]
        first, second = bots[0]["name"], bots[1]["name"]
        bots[0]["name"] = "Zed One"
        bots[1]["name"] = "Zed Two"
        bots[1]["loadouts"][0]["weapons"][0]["grade"] = "Flawed"  # renamed, and changed
        changes, changed = self.say()
        self.assertIn("%s is called Zed One now" % first, changes)
        self.assertIn("%s is called Zed Two now" % second, changes)
        self.assertTrue(any(c.startswith("Zed Two's ") and "at Flawed" in c for c in changes), changes)
        self.assertFalse(any("new bot" in c or "gone" in c for c in changes), changes)
        self.assertEqual(set(changed["rebellion"]), {"Zed One", "Zed Two"})

    def test_new_and_gone(self):
        s = self.new["sides"][3]
        gone = s["bots"].pop(0)["name"]
        nb = rosterfile.new_bot("OOM-0001")
        nb["loadouts"] = [rosterfile.new_loadout("x") for _ in range(5)]
        s["bots"].append(nb)
        changes, changed = self.say()
        self.assertIn("the Separatists has a new bot: OOM-0001", changes)
        self.assertIn("the Separatists' bot is gone: %s" % gone, changes)
        self.assertEqual(changed, {"separatists": ["OOM-0001"]})

    def test_mk_and_weights(self):
        bots = self.new["sides"][1]["bots"]
        for b in bots[:3]:
            b["mark"] = 6
        bots[5]["loadouts"][2]["weight"] = 0
        changes, changed = self.say()
        self.assertTrue(any(c.startswith("3 Empire bots' gear is Mk VI (was Mk 0)") for c in changes), changes)
        self.assertIn("%s %s weighs 0 (was 10)" % (describe._possessive(bots[5]["name"]), bots[5]["loadouts"][2]["name"]),
                      changes)
        self.assertEqual(len(changed["empire"]), 4)

    def test_message(self):
        self.assertEqual(describe.commit_message(["a", "b"]), "Bot roster: a; b.")


class Pictures(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.mkdtemp()
        self.saved = roster.THUMBS
        roster.THUMBS = self.dir

    def tearDown(self):
        roster.THUMBS = self.saved
        shutil.rmtree(self.dir, ignore_errors=True)

    def test_a_picture_a_look(self):
        b = rosterfile.new_bot("Kell")
        suited, bare, twin = (rosterfile.new_loadout(n) for n in "abc")
        suited["suit"] = "suit_all_pilot"
        b["loadouts"] = [suited, bare, twin]
        model = {"sides": [{"faction": "rebellion", "bots": [b]}]}
        dump = {"worn": {"Kell": ["override:characters/p.gltf", "armor/x_m.gltf", "armor/x_m.gltf"]},
                "appearance": {"Kell": '{"height":0.5}'}}
        pics, jobs = roster.pictures.plan(model, dump)
        keys = pics["Kell"]
        self.assertEqual(keys[0], "suit_all_pilot")
        self.assertTrue(keys[1].startswith("look_"))
        self.assertEqual(keys[1], keys[2])  # the same look, one picture
        self.assertEqual(set(jobs), {"suit_all_pilot", keys[1]})
        self.assertEqual(jobs[keys[1]], {"species": "human", "gender": "male", "appearance": '{"height":0.5}',
                                         "worn": "armor/x_m.gltf"})
        # Another body is another picture; one drawn isn't asked for again.
        b["height"] = 70
        dump["appearance"]["Kell"] = '{"height":0.7}'
        self.assertNotEqual(roster.pictures.plan(model, dump)[0]["Kell"][1], keys[1])
        open(os.path.join(self.dir, "suit_all_pilot.png"), "wb").close()
        self.assertNotIn("suit_all_pilot", roster.pictures.plan(model, dump)[1])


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

    def changed(self, grade="Legendary"):
        model = rosterfile.parse(self.text)
        model["sides"][0]["bots"][0]["loadouts"][0]["weapons"][0]["grade"] = grade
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
            f.write(self.changed("Flawed"))
        run("git", "commit", "-q", "-m", "other roster", "--", "game/items/bot_roster.ini", cwd=d)
        with self.assertRaises(roster.Refused) as e:
            roster.commit_roster(self.changed(), "x\n", self.blob)
        self.assertTrue(str(e.exception).startswith("CHANGED"))
        roster.commit_roster(self.changed(), "Bot roster: mine wins.\n", self.blob, force=True)
        self.assertEqual(rosterfile.parse(run("git", "show", "HEAD:game/items/bot_roster.ini", cwd=d))
                         ["sides"][0]["bots"][0]["loadouts"][0]["weapons"][0]["grade"], "Legendary")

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


class Civilians(unittest.TestCase):
    """The Civilians tab's edits and commit, on a throwaway repository with one
    planet (a hub and a town) and a stand-in town export."""
    GALAXY = "[planet]\nName = Testworld\nBake = ../imported_assets/terrain/testworld\nHub = hub.ini\n"
    HUB = ("[hub]\nName = Capital\nTown = town.ini\n\n[npc]\nName = Banker\nTemplate = object/mobile/shared_dressed_a.iff\n"
           "Position = 1 2\n\n[crowd]\nCount = 4\nArea = 0 0 9\nTemplate = object/mobile/shared_dressed_a.iff\n"
           "Template = object/mobile/shared_dressed_b.iff\n")
    TOWN = "[town]\nName = Outpost\n\n[npc]\nName = Guard\nTemplate = object/mobile/shared_dressed_b.iff\n"
    COLORS = {"palettes": {"palette/skin.pal": "ff0000" * 16, "palette/cloth.pal": "00ff00" * 4},
              "materials": {"a_body": {"MAIN": {"variable": "index_color_skin", "shared": True, "palette": "palette/skin.pal", "index": 2}},
                            "shirt_s01": {"MAIN": {"variable": "index_color_1", "shared": False, "palette": "palette/cloth.pal", "index": 1}}}}

    class NoPictures:
        why = None

        @staticmethod
        def ready(key):
            return True

        def request(self, jobs):
            pass

    def setUp(self):
        import json
        sys.path.insert(0, os.path.join(HERE, "..", "pond"))
        import civilians
        import inidraft
        self.civ_mod, self.inidraft = civilians, inidraft
        self.dir = tempfile.mkdtemp()
        d = self.dir
        run("git", "init", "-q", "-b", "main", cwd=d)
        run("git", "config", "user.name", "Tester", cwd=d)
        run("git", "config", "user.email", "t@example.invalid", cwd=d)
        run("git", "config", "core.autocrlf", "false", cwd=d)
        hubs = os.path.join(d, "game", "hubs")
        os.makedirs(hubs)
        for name, text in (("galaxy.ini", self.GALAXY), ("hub.ini", self.HUB), ("town.ini", self.TOWN),
                           ("people_looks.ini", "; fixed colours\n")):
            with open(os.path.join(hubs, name), "w", encoding="utf-8", newline="\n") as f:
                f.write(text)
        run("git", "add", ".", cwd=d)
        run("git", "commit", "-q", "-m", "start", cwd=d)
        terrain = os.path.join(d, "game", "imported_assets", "terrain")
        for planet, stems in (("testworld", ["dressed_a", "dressed_b"]), ("other", ["dressed_c"])):
            people = os.path.join(terrain, planet + "_city", "people")
            os.makedirs(people)
            for stem in stems:
                open(os.path.join(people, stem + ".gltf"), "w").close()
                with open(os.path.join(people, stem + ".colors.json"), "w") as f:
                    json.dump(self.COLORS, f)
        self.saved = (civilians.ROOT, civilians.GAME, civilians.TERRAIN, civilians.CHARACTERS, inidraft.ROOT)
        civilians.ROOT, civilians.GAME = d, os.path.join(d, "game")
        civilians.TERRAIN, civilians.CHARACTERS = terrain, os.path.join(d, "none")
        inidraft.ROOT = d
        self.civ = civilians.Civilians(d + "_state", None, self.NoPictures())

    def tearDown(self):
        c = self.civ_mod
        c.ROOT, c.GAME, c.TERRAIN, c.CHARACTERS, self.inidraft.ROOT = self.saved
        shutil.rmtree(self.dir, ignore_errors=True)
        shutil.rmtree(self.dir + "_state", ignore_errors=True)

    def state(self):
        self.civ.fresh()
        return self.civ.state("testworld")

    def edit(self, **b):
        self.civ.fresh()
        return self.civ.edit(b)

    def test_who_wears_what(self):
        st = self.state()
        self.assertEqual([w["id"] for w in st["worlds"]], ["testworld"])
        self.assertEqual([(n["name"], n["town"]) for n in st["npcs"]], [("Banker", "Capital"), ("Guard", "Outpost")])
        self.assertEqual(len(st["crowds"]), 1)
        self.assertEqual(set(st["models"]), {"object/mobile/shared_dressed_a.iff", "object/mobile/shared_dressed_b.iff"})
        self.assertEqual(st["models"]["object/mobile/shared_dressed_a.iff"]["label"], "A")

    def test_change_an_npcs_look_from_another_export(self):
        st = self.state()
        guard = st["npcs"][1]
        st = self.edit(op="npc", f=guard["f"], l=guard["l"], t="object/mobile/shared_dressed_c.iff", rev=st["revs"][guard["f"]])
        self.assertEqual(st["npcs"][1]["t"], "object/mobile/shared_dressed_c.iff")
        self.assertFalse(st["models"]["object/mobile/shared_dressed_c.iff"]["own"])  # drawn from "other"'s export
        self.assertTrue(st["models"]["object/mobile/shared_dressed_c.iff"]["drawn"])
        self.assertEqual(st["drafts"]["changes"], ["Outpost's Guard is C (was B)"])
        with self.assertRaises(self.inidraft.Refused):  # no model for it anywhere
            self.edit(op="npc", f=guard["f"], l=guard["l"], t="object/mobile/shared_nothing.iff", rev=None)

    def test_crowds(self):
        st = self.state()
        c = st["crowds"][0]
        st = self.edit(op="crowd_add", f=c["f"], l=c["l"], t="object/mobile/shared_dressed_c.iff", rev=st["revs"][c["f"]])
        self.assertEqual([t for t, _ in st["crowds"][0]["t"]][-1], "object/mobile/shared_dressed_c.iff")
        c = st["crowds"][0]
        st = self.edit(op="crowd_remove", f=c["f"], l=c["l"], i=c["t"][0][1], rev=st["revs"][c["f"]])
        self.assertEqual([t for t, _ in st["crowds"][0]["t"]], ["object/mobile/shared_dressed_b.iff", "object/mobile/shared_dressed_c.iff"])
        self.assertIn("Capital's crowd: + C, - A", st["drafts"]["changes"])

    def test_replace_everywhere(self):
        st = self.edit(op="replace", planet="testworld", **{"from": "object/mobile/shared_dressed_b.iff"}, t="object/mobile/shared_dressed_a.iff")
        self.assertEqual([n["t"] for n in st["npcs"]], ["object/mobile/shared_dressed_a.iff"] * 2)
        self.assertEqual([t for t, _ in st["crowds"][0]["t"]], ["object/mobile/shared_dressed_a.iff"])  # not twice

    def test_fixed_colours(self):
        t = "object/mobile/shared_dressed_a.iff"
        self.civ.fresh()
        m = self.civ.model("testworld", t)
        self.assertEqual([v["key"] for v in m["vars"]], ["index_color_skin", "shirt_s01/index_color_1"])
        self.assertTrue(m["vars"][0]["varies"])
        self.assertFalse(m["vars"][1]["varies"])  # 4 entries: never rolled
        st = self.state()
        st = self.edit(op="colors", planet="testworld", t=t, colors={"index_color_skin": 5, "shirt_s01/index_color_1": 3},
                       rev=st["revs"]["game/hubs/people_looks.ini"])
        self.assertEqual(st["fixed"][t], {"index_color_skin": 5, "shirt_s01/index_color_1": 3})
        text = self.civ.drafts.load()["game/hubs/people_looks.ini"]["text"]
        self.assertIn("[people_look]\nPlanet = testworld\nTemplate = %s\nColors = index_color_skin=5 shirt_s01/index_color_1=3" % t, text)
        st = self.edit(op="colors", planet="testworld", t=t, colors={})
        self.assertEqual(st["fixed"][t], {})
        self.assertEqual(st["drafts"]["files"], [])  # back as committed: no draft

    def test_commit(self):
        st = self.state()
        guard = st["npcs"][1]
        self.edit(op="npc", f=guard["f"], l=guard["l"], t="object/mobile/shared_dressed_a.iff", rev=st["revs"][guard["f"]])
        self.civ.fresh()
        st = self.civ.commit("", "testworld")
        self.assertEqual(run("git", "log", "-1", "--format=%s", cwd=self.dir), "Civilians: Outpost's Guard is A (was B).")
        self.assertEqual(run("git", "diff", "--name-only", "HEAD~1", "HEAD", cwd=self.dir), "game/hubs/town.ini")
        self.assertTrue(st["unchecked"])
        self.assertEqual(st["drafts"]["files"], [])


if __name__ == "__main__":
    unittest.main()
