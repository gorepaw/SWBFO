"""The placement gate reads every audit's fault lines into stable keys
(planet, mode, kind, what: never coordinates or counts), merges a planet's
per-town people runs, and fails only on keys seen more often than the
baseline has them.

  python -I tools/test/placement_gate_test.py

Reads no game data but the hub files (towns_of).
"""
import collections
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import placement_gate as g  # noqa: E402


def keys(planet, mode, out):
    total, found, ran = g.parse(planet, mode, out)
    return total, [k for k, _ in found], ran


class Parse(unittest.TestCase):
    def test_people(self):
        out = ("Tatooine (Mos Eisley): 517 people, 210 terminals, 7 towns\n"
               "  UNREACHABLE Hermit at -4489 -2262 (out in the country, 3000 m from Bestine): shut in\n"
               "  UNREACHABLE Rebel Mission Terminal at 10 20 (Dearic): closest 4.1 m away at 11.0 22.0\n"
               "2 unreachable\n")
        total, k, ran = keys("Tatooine", "people", out)
        self.assertTrue(ran)
        self.assertEqual(total, 2)
        self.assertEqual(k, ["Tatooine | people | UNREACHABLE | Hermit",
                             "Tatooine | people | UNREACHABLE | Rebel Mission Terminal"])

    def test_quests_keep_step_numbers_and_skip_notes(self):
        out = ("Naboo (Theed): 213 people, 185 terminals, 6 towns\n"
               "  SHUT IN legacy_3_bring_terror step 4 (Biochemical Bomb) at -4522 3646 (height 11.0)\n"
               "  (over it) col_ml_recon/10 step 1 (Fusion Generator) at -124 -1604: a floor 3.0 m over it\n"
               "  384 spots checked\n"
               "1 unreachable\n")
        total, k, _ = keys("Naboo", "--quests", out)
        self.assertEqual(total, 1)
        self.assertEqual(k, ["Naboo | --quests | SHUT IN | legacy_3_bring_terror step 4 (Biochemical Bomb)"])

    def test_quest_objects_drawn_in_walls_doorways_and_over_rooms(self):
        # (Player reports 398-400: where the client draws them against a wall.)
        out = ("Naboo (Theed): 213 people, 185 terminals, 6 towns\n"
               "  IN A DOORWAY (0.3 m from it) legacy_3_tap_the_communication step 4 (Antenna Control Panel) at -4756 "
               "4869 (height -208.8): drawn at -4755.2 4868.2 -210.1 (against a wall)\n"
               "  IN A WALL (its body in one) legacy_3_tap_the_communication step 6 (Antenna Control Panel) at -4532 "
               "3645 (height 11.0): drawn at -4532.1 3645.0 9.5 (against a wall)\n"
               "  ON THE GROUND OVER A ROOM (its floor 6.0 m under) legacy_3_tap_the_communication step 2 (Antenna "
               "Control Panel) at -4291 4352 (height -193.0): drawn at -4291.0 4352.0 -192.5 (in the open)\n"
               "  197 quest objects stood as the client does: 3 off their floor, 0 with a floor over them (noted)\n"
               "3 unreachable\n")
        total, k, _ = keys("Naboo", "--quests", out)
        self.assertEqual(total, 3)
        self.assertEqual(k, ["Naboo | --quests | IN A DOORWAY | legacy_3_tap_the_communication step 4 (Antenna Control Panel)",
                             "Naboo | --quests | IN A WALL | legacy_3_tap_the_communication step 6 (Antenna Control Panel)",
                             "Naboo | --quests | ON THE GROUND OVER A ROOM | legacy_3_tap_the_communication step 2 "
                             "(Antenna Control Panel)"])

    def test_kills_notes_are_not_faults(self):
        out = ("Corellia (Coronet): 331 people, 173 terminals, 6 towns\n"
               "  BOSS  Tomi Jinsin (tomi_jinsin): a miniboss, health 1450 -> 2240\n"
               "  GROWN camp x: 4 -> 6\n"
               "0 to look at\n")
        total, k, _ = keys("Corellia", "--kills", out)
        self.assertEqual((total, k), (0, []))

    def test_caves_faults_under_their_building(self):
        out = ("Corellia (Coronet): 331 people, 173 terminals, 6 towns\n"
               "  shared_association_hall_civilian_corellia at 3319 5364 (17 rooms, 9 m deep):\n"
               "    ROOM NOT WALKED TO: dining (163 m2) at 3331 5348 (floor 301.8)\n"
               "  shared_bunker_warren_01 at 2401 5103 (12 rooms, 20 m deep):\n"
               "    ROOF OUT OF THE GROUND: 5 of 120 spots in 2 rooms, up to 2.4 m over it, e.g. \n"
               "2 unreachable\n")
        _, k, _ = keys("Corellia", "--caves", out)
        self.assertEqual(k, [
            "Corellia | --caves | ROOM NOT WALKED TO | shared_association_hall_civilian_corellia / dining (# m2)",
            "Corellia | --caves | ROOF OUT OF THE GROUND | shared_bunker_warren_01 / # of # spots in # rooms, up to # m over it"])
        # (Moving a building or a few more spots out keeps its key.)
        _, k2, _ = keys("Corellia", "--caves", out.replace("5 of 120", "7 of 131").replace("3319 5364", "3300 5300"))
        self.assertEqual(k, k2)

    def test_placements(self):
        out = ("Naboo (Theed): 213 people, 185 terminals, 6 towns\n"
               "  UNDER A FLOOR: person Pooja Naberrie at -5479 4467 (no height): stands on the terrain at 6.0, "
               "8.0 m under a floor walked on at 14.0\n"
               "  LEDGE TRAP: camp Mummer Bunker (anteroom) at -4522 3690 (height -1.0): walked to from -4552 3690, "
               "no way back out\n"
               "  OFF ITS HEIGHT: person Karl Eckner at -4350 4135 (height -254.0): stands on the terrain at 6.0\n"
               "  658 people and terminals stood, 54 buildings above the ground (90 ways in) and 597 spots walked "
               "to and back: 3 to look at\n"
               "3 unreachable\n")
        total, k, _ = keys("Naboo", "--placements", out)
        self.assertEqual(total, 3)
        self.assertEqual(k, ["Naboo | --placements | UNDER A FLOOR | person Pooja Naberrie",
                             "Naboo | --placements | LEDGE TRAP | camp Mummer Bunker (anteroom)",
                             "Naboo | --placements | OFF ITS HEIGHT | person Karl Eckner"])

    def test_clone_bays_and_shuttleports(self):
        out = ("Talus (Dearic): 101 people, 94 terminals, 3 towns\n"
               "  Dearic (the hub's own)                   at 254.3 -3049.7, cloned at 256.5 5.9 -3049.7: ok\n"
               "  Nashal                                   at 4336.0 5262.0, cloned at 4336.0 3.0 5262.0: "
               "IN A WALL at 3 of 12 spots; SHUT IN at 2 of 12 spots (gets 4 m out); \n"
               "1 unreachable\n")
        total, k, ran = keys("Talus", "--clone-bays", out)
        self.assertTrue(ran)
        self.assertEqual(total, 1)
        self.assertEqual(k, ["Talus | --clone-bays | IN A WALL | Nashal", "Talus | --clone-bays | SHUT IN | Nashal"])
        out = ("Talus:\n"
               "  Dearic Shuttleport                 travel      at 699.3 -3061.4, set down at 701.5 6.6 -3061.4: ok\n"
               "  NO SHUTTLEPORT Nashal: no pad\n"
               "1 unreachable\n")
        total, k, ran = keys("Talus", "--shuttleports", out)
        self.assertTrue(ran)
        self.assertEqual(k, ["Talus | --shuttleports | NO SHUTTLEPORT | Nashal"])

    def test_a_run_that_printed_nothing_did_not_run(self):
        total, k, ran = keys("Lok", "--quests", "swbfo_hub_audit: no such planet\n")
        self.assertFalse(ran)
        self.assertIsNone(total)


