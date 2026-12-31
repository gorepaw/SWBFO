"""Tests for the companion fields derive.py works out (docs/COMPANIONS.md, Phase 7), shared by the Data
Pond and the wiki.

  python -I tools/pond/derive_test.py

Reads game/professions/specialists.ini with the pond's reader and a small stand-in for what
swbfo_wiki_export's "companions" block says; the real numbers come from the core.
"""
import json
import os
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import derive  # noqa: E402
import pond  # noqa: E402

GAME = os.path.join(HERE, "..", "..", "game")


def records():
    rel = "professions/specialists.ini"
    with open(os.path.join(GAME, rel), encoding="utf-8") as f:
        doc, raw = pond.parse_text(rel, f.read())
    with open(os.path.join(GAME, "professions", "professions.ini"), encoding="utf-8") as f:
        pdoc, praw = pond.parse_text("professions/professions.ini", f.read())
    recs = pond.finish(rel, "game", doc, raw, []) + pond.finish("professions/professions.ini", "game", pdoc, praw, [])
    for r in recs:
        r["p"] = None
    return recs


def at(health, damage, rate=1.0, healing=25):
    return {"health": health, "damage": damage, "healing": healing, "rate": rate, "speed": 5, "mitigation": 0}


class CompanionFields(unittest.TestCase):
    def setUp(self):
        derive.COMPANIONS.clear()
        derive.COMPANIONS.update({
            "templates": {
                "worrt": {"kind": "creature", "role": "combat", "tactical": True,
                          "at": {"0": at(160, 12, 2 / 3), "5": at(240, 18, 2 / 3), "10": at(320, 24, 2 / 3)}},
                "droid_r2": {"kind": "droid", "role": "support", "tactical": True,
                             "at": {"0": at(260, 0, 1 / 3), "5": at(390, 0, 1 / 3, 37.5), "10": at(520, 0, 1 / 3, 50)}},
            },
            "perks": [{"id": "cp_ferocity", "mark": 1, "column": 0, "behavior": "none"},
                      {"id": "cp_signature", "mark": 3, "column": 0, "behavior": "signature"}],
        })
        self.recs = records()
        self.schema = derive.derive(self.recs)
        self.by_id = {(r["k"], r["i"]): r for r in self.recs if r["i"]}

    def test_template_stats_by_mk(self):
        x = self.by_id[("companion", "worrt")]["x"]
        self.assertEqual((x["Dps"], x["DpsV"], x["DpsX"]), (8.0, 12.0, 16.0))
        self.assertEqual((x["HealthV"], x["HealthX"]), (240, 320))
        self.assertEqual((x["Job"], x["Handler"], x["Tactical"]), ("Fights", "Creature Handler", "yes"))

    def test_support_droid_shows_healing_not_damage(self):
        x = self.by_id[("companion", "droid_r2")]["x"]
        self.assertEqual((x["Job"], x["Handler"]), ("Heals", "Droid Operations"))
        self.assertEqual((x["Pulse"], x["PulseV"], x["PulseX"]), (25, 37.5, 50))
        self.assertNotIn("Dps", x)

    def test_every_template_has_a_job_and_handler(self):
        for r in self.recs:
            if r["k"] == "companion":
                self.assertIn(r["x"]["Job"], ("Fights", "Scouts", "Heals"))
                self.assertIn(r["x"]["Handler"], ("Creature Handler", "Droid Operations"))

    def test_augment_effects_in_words(self):
        self.assertEqual(self.by_id[("companion_augment", "caug_thickened_hide")]["x"]["Effects"],
                         ["-6% speed", "+6 points mitigation"])
        self.assertEqual(self.by_id[("companion_augment", "caug_adrenal_graft")]["x"]["Effects"],
                         ["-5% health", "+6% attack rate"])
        self.assertIn("its hits are bio damage", self.by_id[("companion_augment", "caug_venom_sac")]["x"]["Effects"])

    def test_every_augment_and_perk_has_effects_or_a_behavior(self):
        for r in self.recs:
            if r["k"] == "companion_augment":
                self.assertTrue(r["x"]["Effects"], r["n"])
        self.assertEqual(sum(1 for r in self.recs if r["k"] == "companion_perk"), 30)

    def test_perk_mk_theme_and_behavior(self):
        x = self.by_id[("companion_perk", "cp_ferocity")]["x"]
        self.assertEqual((x["MkName"], x["Theme"], x["Automatic"]), ("Mk I", "Assault", "no"))
        x = self.by_id[("companion_perk", "cp_signature")]["x"]
        self.assertEqual((x["MkName"], x["Automatic"]), ("Mk III", "yes"))
        self.assertEqual(self.by_id[("companion_perk", "cp_fleet")]["x"]["Effects"],
                         ["+8% speed", "sprint lasts 25% longer"])

    def test_schema_for_the_new_kinds(self):
        kinds = self.schema["kinds"]
        self.assertEqual(kinds["companion_perk"]["facets"], ["Mk", "Theme", "Automatic"])
        self.assertEqual(kinds["companion_augment"]["facets"], ["Fits", "Profession", "Level"])
        self.assertEqual(kinds["companion_perk"]["fields"]["Mk"]["t"], "num")
        self.assertEqual(kinds["companion_perk"]["fields"]["Support"]["t"], "text")
        self.assertIn("Dps", kinds["companion"]["fields"])
        for f in ("Job", "HealthX", "DpsX", "Pulse"):
            self.assertIn(f, self.schema["labels"] if f in self.schema["labels"] else kinds["companion"]["fields"])

    def test_without_an_export_the_stat_fields_are_missing_but_the_rest_stands(self):
        derive.COMPANIONS.clear()
        recs = records()
        derive.derive(recs)
        x = next(r for r in recs if r["k"] == "companion" and r["i"] == "worrt")["x"]
        self.assertNotIn("DpsX", x)
        self.assertEqual((x["Job"], x["Tactical"]), ("Fights", "yes"))


