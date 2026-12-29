"""Synthetic input validation for the private roster landing harness."""
import copy
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
from roster_landings import SIDES, prepare, review_counts


class RosterLandings(unittest.TestCase):
    def setUp(self):
        moves = [dict(side=s, attack=i, landing=5+i, native_landing_lag=10+i,
                      melee_landing_lag=9+i, native_minus_melee=1, auto_reference=(9+i)//2,
                      landing_script=False, flag13_signature="paired", attack_field_2=1,
                      flag13_set_then_clear_signature=True, attack_timing_review=False)
                 for i, s in enumerate(SIDES)]
        self.moves = {"accepted": False, "fighters": [
            dict(name="A", attribute_row=1, veteran=True, moves=moves)]}
        self.roster = {"accepted": False, "fighters": [
            dict(name="A", check={"id": "a"}, melee_parameter_input_valid=True,
                 motion_parameters_aligned=True, source_findings=[], native_source_sets=[0],
                 action_keys={kind+"air"+m["side"]: {"motion_indices": [m[kind]],
                                                    "game_script": kind == "attack"}
                              for kind in ("attack", "landing") for m in moves})]}

    def check(self):
        return prepare(self.roster, self.moves, {"a": "A"})

    def test_different_native_and_veteran_rows(self):
        rows, review = self.check()
        self.assertEqual(rows, [[10, 11, 12, 13, 14], [9, 10, 11, 12, 13]])
        self.assertEqual(review, set())
        self.moves["fighters"][0]["moves"][0].update(attack_timing_review=True, attack_field_2=0)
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

    def test_two_aerials_and_three_reasons_still_one_fighter(self):
        self.roster["fighters"][0].update(native_source_sets=[], modular_sources=True)
        moves = self.moves["fighters"][0]["moves"]
        for move in moves[:2]:
            move.update(flag13_signature="set_only", flag13_set_then_clear_signature=False)
        moves[0].update(attack_timing_review=True, attack_field_2=0)
        reasons, actions = {}, {}
        _, review = prepare(self.roster, self.moves, {"a": "A"}, reasons=reasons, move_reasons=actions)
        self.assertEqual(review, {"a"})
        self.assertEqual(actions, {("a", "n"): {"flag_signature", "attack_timing"},
                                   ("a", "f"): {"flag_signature"}})
        self.assertEqual(review_counts(reasons, actions),
                         dict(combat_fighters=1, combat_moves=2, outfit_fighters=1,
                              move_reasons={"attack_timing": 1, "flag_signature": 2},
                              outfit_only=0, combat_and_outfit=1, source_findings=0, unique_fighters=1))

    def test_outfits_do_not_count_as_combat_or_hide_unclassified_findings(self):
        reasons = {"modular_outfit_review": {"a", "b"}, "no_native_set": {"c"},
                   "source_findings": {"b", "d"}}
        counts = review_counts(reasons, {})
        self.assertEqual(counts["outfit_fighters"], 3)
        self.assertEqual(counts["outfit_only"], 2)
        self.assertEqual(counts["combat_fighters"], 0)
        self.assertEqual(counts["unique_fighters"], 4)

    def test_both_script_directories_must_agree(self):
        keys = self.roster["fighters"][0]["action_keys"]
        for key, value in (("attackairn", False), ("attackairn", 1), ("landingairn", True),
                           ("landingairn", 0), ("attackairn", None)):
            with self.subTest(key=key, value=value):
                source = copy.deepcopy(self.roster)
                link = source["fighters"][0]["action_keys"][key]
                if value is None:
                    del link["game_script"]
                else:
                    link["game_script"] = value
                with self.assertRaises(ValueError):
                    prepare(source, self.moves, {"a": "A"})
        keys["landingairn"]["game_script"] = True
        self.moves["fighters"][0]["moves"][0]["landing_script"] = True
        self.assertEqual(self.check()[1], set())

    def test_incomplete_evidence(self):
        for field in ("attack_field_2", "flag13_signature", "landing_script"):
            data = copy.deepcopy(self.moves)
            del data["fighters"][0]["moves"][0][field]
            with self.assertRaises(ValueError):
                prepare(self.roster, data, {"a": "A"})
        for record in (self.roster["fighters"][0], self.moves["fighters"][0],
                       self.moves["fighters"][0]["moves"][0]):
            record["error"] = "incomplete"
            with self.assertRaises(ValueError):
                self.check()
            del record["error"]

    def test_no_bool_or_reused_motion_index(self):
        link = self.roster["fighters"][0]["action_keys"]["attackairf"]
        link["motion_indices"] = [True]
        with self.assertRaises(ValueError):
            self.check()
        link["motion_indices"] = [0]
        self.moves["fighters"][0]["moves"][1]["attack"] = 0
        with self.assertRaises(ValueError):
            self.check()

    def test_rejects_inconsistent_records(self):
        for change in ({"landing": 4}, {"side": "lw"}, {"attack": -1}, {"native_landing_lag": True},
                       {"native_landing_lag": float("nan")}, {"auto_reference": 6}, {"native_minus_melee": 0}):
            with self.subTest(change=change):
                data = copy.deepcopy(self.moves)
                data["fighters"][0]["moves"][0].update(change)
                with self.assertRaises(ValueError):
                    prepare(self.roster, data, {"a": "A"})

    def traced(self):
        moves = self.moves["fighters"][0]["moves"]
        for m in moves:
            m["flag13_commands"] = [dict(command="set", timer=2), dict(command="clear", timer=6)]
        return moves

    def test_raw_signature_and_prefix_cannot_complete_a_body(self):
        before, _ = self.check()
        moves = self.traced()
        self.assertEqual(self.check(), (before, set()))
        moves[0].update(flag13_commands=None, flag13_incomplete=dict(prefix_events=moves[0]["flag13_commands"]))
        moves[1].update(flag13_commands=None, attack_field_2=0, attack_timing_review=True)
        moves[2]["flag13_commands"].reverse()
        moves[2]["flag13_commands"][0]["timer"] = 1
        moves[3]["flag13_commands"] = []
        moves[4]["flag13_commands"].pop()
        reasons, by_move = {}, {}
        rows, actors = prepare(self.roster, self.moves, {"a": "A"}, reasons=reasons, move_reasons=by_move)
        self.assertEqual((rows, actors), (before, {"a"}))
        summary = review_counts(reasons, by_move)
        self.assertEqual(summary["combat_moves"], 5)
        self.assertEqual(summary["move_reasons"], dict(commands_incomplete=2, commands_unpaired=3,
                                                       attack_timing=1, flag_signature=0))

    def test_counted_loops_require_valid_nonoverlapping_bounds(self):
        m = self.traced()[0]
        item = dict(word=4, iterations=3, backedge=34)
        m["counted_loops"] = [item, dict(item, word=36, backedge=66)]
        self.assertFalse(self.check()[1])
        for loops in ([], [item, item], [dict(item, word=-1)], [dict(item, iterations=True)],
                      [dict(item, iterations=33)], [dict(item, backedge=33)], [dict(item, backedge=999999)], [dict(item, wrong=1)]):
            m["counted_loops"] = loops
            with self.assertRaises(ValueError):
                self.check()
        m.update(counted_loops=[item], flag13_commands=None)
        with self.assertRaises(ValueError):
            self.check()

    def test_reopened_flag_needs_another_clear(self):
        self.traced()[0]["flag13_commands"].append(dict(command="set", timer=7))
        self.assertEqual(self.check()[1], {"a"})

    def test_bad_or_missing_command_report(self):
        moves = self.traced()
        for commands in (False, [{"command": "set", "timer": True}], [{"command": "other", "timer": 2}],
                         [{"command": "set", "timer": 6}, {"command": "clear", "timer": 4}]):
            moves[0]["flag13_commands"] = commands
            with self.assertRaises(ValueError):
                self.check()
        moves[0].update(flag13_commands=[], flag13_incomplete={})
        with self.assertRaises(ValueError):
            self.check()
        del moves[0]["flag13_commands"]
        with self.assertRaises(ValueError):
            self.check()
        self.moves["summary"] = {"veterans": {"linear_attacks": 5}}
        for m in moves:
            m.pop("flag13_commands", None)
            m.pop("flag13_incomplete", None)
        with self.assertRaises(ValueError):
            self.check()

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
