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


def put(side, lo, slot, iid, grade=""):
    """`slot` of a bot's loadout made `iid` at `grade`, as the page does it: its
    own only where it differs from its named loadout's."""
    kit = rosterfile.kit_of(side, lo["name"])
    own = dict(lo.get("own") or {})
    own[slot] = {"id": iid, "grade": grade}
    lo["own"] = rosterfile.normalize(kit, own)


def built(side, lo):
    return rosterfile.resolved(side, lo)[0]


class FileModel(unittest.TestCase):
    def test_round_trip(self):
        text = read_real()
        self.assertEqual(rosterfile.serialize(rosterfile.parse(text)), text)

    def test_every_bot_written_out(self):
        model = rosterfile.parse(read_real())
        self.assertEqual([s["faction"] for s in model["sides"]], ["rebellion", "empire", "republic", "separatists"])
        for s in model["sides"]:
            self.assertGreaterEqual(len(s["bots"]), 100, s["faction"])
            self.assertTrue(s["kits"], s["faction"])
            names = [k["name"] for k in s["kits"]]
            self.assertEqual(len(names), len(set(names)), s["faction"])
            for b in s["bots"]:
                self.assertEqual(len(b["loadouts"]), 5, b["name"])
                self.assertTrue(all(built(s, lo)["primary"]["id"] for lo in b["loadouts"]), b["name"])
        self.assertTrue(model["header"][0].startswith("; The bots"))
        # Every side but the droids has bodies to show without a suit.
        for s in model["sides"][:3]:
            self.assertTrue(all(b["shape"] and b["colors"] for b in s["bots"]), s["faction"])

    def test_a_bot_and_its_grades(self):
        model = {"header": [], "sides": [{"comment": [], "faction": "empire", "fallback": "x.gltf", "kits": [],
                                          "bots": []}]}
        b = rosterfile.new_bot("Kell Dorne")
        b.update(height=61, shape=[["muscle", 70]], colors=[["index_color_skin", 3]], hair="hum_m_hair_s01",
                 every_battle=True, mark=4)
        lo = rosterfile.new_loadout("Rifleman")
        lo["weight"] = 35
        lo["own"] = {"primary": rosterfile.new_item("wp_rifle_e11", "Fine"),
                     "sidearm": rosterfile.new_item("wp_pistol_dl44"),
                     "shield": rosterfile.new_item("psg_mark2_kinetic", "Legendary"),
                     "helmet": rosterfile.new_item("armor_helmet", "Standard"),
                     "boots": rosterfile.new_item("armor_boots", "Flawed"),
                     "look.chest": rosterfile.new_item("look_chest")}
        b["loadouts"] = [lo]
        model["sides"][0]["bots"].append(b)
        text = rosterfile.serialize(model)
        self.assertIn("[bot]\nName = Kell Dorne\nSpecies = human\nGender = male\nHeight = 61\nShape = muscle 70\n"
                      "Colors = index_color_skin 3\nHair = hum_m_hair_s01\nMk = 4\nEveryBattle = yes\n\n[loadout]\n"
                      "Name = Rifleman\nWeight = 35\nPrimary = wp_rifle_e11 Fine\nSidearm = wp_pistol_dl44\n"
                      "Shield = psg_mark2_kinetic Legendary\nHelmet = armor_helmet\nBoots = armor_boots Flawed\n"
                      "Look = chest look_chest\n", text)
        again = rosterfile.parse(text)
        self.assertEqual(rosterfile.serialize(again), text)
        side = again["sides"][0]
        lo2 = side["bots"][0]["loadouts"][0]
        r = built(side, lo2)
        self.assertEqual(r["primary"], {"id": "wp_rifle_e11", "grade": "Fine"})
        self.assertEqual(r["secondary"]["id"], "")
        self.assertEqual(r["boots"], {"id": "armor_boots", "grade": "Flawed"})
        self.assertEqual(r["helmet"], {"id": "armor_helmet", "grade": ""})
        self.assertEqual(r["look.chest"]["id"], "look_chest")
        self.assertEqual((side["bots"][0]["mark"], lo2["weight"]), (4, 35))
        # Unwritten: Mk 0, Weight 10.
        plain = rosterfile.parse("[side]\nFaction = empire\n[bot]\nName = x\n[loadout]\nName = y\n")
        self.assertEqual(plain["sides"][0]["bots"][0]["mark"], 0)
        self.assertEqual(plain["sides"][0]["bots"][0]["loadouts"][0]["weight"], rosterfile.DEFAULT_WEIGHT)
        self.assertNotIn("Weight", rosterfile.serialize(plain))
        self.assertNotIn("Mk", rosterfile.serialize(plain))

    def test_named_loadouts(self):
        text = ("[side]\nFaction = empire\n\n"
                "; the usual\n[kit]\nName = Trooper\nPrimary = wp_e11\nSidearm = wp_se14 Fine\nHelmet = hat\n"
                "Chest = vest Flawed\nSuit = suit_st\nLook = chest look_vest\n\n"
                "[bot]\nName = TK-1\nSpecies = human\nGender = male\nHeight = 50\n\n"
                "[loadout]\nName = Trooper\n\n"                      # all the kit's
                "[loadout]\nName = Trooper\nWeight = 3\nPrimary = Legendary\nSidearm = none\nHelmet = cap Fine\n"
                "Suit = none\nLook = chest none, boots look_boots\n\n"
                "[loadout]\nName = Alone\nPrimary = wp_dlt19\n")    # no such kit: its own alone
        m = rosterfile.parse(text)
        self.assertEqual(rosterfile.serialize(m), text)
        s = m["sides"][0]
        self.assertEqual([k["name"] for k in s["kits"]], ["Trooper"])
        self.assertEqual(s["kits"][0]["comment"], ["; the usual"])
        a, b, c = (built(s, lo) for lo in s["bots"][0]["loadouts"])
        self.assertEqual(a["primary"], {"id": "wp_e11", "grade": ""})
        self.assertEqual(a["sidearm"], {"id": "wp_se14", "grade": "Fine"})
        self.assertEqual((a["chest"], a["suit"]["id"], a["look.chest"]["id"]), ({"id": "vest", "grade": "Flawed"},
                                                                                "suit_st", "look_vest"))
        self.assertEqual(b["primary"], {"id": "wp_e11", "grade": "Legendary"})  # a grade alone: the kit's item
        self.assertEqual((b["sidearm"]["id"], b["suit"]["id"], b["look.chest"]["id"]), ("", "", ""))
        self.assertEqual(b["helmet"], {"id": "cap", "grade": "Fine"})
        self.assertEqual((b["chest"], b["look.boots"]["id"]), ({"id": "vest", "grade": "Flawed"}, "look_boots"))
        self.assertEqual((c["primary"]["id"], c["sidearm"]["id"], c["helmet"]["id"]), ("wp_dlt19", "", ""))
        # A kit's change is every loadout's that is it, but for what they own.
        s["kits"][0]["own"]["primary"] = {"id": "wp_t21", "grade": ""}
        self.assertEqual(built(s, s["bots"][0]["loadouts"][0])["primary"]["id"], "wp_t21")
        self.assertEqual(built(s, s["bots"][0]["loadouts"][1])["primary"], {"id": "wp_t21", "grade": "Legendary"})
        # A loadout's own only where it differs from its kit's.
        lo = s["bots"][0]["loadouts"][0]
        put(s, lo, "primary", "wp_t21", "")
        put(s, lo, "chest", "vest", "Fine")
        put(s, lo, "helmet", "", "")
        self.assertEqual(lo["own"], {"chest": {"grade": "Fine"}, "helmet": {"id": "", "grade": ""}})
        # Standing alone with the same gear.
        lo["own"] = rosterfile.materialize(s["kits"][0], lo)
        self.assertEqual(rosterfile.resolve(None, lo), rosterfile.resolve(s["kits"][0], {"own": {
            "chest": {"grade": "Fine"}, "helmet": {"id": "", "grade": ""}}}))

    def test_refuses_what_it_cannot_read(self):
        for bad in ("[kit]\nName = x\n", "[weather]\n", "[side]\nFaction = empire\nWeight = 3\n",
                    "[side]\nFaction = empire\n[kit]\nName = x\nWeight = 3\n",
                    "[side]\nFaction = empire\n[kit]\nName = x\n[loadout]\nName = y\n",
                    "[side]\nFaction = empire\n[bot]\nName = a\n[loadout]\nPrimary = a Shiny\n",
                    "[side]\nFaction = empire\n[bot]\nName = a\n[loadout]\nPrimary = a Fine b\n",
                    "[side]\nFaction = empire\n[bot]\nName = a\n[loadout]\nSuit = s Fine\n",
                    "[side]\nFaction = empire\n[bot]\nName = a\n[loadout]\nLook = look_x\n",
                    "[side]\nFaction = empire\n[bot]\nName = a\n[loadout]\nLook = hat look_x\n",
                    "[side]\nFaction = empire\n[bot]\nName = a\n[loadout]\nArmor = armor_helmet\n"):
            with self.assertRaises(rosterfile.RosterFileError, msg=bad):
                rosterfile.parse(bad)
        with self.assertRaises(roster.Refused):
            roster.clean({"sides": [{"faction": "empire\n[rules]"}]})

    def test_reads_the_old_form(self):
        # Older commits wrote Weapons, a list of Armor and untagged looks; the
        # catalog says each piece's slot.
        slots = {"armor_helmet": "helmet", "armor_boots": "boots", "look_chest": "chest"}
        m = rosterfile.parse("[side]\nFaction = empire\n[bot]\nName = a\n[loadout]\nName = y\n"
                             "Weapons = wp_e11 Fine, none, wp_det\nArmor = armor_helmet, armor_boots Flawed\n"
                             "Look = look_chest\n", slots.get)
        r = built(m["sides"][0], m["sides"][0]["bots"][0]["loadouts"][0])
        self.assertEqual((r["primary"], r["sidearm"]["id"], r["secondary"]["id"]),
                         ({"id": "wp_e11", "grade": "Fine"}, "", "wp_det"))
        self.assertEqual((r["helmet"]["id"], r["boots"], r["look.chest"]["id"]),
                         ("armor_helmet", {"id": "armor_boots", "grade": "Flawed"}, "look_chest"))
        self.assertIn("Helmet = armor_helmet\n", rosterfile.serialize(m))


    def test_upgrades_an_old_draft(self):
        # A draft saved by the editor before named loadouts, its gear in lists.
        slots = {"armor_helmet": "helmet", "look_chest": "chest"}
        lo = {"comment": [], "name": "Rifleman", "weight": 7,
              "weapons": [{"id": "wp_e11", "grade": "Fine"}, {"id": "", "grade": ""}, {"id": "wp_det", "grade": ""}],
              "shield": {"id": "psg_k", "grade": "Standard"}, "armor": [{"id": "armor_helmet", "grade": "Flawed"}],
              "suit": "suit_st", "looks": ["look_chest"]}
        m = rosterfile.upgrade({"sides": [{"faction": "empire", "bots": [{"name": "a", "loadouts": [lo]}]}]}, slots.get)
        self.assertEqual(m["sides"][0]["kits"], [])
        self.assertEqual(lo, {"comment": [], "name": "Rifleman", "weight": 7, "own": {
            "primary": {"id": "wp_e11", "grade": "Fine"}, "secondary": {"id": "wp_det", "grade": ""},
            "shield": {"id": "psg_k", "grade": ""}, "helmet": {"id": "armor_helmet", "grade": "Flawed"},
            "suit": {"id": "suit_st", "grade": ""}, "look.chest": {"id": "look_chest", "grade": ""}}})
        again = copy.deepcopy(m)
        self.assertEqual(rosterfile.upgrade(again, slots.get), m)  # today's shape: left as it is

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
        self.assertEqual(self.say(), ([], {}, {}))

    def test_one_bot(self):
        s = self.new["sides"][1]
        b = s["bots"][2]
        lo = b["loadouts"][1]
        was = built(self.old["sides"][1], lo_of(self.old, 1, 2, 1))
        self.assertTrue(was["suit"]["id"])
        put(s, lo, "primary", "wp_new_rifle", "Legendary")
        put(s, lo, "suit", "")
        put(s, lo, "look.chest", "look_chest")
        changes, changed, kits = self.say()
        who = "%s %s" % (describe._possessive(b["name"]), lo["name"])
        self.assertIn(who + " carries the Legendary wp_new_rifle in place of the %s" % was["primary"]["id"], changes)
        self.assertIn(who + " shows its own body, out of the %s" % was["suit"]["id"], changes)
        self.assertIn(who + " shows the look_chest", changes)
        self.assertEqual(len(changes), 3, changes)
        self.assertEqual((changed, kits), ({"empire": [b["name"]]}, {}))

    def test_the_same_change_across_bots_is_said_once(self):
        s = self.new["sides"][2]
        old_id = built(s, s["bots"][0]["loadouts"][0])["shield"]["id"]
        n = 0
        for b in s["bots"][:6]:
            for lo in b["loadouts"]:
                r = built(s, lo)["shield"]
                if r["id"] == old_id and r["grade"] != "Exceptional":
                    put(s, lo, "shield", old_id, "Exceptional")
                    n += 1
        changes, changed, _ = self.say()
        self.assertEqual(len(changes), 1, changes)
        self.assertRegex(changes[0], r"^%d loadouts of \d Republic bots have their %s at Exceptional" % (n, old_id))
        self.assertEqual(len(changed["republic"]), len({c for c in changed["republic"]}))

    def test_renames(self):
        side = self.new["sides"][0]
        bots = side["bots"]
        first, second = bots[0]["name"], bots[1]["name"]
        bots[0]["name"] = "Zed One"
        bots[1]["name"] = "Zed Two"
        lo = bots[1]["loadouts"][0]
        put(side, lo, "primary", built(side, lo)["primary"]["id"], "Flawed")  # renamed, and changed
        changes, changed, _ = self.say()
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
        changes, changed, _ = self.say()
        self.assertIn("the Separatists has a new bot: OOM-0001", changes)
        self.assertIn("the Separatists' bot is gone: %s" % gone, changes)
        self.assertEqual(changed, {"separatists": ["OOM-0001"]})

    def test_mk_and_weights(self):
        bots = self.new["sides"][1]["bots"]
        for b in bots[:3]:
            b["mark"] = 6
        bots[5]["loadouts"][2]["weight"] = 0
        changes, changed, _ = self.say()
        self.assertTrue(any(c.startswith("3 Empire bots' gear is Mk VI (was Mk 0)") for c in changes), changes)
        self.assertIn("%s %s weighs 0 (was 10)" % (describe._possessive(bots[5]["name"]), bots[5]["loadouts"][2]["name"]),
                      changes)
        self.assertEqual(len(changed["empire"]), 4)

    def test_a_named_loadout_changed_is_said_once(self):
        s = self.new["sides"][1]
        kit = s["kits"][0]
        users = [b["name"] for b in s["bots"] if any(lo["name"] == kit["name"] for lo in b["loadouts"])]
        self.assertTrue(users)
        was = kit["own"]["primary"]["id"]
        kit["own"]["primary"] = {"id": "wp_new_rifle", "grade": ""}
        kit["own"]["back"] = {"id": "armor_pack", "grade": "Fine"}
        changes, changed, kits = self.say()
        self.assertEqual(changes, ["the Empire's %s loadout carries the wp_new_rifle in place of the %s" % (kit["name"], was),
                                   "the Empire's %s loadout wears the Fine armor_pack" % kit["name"]])
        self.assertEqual((changed, kits), ({}, {"empire": [kit["name"]]}))

    def test_a_named_loadout_renamed(self):
        s = self.new["sides"][1]
        kit = s["kits"][1]
        old = kit["name"]
        n = 0
        for b in s["bots"]:
            for lo in b["loadouts"]:
                if lo["name"] == old:
                    lo["name"] = "Trooper Mk 2"
                    n += 1
        self.assertTrue(n)
        kit["name"] = "Trooper Mk 2"
        changes, changed, kits = self.say()
        self.assertEqual(changes, ["the Empire's %s loadout is called Trooper Mk 2 now" % old])
        self.assertEqual(kits, {"empire": ["Trooper Mk 2"]})
        # Renamed and changed: the gear is said too, under the new name.
        kit["own"]["primary"] = {"id": "wp_new_rifle", "grade": ""}
        changes, _, _ = self.say()
        self.assertEqual(len(changes), 2, changes)
        self.assertTrue(changes[1].startswith("the Empire's Trooper Mk 2 loadout carries the wp_new_rifle"), changes)
        # Renamed, then a bot's loadout given another: still a rename, and that
        # bot's move said on its own.
        b = next(b for b in s["bots"] if any(lo["name"] == "Trooper Mk 2" for lo in b["loadouts"]))
        i = next(i for i, lo in enumerate(b["loadouts"]) if lo["name"] == "Trooper Mk 2")
        b["loadouts"][i]["name"] = s["kits"][0]["name"]
        changes, _, _ = self.say()
        self.assertEqual(changes[0], "the Empire's %s loadout is called Trooper Mk 2 now" % old)
        self.assertIn("%s loadout %d is the %s now (was the %s)" % (describe._possessive(b["name"]), i + 1,
                                                                    s["kits"][0]["name"], old), changes)

    def test_new_and_gone_named_loadouts(self):
        s = self.new["sides"][2]
        k = rosterfile.new_kit("Pathfinder")
        k["own"]["primary"] = {"id": "wp_dc15", "grade": ""}
        s["kits"].append(k)
        gone = s["kits"].pop(0)
        # Its bots' loadouts keep its gear, each standing alone (the page's delete).
        users = 0
        for b in s["bots"]:
            for lo in b["loadouts"]:
                if lo["name"] == gone["name"]:
                    lo["own"] = rosterfile.materialize(gone, lo)
                    users += 1
        self.assertTrue(users)
        changes, changed, kits = self.say()
        self.assertIn("the Republic has a new loadout: Pathfinder", changes)
        self.assertIn("the Republic's %s loadout is gone" % gone["name"], changes)
        self.assertEqual(len(changes), 2, changes)  # the bots' gear is as it was
        self.assertEqual((changed, kits), ({}, {"republic": ["Pathfinder"]}))

    def test_a_bot_given_another_named_loadout(self):
        s = self.new["sides"][1]
        b = s["bots"][4]
        lo = b["loadouts"][0]
        was = lo["name"]
        other = next(k["name"] for k in s["kits"] if k["name"] != was)
        suit = built(s, lo)["suit"]["id"]
        lo["name"] = other
        lo["own"] = {"suit": {"id": suit, "grade": ""}}  # as the page reassigns it, near enough
        changes, changed, _ = self.say()
        self.assertIn("%s loadout 1 is the %s now (was the %s)" % (describe._possessive(b["name"]), other, was), changes)
        self.assertEqual(changed, {"empire": [b["name"]]})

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
        suited, bare, twin, pilot = (rosterfile.new_loadout(n) for n in ("a", "b", "c", "Pilot"))
        suited["own"]["suit"] = rosterfile.new_item("suit_all_pilot")
        b["loadouts"] = [suited, bare, twin, pilot]
        kit = rosterfile.new_kit("Pilot")
        kit["own"]["suit"] = rosterfile.new_item("suit_rebel_pilot")
        model = {"sides": [{"faction": "rebellion", "kits": [kit], "bots": [b]}]}
        dump = {"worn": {"Kell": ["override:characters/p.gltf", "armor/x_m.gltf", "armor/x_m.gltf",
                                  "override:characters/q.gltf"]},
                "appearance": {"Kell": '{"height":0.5}'},
                "kit_worn": {"rebellion": {"Pilot": "override:characters/q.gltf"}}}
        pics, kit_pics, jobs = roster.pictures.plan(model, dump)
        keys = pics["Kell"]
        self.assertEqual(keys[0], "suit_all_pilot")
        self.assertTrue(keys[1].startswith("look_"))
        self.assertEqual(keys[1], keys[2])  # the same look, one picture
        self.assertEqual(keys[3], "suit_rebel_pilot")  # its named loadout's suit
        self.assertEqual(kit_pics, {"rebellion": {"Pilot": "suit_rebel_pilot"}})
        self.assertEqual(set(jobs), {"suit_all_pilot", "suit_rebel_pilot", keys[1]})
        self.assertEqual(jobs[keys[1]], {"species": "human", "gender": "male", "appearance": '{"height":0.5}',
                                         "worn": "armor/x_m.gltf"})
        # Another body is another picture; one drawn isn't asked for again.
        b["height"] = 70
        dump["appearance"]["Kell"] = '{"height":0.7}'
        self.assertNotEqual(roster.pictures.plan(model, dump)[0]["Kell"][1], keys[1])
        open(os.path.join(self.dir, "suit_all_pilot.png"), "wb").close()
        self.assertNotIn("suit_all_pilot", roster.pictures.plan(model, dump)[2])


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
        side = model["sides"][0]
        lo = side["bots"][0]["loadouts"][0]
        put(side, lo, "primary", built(side, lo)["primary"]["id"], grade)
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
        side = rosterfile.parse(run("git", "show", "HEAD:game/items/bot_roster.ini", cwd=d))["sides"][0]
        self.assertEqual(built(side, side["bots"][0]["loadouts"][0])["primary"]["grade"], "Legendary")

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
