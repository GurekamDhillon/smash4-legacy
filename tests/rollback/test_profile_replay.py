"""Offline synthetic checks for the replay profiler's diagnostic boundary."""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch

import profile_replay as profile
import verify


class SplitBudgetTests(unittest.TestCase):
    @staticmethod
    def sample(restore, steps, *, missing=None, **extra):
        row = dict.fromkeys(profile.FIELDS, 1)
        row.update(frame=123, restore=restore, thread_cycles=0, predict_hash=0)
        row.update(zip(profile.SPLIT[1:], steps, strict=True))
        row.update(extra)
        if missing:
            row[missing] = 0
        line = " ".join(str(row[key]) for key in profile.FIELDS)
        return profile.parse(f"s4 replay profile 1\n{line}\ncomplete\n", 123, 1)[0]

    def test_each_interval_required_even_with_positive_total(self):
        valid = self.sample(1_000_000, [1_600_000] * 7)
        self.assertEqual(valid["load_plus_seven"], 12_200_000)
        for missing in profile.SPLIT:
            with self.subTest(missing=missing), self.assertRaisesRegex(verify.Failed, missing):
                self.sample(1_000_000, [1_600_000] * 7, missing=missing)

    def test_first_crossing_includes_exact_boundary_and_excludes_overhead(self):
        rows = [self.sample(profile.LIMIT, [1] * 7)]
        for k in range(7):
            steps = [1] * 7
            steps[k] = profile.LIMIT - 1_000_000 - k
            rows.append(self.sample(1_000_000, steps))
        rows.append(self.sample(profile.LIMIT - 8, [1] * 7, capture=profile.LIMIT, replay_hash=profile.LIMIT))
        budget = profile.split_budget(rows)
        self.assertEqual(budget["first_crossing"], dict.fromkeys([*profile.SPLIT, "within"], 1))
        self.assertEqual(budget["at_or_over_12"], 8)
        self.assertEqual(budget["projected_misses_at_10x_steps"], 1)

    def test_tenfold_projection_keeps_actual_restore_and_sub_nanosecond_residue(self):
        rows = [self.sample(5_000_000, [10_000_000] * 6 + [last]) for last in (9_999_999, 10_000_000)]
        self.assertEqual(profile.split_budget(rows)["projected_misses_at_10x_steps"], 1)


class ReplayTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        folder = Path(temp.name)
        self.args = argparse.Namespace(trial=folder, frames=1, report=None, timeout=10, bin_dir=folder,
                                       script=folder / "probe-input.txt", image=Path("image"),
                                       archive=Path("parent"), probe_base_files=Path("loose"))
        self.args.script.write_text(verify.probe_script(["s4 input script 1"], 3000, 3008))
        meta = dict(revision="abcdef1", build="clang", platform="test", start_memory="0"*16,
                    script="1"*16, start_time="0", frames="3008", system_functions_missing="0")
        meta["from"] = "3000"
        heap = patch.dict(verify.os.environ, S4_HEAP_INDEX="0")
        heap.start()
        self.addCleanup(heap.stop)
        self.source = dict(scope=profile.PARTIAL, diagnostic=profile.DIAGNOSTIC, task7_accepted=False, heap_index=False,
                           headless=meta, first_confirmed=3000, last_confirmed=3001, confirmed=2,
                           straight_processes=2, straight_rows_each=8, depth=7, replayed_endpoints=2,
                           predicted_steps=14, differences=0, changed_draws=2,
                           load_plus_seven_ms=profile.distribution([10, 10], ms=True))
        self.trace = ("s4 frame log 1\n" + "".join(f"{k} {meta[k]}\n" for k in verify.HEADERS)
                      + " ".join(verify.FIELDS) + "\n"
                      + "".join(f"{f} {f-100}" + (" " + "0"*16)*4 + "\n" for f in range(3000, 3008))
                      + "complete\n")
        self.output = "s4 replay profile 1\n3000" + " 1"*(len(profile.FIELDS)-1) + "\ncomplete\n"
        self.write()

    def write(self, marker=True):
        (self.args.trial / "result.json").write_text(json.dumps(self.source))
        for i in range(2):
            (self.args.trial / f"straight-{i}.txt").write_text((profile.MARKER+"\n" if marker else "") + self.trace)

    def run_fake(self, marker):
        out = ((profile.MARKER+"\n" if marker else "") + self.output).encode()
        with patch.object(subprocess, "run", return_value=subprocess.CompletedProcess([], 0, out)) as child, \
                patch("builtins.print") as printed:
            profile.run(self.args)
        result = json.loads(printed.call_args.args[0])
        self.assertIs(result["heap_index"], self.source["heap_index"])
        self.assertIs(child.call_args.kwargs["env"].get("S4_HEAP_INDEX") == "1", result["heap_index"])
        self.assertIs(result["task7_accepted"], False)
        self.assertEqual(result["scope"], self.source["scope"])
        return child.call_args, result

    def test_matching_indexed_probe_only(self):
        with patch.dict(verify.os.environ, S4_HEAP_INDEX="1"):
            with patch.object(subprocess, "run") as launch, self.assertRaisesRegex(verify.Failed, "heap_index"):
                profile.run(self.args)
            launch.assert_not_called()
            self.source["heap_index"] = True
            self.write()
            self.run_fake(True)
            self.args.probe_base_files = None
            self.source["scope"] = "external-unverified"
            del self.source["diagnostic"]
            self.write(False)
            with patch.object(subprocess, "run") as launch, self.assertRaisesRegex(verify.Failed, "S4_HEAP_INDEX=1"):
                profile.run(self.args)
            launch.assert_not_called()

    def test_missing_non_boolean_or_mismatched_receipt_never_launches(self):
        del self.source["heap_index"]
        for marker in ({}, {"heap_index": 0}, {"heap_index": True}, {"heap_index": "false"}):
            with self.subTest(marker=marker), patch.dict(self.source, marker), patch.object(subprocess, "run") as launch:
                self.write()
                with self.assertRaisesRegex(verify.Failed, "heap_index"):
                    profile.run(self.args)
                launch.assert_not_called()

    def test_partial_forwarding_and_scope(self):
        child, result = self.run_fake(True)
        self.assertEqual(child.args[0][-3:], [Path("parent"), "--probe-base-files", Path("loose")])
        self.assertTrue(child.kwargs["input"].startswith((profile.MARKER+"\n3000 1 ").encode()))
        self.assertEqual(result["diagnostic"], profile.DIAGNOSTIC)
        self.assertEqual(result["reference_confirmed"], 2)
        self.assertEqual(result["confirmed"], 1)

    def test_slowest_window_is_paired_and_prefix_cannot_exceed_baseline(self):
        row = SplitBudgetTests.sample(5_000_000, [1_000_000] * 7)
        result = profile.summarize(self.source, [row])
        self.assertEqual(result["budget"]["at_or_over_12"], result["timing_ms"]["load_plus_seven"]["at_or_over_12"])
        detail = result["slowest"][0]
        self.assertEqual(sum(detail["split_ns"].values()), profile.LIMIT)
        self.assertEqual((detail["first_crossing"], detail["required_savings_ns"]), ("step_7", 1))
        for original_changes in (1, 3):
            source = dict(self.source, confirmed=3, changed_draws=original_changes)
            second = dict(row, frame=124, changed=int(original_changes == 1))
            with self.assertRaisesRegex(verify.Failed, "prediction count"):
                profile.summarize(source, [row, second])

    def test_no_partial_without_flags_and_generated_input(self):
        for key in ("archive", "probe_base_files", "image", "bin_dir", "script"):
            with self.subTest(key=key), patch.object(self.args, key, None), self.assertRaises(verify.Failed):
                profile.run(self.args)
        self.args.script.write_text("s4 input script 1\n")
        with self.assertRaises(verify.Failed):
            profile.run(self.args)

    def test_reject_metadata_and_nonpreview_range_even_for_short_prefix(self):
        for changes in (dict(scope="synthetic"), dict(scope="external-unverified"), dict(task7_accepted=True),
                        dict(diagnostic=""), dict(first_confirmed=3154, last_confirmed=3155),
                        dict(first_confirmed=2999, last_confirmed=3000)):
            with self.subTest(changes=changes), patch.dict(self.source, changes), self.assertRaises(verify.Failed):
                self.write()
                profile.run(self.args)

    def test_require_both_markers_and_entire_reference(self):
        path = self.args.trial / "straight-1.txt"
        for trace in (self.trace, profile.MARKER+"\n"+self.trace.replace("3007 2907 0", "3007 2907 1")):
            path.write_text(trace)
            with self.assertRaises(verify.Failed):
                profile.run(self.args)
        self.write()
        with self.assertRaises(verify.Failed):
            self.run_fake(False)

    def test_synthetic_and_external_still_use_unmarked_protocol(self):
        self.args.probe_base_files = None
        del self.source["diagnostic"]
        for scope in ("external-unverified", "synthetic"):
            if scope == "synthetic":
                self.args.archive = self.args.image = self.args.bin_dir = self.args.script = None
            self.source["scope"] = scope
            self.write(False)
            child, _ = self.run_fake(False)
            self.assertTrue(child.kwargs["input"].startswith(b"3000 1 "))
            self.assertNotIn("--probe-base-files", child.args[0])
            with self.assertRaises(verify.Failed):
                self.run_fake(True)


if __name__ == "__main__":
    unittest.main()