class Compare(unittest.TestCase):
    def test_only_more_than_known_is_new(self):
        base = collections.Counter({"Naboo | --quests | SHUT IN | a": 2, "Naboo | --quests | TOTAL | ": 2,
                                    "Lok | --quests | SHUT IN | b": 1})
        seen = collections.Counter({"Naboo | --quests | SHUT IN | a": 2, "Naboo | --quests | TOTAL | ": 2})
        new, gone = g.compare(seen, base, ["Naboo"], ["--quests"])
        self.assertEqual((new, gone), ([], []))  # (Lok wasn't run: not "gone")
        seen["Naboo | --quests | SHUT IN | a"] = 3
        seen["Naboo | --quests | TOTAL | "] = 3
        new, _ = g.compare(seen, base, ["Naboo"], ["--quests"])
        self.assertEqual(len(new), 2)
        seen = collections.Counter({"Naboo | --quests | TOTAL | ": 1, "Naboo | --quests | SHUT IN | a": 1})
        new, gone = g.compare(seen, base, ["Naboo"], ["--quests"])
        self.assertEqual(new, [])
        self.assertEqual(len(gone), 2)

    def test_a_new_kind_still_fails_by_its_total(self):
        base = collections.Counter({"Rori | people | TOTAL | ": 0})
        seen = collections.Counter({"Rori | people | TOTAL | ": 1})
        new, _ = g.compare(seen, base, ["Rori"], ["people"])
        self.assertEqual(len(new), 1)

    def test_baseline_round_trip(self):
        import tempfile
        counts = collections.Counter({"Naboo | people | UNREACHABLE | The Emperor": 1, "Naboo | people | TOTAL | ": 1})
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, "b.txt")
            g.write_baseline(path, counts, {"Naboo | people | UNREACHABLE | The Emperor": "UNREACHABLE The Emperor"})
            self.assertEqual(g.read_baseline(path), counts)


class Towns(unittest.TestCase):
    def test_every_planet_has_its_towns(self):
        for planet in g.PLANETS:
            towns = g.towns_of(os.path.join("game", "hubs", "galaxy.ini"), planet)
            self.assertGreaterEqual(len(towns), 3, planet)
            self.assertEqual(len(towns), len(set(t.lower() for t in towns)), planet)
        self.assertEqual(g.towns_of(os.path.join("game", "hubs", "galaxy.ini"), "Naboo")[0], "Theed")


if __name__ == "__main__":
    unittest.main()