class FoesInTheGame(unittest.TestCase):
    """The export's "spawns" block on a stand-in: the real numbers come from the core."""

    def setUp(self):
        derive.SPAWNS[:] = [{
            "place": "Naboo", "instance": False,
            "camps": [{"name": "Hideout", "members": {"thug": [5, 3], "chief": [1, 0]}},
                      {"name": "Hideout", "members": {"thug": [5, 3]}}],
            "lairs": [{"type": "bantha", "count": 10, "alphas": 6}],
            "types": {"thug": {"health": 300, "xp": 90, "miniboss": False},
                      "bantha": {"health": 900, "xp": 50, "miniboss": False},
                      "chief": {"health": 1600, "xp": 600, "miniboss": True, "damage": 1.25,
                                "signature": "miniboss_barrage"}},
        }]
        self.recs = []
        for kind, i, health, xp in (("bandit_type", "thug", "300", "90"), ("bandit_type", "chief", "600", "200"),
                                    ("creature_type", "bantha", "900", "50")):
            self.recs.append({"k": kind, "i": i, "n": i, "p": "Naboo", "f": "hubs/naboo_spawns.ini", "c": None,
                              "key": i, "v": [["Id", i], ["Health", health], ["Xp", xp]]})
        derive.derive(self.recs)
        self.thug, self.chief, self.bantha = self.recs

    def tearDown(self):
        derive.SPAWNS[:] = []

    def test_a_miniboss_shows_what_it_has_in_the_game(self):
        x = self.chief["x"]
        self.assertEqual((x["Miniboss"], x["Boss"], x["GameHealth"], x["GameXp"]), ("yes", "yes", 1600, 600))
        self.assertIn(x["SignatureAttack"], x["SpecialAttacks"])

    def test_the_file_figure_stands_where_the_game_agrees(self):
        self.assertEqual(self.thug["x"]["Miniboss"], "no")
        self.assertNotIn("GameHealth", self.thug["x"])

    def test_camps_and_lairs_at_their_sizes(self):
        self.assertEqual(self.thug["game"]["Naboo"]["camps"], ["2 × Hideout: 5 (3 veterans)"])
        self.assertEqual(self.bantha["game"]["Naboo"]["lairs"], "1 lair of 10, 6 Alphas")


class CombatBlock(unittest.TestCase):
    def test_load_stats_keeps_the_combat_block(self):
        doc = {"combat": {"rules": [{"topic": "level", "text": "x"}], "levels": [{"level": 1, "dealt": 1, "taken": 1, "guns": 1}],
                          "gap": [[0, 1]], "reference": 10, "step": 0.05, "floor": 0.1}}
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, "export.json")
            with open(path, "w", encoding="utf-8") as f:
                json.dump(doc, f)
            derive.load_stats(path=path)
            self.assertEqual(derive.COMBAT["reference"], 10)
            self.assertEqual(derive.COMBAT["rules"][0]["topic"], "level")
            derive.load_stats(path=path)  # (and replaces, not adds)
            self.assertEqual(len(derive.COMBAT["levels"]), 1)


if __name__ == "__main__":
    unittest.main()
