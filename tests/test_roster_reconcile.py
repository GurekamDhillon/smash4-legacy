"""Offline source reconciliation, no private files required."""
# SPDX-License-Identifier: GPL-3.0-or-later
import json
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import roster_reconcile as audit


class Reconciliation(unittest.TestCase):
    def setUp(self):
        self.sources = {"accepted": False, "fighters": []}
        self.moves = {"accepted": False, "fighters": []}
        self.floor = {"fighters": {}}
        course = audit.roster.course()
        for index, (actor, name) in enumerate(audit.roster.outfits.NAMES.items()):
            mii = actor.startswith("mii")
            slots = [] if mii else list(range(8))
            attacks = [dict(side=side, attack=i, landing=i+5, landing_script=False, native_landing_lag=10,
                            flag13_signature="paired", flag13_set_then_clear_signature=True,
                            attack_field_2=3, attack_timing_review=False)
                       for i, side in enumerate(("n", "f", "b", "hi", "lw"))]
            self.moves["fighters"].append(dict(name=name, moves=attacks, attribute_row=index, veteran=False))
            self.sources["fighters"].append(dict(
                name=name, check=course[name], dlc=actor in audit.roster.DLC, modular=mii, modular_sources=mii,
                native_source_sets=slots, stock_css_slots=1 if mii else 8, additional_sets_needed=10-len(slots),
                body_indices=slots.copy(), melee_parameter_input_valid=False, motion_parameters_aligned=True,
                source_findings={}, action_keys={kind+"air"+m["side"]: dict(motion_indices=[m[kind]],
                                                game_script=kind == "attack")
                                                for kind in ("attack", "landing") for m in attacks}))
            self.floor["fighters"][actor] = dict(status=dict.fromkeys(audit.ground.ACTIONS, "positive_field_2"),
                variants=dict.fromkeys(audit.ground.VARIANTS.get(actor, {}), "positive_field_2"))
        self.summarize()
        self.specials = dict(fighters=58, gameplay_accepted=False, fighters_with_links_in_all_eight=58,
                             unresolved_families={}, stock_families={"special"+a+d: {"linked": 58}
                             for a in ("", "air") for d in audit.DIRS.values()})

    def summarize(self):
        self.floor["summary"] = audit.ground.summarize(
            [(f["status"], f["variants"]) for f in self.floor["fighters"].values()])

    def check(self):
        return audit.reconcile(self.sources, self.moves, self.floor, self.specials)

    def test_overlapping_actors_not_double_counted(self):
        i = next(i for i, f in enumerate(self.sources["fighters"]) if f["modular"])
        self.moves["fighters"][i]["moves"][1].update(attack_field_2=0, attack_timing_review=True)
        list(self.floor["fighters"].values())[i]["status"]["attack11"] = "no_body_script"
        self.summarize()
        self.moves["fighters"].reverse()
        self.specials["stock_families"]["specialn"] = {"linked": 56, "empty": 2}
        self.specials.update(fighters_with_links_in_all_eight=56, unresolved_families={"no_canonical_animation": 2})
        result = self.check()
        self.assertEqual((result["known_review_slots_min"], result["known_review_slots_max"]), (3, 5))
        self.assertEqual(result["aerial_and_outfit_reviews"]["combat_and_outfit"], 1)
        self.assertEqual(result["ground_gaps"], 1)
        self.assertEqual(result["aerials"], 290)
        self.assertFalse(result["catalog_verified"] or result["gameplay_accepted"])

    def test_absent_ground_actor(self):
        self.floor["fighters"].popitem()
        with self.assertRaises(ValueError):
            self.check()

    def test_stale_ground_summary(self):
        self.floor["summary"]["linked"] -= 1
        with self.assertRaises(ValueError):
            self.check()

    def test_wrong_dlc_slot(self):
        row = self.sources["fighters"][0]
        row["dlc"] = not row["dlc"]
        with self.assertRaises(ValueError):
            self.check()

    def test_duplicate_set(self):
        row = next(f for f in self.sources["fighters"] if not f["modular"])
        row["native_source_sets"][1] = 0
        with self.assertRaises(ValueError):
            self.check()

    def test_unlinked_family_without_reason(self):
        self.specials["stock_families"]["specialn"] = {"linked": 57, "unlinked": 1}
        with self.assertRaises(ValueError):
            self.check()

    def test_bad_aggregate(self):
        self.specials["fighters_with_links_in_all_eight"] = 57
        with self.assertRaises(ValueError):
            self.check()

    def test_duplicate_json_key_and_public_report(self):
        with self.assertRaises(ValueError):
            json.loads('{"a":1,"a":2}', object_pairs_hook=audit.unique)
        with self.assertRaises(ValueError):
            audit.read(audit.roster.ROOT / "tracker/public/course.json")


if __name__ == "__main__":
    unittest.main()
