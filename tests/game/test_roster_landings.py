"""Synthetic input validation for the private roster landing harness."""
import copy
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
from roster_landings import SIDES, prepare


class RosterLandings(unittest.TestCase):
    def setUp(self):
        moves = [dict(side=s, attack=i, landing=5+i, native_landing_lag=10+i,
                      melee_landing_lag=9+i, native_minus_melee=1, auto_reference=(9+i)//2,
                      flag13_set_then_clear_signature=True, attack_timing_review=False)
                 for i, s in enumerate(SIDES)]
        self.moves = {"accepted": False, "fighters": [
            dict(name="A", attribute_row=1, veteran=True, moves=moves)]}
        self.roster = {"accepted": False, "fighters": [
            dict(name="A", check={"id": "a"}, melee_parameter_input_valid=True,
                 motion_parameters_aligned=True, source_findings=[], native_source_sets=[0],
                 action_keys={kind+"air"+m["side"]: {"motion_indices": [m[kind]]}
                              for kind in ("attack", "landing") for m in moves})]}

    def check(self):
        return prepare(self.roster, self.moves, {"a": "A"})

    def test_different_native_and_veteran_rows(self):
        rows, review = self.check()
        self.assertEqual(rows, [[10, 11, 12, 13, 14], [9, 10, 11, 12, 13]])
        self.assertEqual(review, set())
        self.moves["fighters"][0]["moves"][0]["attack_timing_review"] = True
        self.assertEqual(self.check()[1], {"a"})

    def test_overlapping_review_reasons_and_inconsistent_reports(self):
        self.roster["fighters"][0].update(native_source_sets=[], modular_sources=True)
        move = self.moves["fighters"][0]["moves"][0]
        move.update(attack_timing_review=True, attack_field_2=0,
                    flag13_signature="set_only", flag13_set_then_clear_signature=False)
        reasons = {}
        _, review = prepare(self.roster, self.moves, {"a": "A"}, reasons=reasons)
        self.assertEqual(review, {"a"})
        self.assertEqual(reasons, {"attack_timing": {"a"}, "flag_signature": {"a"},
                                   "modular_outfit_review": {"a"}})
        for change in ({"attack_field_2": 4}, {"attack_field_2": False},
                       {"flag13_signature": "paired"}, {"flag13_signature": "unknown"}):
            with self.subTest(change=change):
                data = copy.deepcopy(self.moves)
                data["fighters"][0]["moves"][0].update(change)
                with self.assertRaises(ValueError):
                    prepare(self.roster, data, {"a": "A"})

    def test_rejects_inconsistent_records(self):
        for change in ({"landing": 4}, {"side": "lw"}, {"attack": -1}, {"native_landing_lag": True},
                       {"native_landing_lag": float("nan")}, {"auto_reference": 6}, {"native_minus_melee": 0}):
            with self.subTest(change=change):
                data = copy.deepcopy(self.moves)
                data["fighters"][0]["moves"][0].update(change)
                with self.assertRaises(ValueError):
                    prepare(self.roster, data, {"a": "A"})

    def test_refuses_wrong_id_or_source(self):
        for field, value in (("check", {"id": "b"}), ("motion_parameters_aligned", False),
                             ("melee_parameter_input_valid", False)):
            source = copy.deepcopy(self.roster)
            source["fighters"][0][field] = value
            with self.assertRaises(ValueError):
                prepare(source, self.moves, {"a": "A"})

    def test_missing_fighter_and_false_approval(self):
        self.moves["fighters"].clear()
        with self.assertRaises(ValueError):
            self.check()
        self.roster["accepted"] = True
        with self.assertRaises(ValueError):
            self.check()


if __name__ == "__main__":
    unittest.main()
