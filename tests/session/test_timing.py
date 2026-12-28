"""Headless regression checks for timing receipts. Run python tests/session/test_timing.py."""
# SPDX-License-Identifier: GPL-3.0-or-later
import unittest

from pair import FIELDS, MASKS, Failed, compare_runs, summary, tick_costs, validate_predictions, validate_timing


class TimingTest(unittest.TestCase):
    def setUp(self):
        self.report = dict.fromkeys(FIELDS, 0)
        # Matches the aggregate in session_trial.cpp check_times().
        self.report.update(count=3, ticks=5, stalls=2, rewinds=2, replayed=4, max_depth=3,
                           elapsed_us=90000, advance_us=121, max_advance_us=55,
                           rewind_tick_us=95, stalled_tick_us=70, late_ticks=2,
                           late_stalls=1, max_late_us=20000, rewind_stalls=1,
                           rewind_stall_us=55, max_streak=2)

    def test_depth_trace_reconciles_native_totals(self):
        r = dict(self.report, game=1)
        rows = [(1, 1, 0, 0, 10, 16683), (1, 2, 3, 0, 40, 16684), (1, 3, 0, 1, 15, 900),
                (1, 4, 1, 1, 55, 20000), (1, 5, 0, 0, 1, 0)]
        costs = tick_costs(rows, r)
        self.assertEqual(set(costs), {"0", "1", "3"})
        self.assertEqual(costs["0"]["samples"], 3)
        self.assertEqual(costs["0"]["p50"], 10)
        self.assertEqual(costs["3"]["max"], 40)
        self.assertIsNone(costs["1"]["first_miss_tick"])
        for key in ("ticks", "rewinds", "stalls", "max_depth", "replayed", "advance_us", "max_advance_us",
                    "rewind_tick_us", "stalled_tick_us", "max_streak", "rewind_stalls", "rewind_stall_us",
                    "late_ticks", "late_stalls", "max_late_us"):
            with self.subTest(key=key), self.assertRaisesRegex(Failed, key):
                tick_costs(rows, dict(r, **{key: r[key] + 1}))
        for bad in ([], rows[:-1], rows + rows[:1], rows[::-1]):
            with self.assertRaises(Failed):
                tick_costs(bad, r)
        for index, value in enumerate((2, 0, 8, 2, -1, -1)):
            first = list(rows[0])
            first[index] = value
            with self.subTest(index=index), self.assertRaisesRegex(Failed, "order or value"):
                tick_costs([first] + rows[1:], r)

    def test_depth_seven_nearest_rank_and_inclusive_deadline(self):
        values = [12000, 12001] + list(range(11902, 12000))
        rows = [(2, n, 7, 0, cost, 0) for n, cost in enumerate(values, 1)]
        r = dict.fromkeys(FIELDS, 0)
        r.update(game=2, count=100, ticks=100, rewinds=100, replayed=700, max_depth=7,
                 advance_us=sum(values), rewind_tick_us=sum(values), max_advance_us=12001, elapsed_us=2000000)
        validate_timing(r)
        self.assertEqual(tick_costs(rows, r), {"7": {
            "samples": 100, "p50": 11951, "p95": 11996, "p99": 12000, "max": 12001,
            "at_or_over_12000": 2, "first_miss_tick": 1}})

    def test_overlap(self):
        validate_timing(self.report)
        validate_timing(dict(self.report, max_late_us=16684))
        validate_timing(dict(self.report, max_late_us=16683, late_ticks=0, late_stalls=0))

    def test_zero_resolution(self):
        validate_timing(dict(self.report, advance_us=0, max_advance_us=0,
                             rewind_tick_us=0, stalled_tick_us=0, rewind_stall_us=0))

    def test_disjoint_and_overlapping_stalls(self):
        disjoint = dict(self.report, rewind_stalls=0, rewind_stall_us=0, advance_us=175, max_streak=1)
        validate_timing(disjoint)
        result = summary([self.report, disjoint])
        self.assertEqual(result["stalls_without_rewind"], 3)
        self.assertEqual(result["stall_only_us"], 85)
        self.assertEqual(result["rewind_stall_us"], 55)
        self.assertEqual(result["late_stalls"], 2)
        self.assertEqual(result["max_streak"], 2)

    def test_impossible_partitions(self):
        for changes in (
            dict(rewind_stalls=0), dict(rewind_stalls=3), dict(rewind_stall_us=60),
            dict(rewind_stall_us=43), dict(rewind_stall_us=54), dict(max_streak=0),
            dict(max_streak=3), dict(stalls=4, count=1, max_streak=1),
        ):
            with self.subTest(changes=changes), self.assertRaises(Failed):
                validate_timing(dict(self.report, **changes))

    def test_reject_inconsistent(self):
        for changes in (
            dict(ticks=4), dict(stalls=0), dict(stalls=1), dict(rewinds=1, replayed=3),
            dict(rewinds=0, replayed=0, max_depth=0), dict(max_depth=8), dict(replayed=3),
            dict(replayed=7), dict(max_advance_us=20), dict(elapsed_us=120),
            dict(max_late_us=16683), dict(max_late_us=90001), dict(late_ticks=6),
            dict(late_ticks=0, late_stalls=0), dict(late_stalls=3), dict(late_ticks=5),
            dict(rewind_tick_us=-1), dict(stalled_tick_us=True), dict(advance_us=276),
            dict(rewind_tick_us=111), dict(stalled_tick_us=111),
            dict(advance_us=250, rewind_tick_us=10),
        ):
            with self.subTest(changes=changes), self.assertRaises(Failed):
                validate_timing(dict(self.report, **changes))


