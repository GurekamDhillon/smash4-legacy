"""Synthetic raw direct receipts only. No executable, hardware or network."""
# SPDX-License-Identifier: GPL-3.0-or-later
from contextlib import redirect_stderr, redirect_stdout
from copy import deepcopy
import io
import json
import unittest

import direct_budget as budget
import test_title_reference as fixture


class DirectBudget(unittest.TestCase):
    def setUp(self):
        # Use the same private temporary inputs and real summary builder as
        # the individual reference tests. No reviewer or validator is mocked.
        self.ref = fixture.TitleReference()
        self.addCleanup(self.ref.doCleanups)
        self.ref.setUp()
        self.serial = 0

    def trial(self, delay, left=(), right=(), *, pilot=False, mode="normal"):
        self.serial += 1
        make = self.ref.pilot_pair if pilot else self.ref.direct_delay
        peers = make(delay, mode)
        for slot, rows in enumerate((left, right)):
            game = peers[slot]["games"][0]
            template = self.ref.windows(slot, rows)
            for key in template:
                if key.startswith("depth7_") or key in ("depth", "rewinds", "replayed", "timed_rewinds"):
                    game[key] = template[key]
            game["transcript"] = f"{self.serial:064x}"
        return delay, peers

    def report(self, pairs, *, fight=5, end=40, pilot=False):
        return budget.pool(pairs, self.ref.trace, self.ref.recording, self.ref.revision,
                           60, fight, end, legacy_landing_pilot=pilot)

    def test_entire_interval_exact_deadline_and_slowest_observation(self):
        first = self.trial(40, [(11, 55_000_000), (12, 11_999_999), (40, 12_000_000)],
                          [(12, 12_000_001), (41, 77_000_000)])
        second = self.trial(40, [], [(20, 500)], mode="full")
        result = self.report([first, second, self.trial(0)])
        self.assertEqual(result["trials"], 3)
        self.assertEqual(result["trials_with_samples"], 2)
        self.assertEqual(result["shortfall_to_10000"], 9996)
        self.assertEqual(result["excluded_windows"], 2)
        self.assertEqual(result["deadline_ns"], 12_000_000)
        times = result["replay_ns"]
        self.assertEqual(times["samples"], 4)
        self.assertEqual(times["misses_12ms"], 2)
        self.assertEqual(times["max"], 12_000_001)
        self.assertEqual(times["p50"], 11_999_999)
        worst = result["worst"]
        self.assertEqual((worst["trial"], worst["slot"], worst["injected_delay_ms"]), (1, 1, 40))
        self.assertEqual((worst["first_tick"], worst["end_exclusive"]), (5, 12))
        self.assertEqual(worst["restore_ns"] + sum(worst["steps_ns"]), times["max"])
        self.assertEqual(worst["call_ns"], times["max"] + 2_000_000)
        self.assertEqual(result["missing_trial_delays_ms"], [80, 120])
        self.assertEqual(result["missing_sample_delays_ms"], [0, 80, 120])
        group = result["delays"][1]
        self.assertEqual(group["trials"], 2)
        self.assertEqual([slot["samples"] for slot in group["per_slot_ns"]], [2, 2])

    def test_both_profiles_all_delays_and_final_drain(self):
        for pilot in (False, True):
            if pilot:
                self.ref.trace.write_text(fixture.PILOT + self.ref.trace.read_text())
            pairs = [self.trial(ms, [(60, 12_000_000)], pilot=pilot, mode="overlap")
                     for ms in (0, 40, 80, 120)]
            result = self.report(pairs, end=60, pilot=pilot)
            self.assertEqual(result["profile"], "legacy" if pilot else "vanilla")
            self.assertEqual(result["missing_sample_delays_ms"], [])
            self.assertEqual(result["replay_ns"]["misses_12ms"], 4)
            self.assertFalse(result["worst"]["with_forward"])
            self.assertEqual([row["missing_slots"] for row in result["delays"]], [[1]] * 4)
            for key in ("independent_machines_verified", "gameplay_accepted", "release_accepted"):
                self.assertIs(result[key], False)
            with self.assertRaises(RuntimeError):
                self.report(pairs, end=60, pilot=not pilot)

    def test_empty_groups_and_no_qualifying_samples(self):
        result = self.report([self.trial(80, [(10, 50)]), self.trial(0)])
        self.assertIsNone(result["worst"])
        self.assertEqual(result["trials_with_samples"], 0)
        self.assertEqual(result["missing_sample_delays_ms"], [0, 40, 80, 120])
        for group in result["delays"]:
            self.assertEqual(group["replay_ns"]["samples"], 0)
            self.assertIsNone(group["replay_ns"]["max"])
            self.assertEqual(group["missing_slots"], [0, 1])
        with self.assertRaises(RuntimeError):
            self.report([])

    def test_reject_reused_transcripts_even_across_delays(self):
        trial = self.trial(0, [(20, 500)])
        other = self.trial(120, [(30, 1000)])
        for peer in other[1]:
            peer["games"][0]["transcript"] = trial[1][0]["games"][0]["transcript"]
        for duplicate in (trial, deepcopy(trial), other):
            with self.assertRaisesRegex(RuntimeError, "duplicate direct transcript"):
                self.report([trial, duplicate])

    def test_reject_zero_phases_inside_and_outside_the_interval(self):
        # The fixture's seven steps each take 1 ns, leaving a zero restore.
        for head in (11, 12, 41):
            with self.assertRaisesRegex(RuntimeError, "zero-duration"):
                self.report([self.trial(0, [], [(head, 7)])])

    def test_reject_wrong_slot_scope_delay_revision_and_raw_drift(self):
        trial = self.trial(80, [(20, 500)])
        for invalid in ((40, trial[1]), (80, trial[1][::-1]), (80, [trial[1][0]] * 2)):
            with self.assertRaises(RuntimeError):
                self.report([invalid])
        for field, value in (("source_revision", "c" * 40), ("transport", "loopback"),
                             ("status", "synthetic-title-test"), ("input", "xinput"), ("slot", True)):
            bad = deepcopy(trial)
            bad[1][1][field] = value
            with self.assertRaises(RuntimeError):
                self.report([bad])
        trial[1][0]["games"][0]["depth7_windows"][0][4] += 1
        with self.assertRaises(RuntimeError):
            self.report([trial])

    def test_invalid_or_changed_reference_inputs(self):
        trial = self.trial(0)
        for start, end in ((0, 60), (5, 11), (5, 61), (True, 40)):
            with self.assertRaises(RuntimeError):
                self.report([trial], fight=start, end=end)

        def changed():
            yield trial
            # The logical script stays identical but is no longer the pinned input.
            with self.ref.recording.open("a") as stream:
                stream.write("\n")
            yield self.trial(40)

        with self.assertRaisesRegex(RuntimeError, "changed reference inputs"):
            self.report(changed())

    def test_cli_rejects_copied_files_and_duplicate_keys(self):
        folder = self.ref.trace.parent
        args = ["--revision", self.ref.revision, "--frames", "60", "--fight", "5", "--end", "40",
                "--trace", str(self.ref.trace), "--recording", str(self.ref.recording)]
        _, peers = self.trial(40, [(12, 100)])
        entries = []
        for number in (1, 2):
            paths = [folder / f"trial{number}-{slot}.json" for slot in range(2)]
            for path, peer in zip(paths, peers):
                path.write_text(json.dumps(peer), encoding="utf8")
            entries.append(["--pair", "40", *map(str, paths)])
        with redirect_stdout(io.StringIO()) as out:
            budget.main(args + entries[0])
        self.assertEqual(json.loads(out.getvalue())["replay_ns"]["samples"], 1)
        self.assertNotIn(str(folder), out.getvalue())
        self.assertNotIn(peers[0]["games"][0]["transcript"], out.getvalue())
        with redirect_stderr(io.StringIO()), self.assertRaises(SystemExit) as exc:
            budget.main(args + entries[0] + entries[1])
        self.assertEqual(exc.exception.code, 1)
        paths[0].write_text('{"slot":0,"slot":0}', encoding="utf8")
        with redirect_stderr(io.StringIO()), self.assertRaises(SystemExit) as exc:
            budget.main(args + entries[1])
        self.assertEqual(exc.exception.code, 1)


if __name__ == "__main__":
    unittest.main()