class PredictionTest(unittest.TestCase):
    def setUp(self):
        self.peer = dict.fromkeys(FIELDS, 0)
        # 2 both right, 3 rescued, 1 introduced, 4 both wrong.
        self.peer.update(count=20, speculative=14, replayed=5, early=8, samples=7,
                         first_predictions=10, first_early=6, prediction_matches=5,
                         repeat_matches=3, rescued=3, introduced=1, both_missed=4,
                         rewinds=3, max_depth=2)
        self.off = dict(self.peer, early=0, samples=0, first_early=0, prediction_matches=3,
                        rescued=0, introduced=0, both_missed=7)

    def test_aggregate(self):
        validate_predictions(self.peer, "play")
        validate_predictions(self.off, "noearly")
        other = dict(self.peer, speculative=1, first_predictions=1, first_early=0, early=0,
                     rewinds=0, replayed=0, max_depth=0,
                     prediction_matches=1, repeat_matches=1, rescued=0, introduced=0, both_missed=0)
        validate_predictions(other, "play")
        result = summary([self.peer, other])
        self.assertEqual(result["first_predictions"], 11)
        self.assertEqual(result["net_rescued"], 2)
        self.assertEqual(result["prediction_match_rate"], 6 / 11)
        self.assertEqual(result["repeat_match_rate"], 4 / 11)
        self.assertEqual(result["max_depth"], 2)
        idle = dict.fromkeys(FIELDS, 0)
        idle.update(count=20, samples=3)
        validate_predictions(idle, "play")
        self.assertIsNone(summary([idle])["prediction_match_rate"])
        self.assertIsNone(summary([idle])["repeat_match_rate"])
        with self.assertRaises(Failed):
            summary([])

    def test_impossible(self):
        for changes in (dict(samples=0), dict(first_predictions=11), dict(prediction_matches=6),
                        dict(repeat_matches=2), dict(early=5), dict(first_early=3), dict(early=11),
                        dict(rescued=True), dict(introduced=-1), dict(both_missed=5), dict(count=9),
                        dict(speculative=9), dict(speculative=16)):
            with self.subTest(changes=changes), self.assertRaises(Failed):
                validate_predictions(dict(self.peer, **changes), "play")
        with self.assertRaises(Failed):
            validate_predictions(self.peer, "noearly")
        with self.assertRaises(Failed):
            validate_predictions({}, "play")

    def test_compare(self):
        runs = []
        for ms, mask in MASKS.items():
            for game in ([1, 2] if ms == 80 else [1]):
                for mode, peer in (("play", self.peer), ("noearly", self.off)):
                    peers = [dict(peer, manual_mask=mask) for _ in range(2)]
                    runs.append(dict(test=mode, one_way_ms=ms, game=game, manual_mask=mask, profile="legacy",
                                     listener=0, script_sha256=["a", "b"], actions_sha256="actions", peers=peers,
                                     summary=summary(peers)))
        result = compare_runs(runs)
        self.assertEqual(len(result), 5)
        self.assertEqual(result[3]["game"], 2)
        self.assertEqual(result[3]["on"]["net_rescued"], 4)
        self.assertEqual(result[3]["off"]["net_rescued"], 0)
        # Reversing execution order must preserve ON minus OFF, including
        # a case where both arms stall equally but only ON rolls back.
        paired = [dict(run, summary=dict(run["summary"])) for run in runs]
        paired[0]["summary"].update(stalls=1, rewind_stalls=1, rewind_stall_us=20, max_streak=1)
        paired[1]["summary"].update(stalls=1, stalls_without_rewind=1, stall_only_us=5, max_streak=1)
        delta = compare_runs(reversed(paired))[0]["on_minus_off"]
        self.assertEqual(delta["stalls"], 0)
        self.assertEqual(delta["rewind_stalls"], 1)
        self.assertEqual(delta["stalls_without_rewind"], -1)
        self.assertEqual(delta["rewind_stall_us"], 20)
        self.assertEqual(delta["stall_only_us"], -5)
        for bad in (runs[:-1], runs[:-2], runs + [runs[0]]):
            with self.assertRaises(Failed):
                compare_runs(bad)
        for key in ("profile", "listener", "manual_mask", "script_sha256", "actions_sha256"):
            with self.subTest(key=key), self.assertRaises(Failed):
                compare_runs([dict(runs[0], **{key: "changed"})] + runs[1:])
        with self.assertRaises(Failed):
            compare_runs([dict(runs[0], peers=[dict(self.peer, audio_blocks=1), self.peer])] + runs[1:])
        with self.assertRaises(Failed):
            compare_runs([dict(runs[0], peers=[self.peer])] + runs[1:])


if __name__ == "__main__":
    unittest.main()
