"""Regression tests using the built fixture only. Run python tests/rollback/test_verify.py -v."""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

import compare_cpu
import correction_cost
import repeat_title
import verify


class HeapQualificationTests(unittest.TestCase):
    def test_experimental_heap_prevents_external_launch(self):
        args = argparse.Namespace(start=20, frames=10000, image="unused", preview_probe=False)
        with tempfile.TemporaryDirectory() as td, patch.dict(os.environ, S4_HEAP_INDEX="1"), \
                patch.object(verify.subprocess, "run") as launch:
            args.evidence = Path(td) / "evidence"
            with self.assertRaisesRegex(verify.Failed, "S4_HEAP_INDEX=1"):
                verify.run(args, args.evidence)
            launch.assert_not_called()
            self.assertFalse(args.evidence.exists())

    def test_synthetic_receipt_records_heap_mode_used_by_all_children(self):
        output = ("confirmed=1 depth=7 endpoints=1 predicted=7 divergent_draws=1 differences=0\n"
                  "load_plus_seven_ms n=1 p50=1.0 p95=1.0 p99=1.0 max=1.0 at_or_over_12=0")
        args = argparse.Namespace(start=32, frames=1, ticks=0, timeout=5, image=None, archive=None,
                                  preview_probe=False, probe_base_files=None, bin_dir=None, script=None)
        for flag in ("0", "1"):
            with self.subTest(flag=flag), tempfile.TemporaryDirectory() as td, \
                    patch.dict(os.environ, S4_HEAP_INDEX=flag), patch("builtins.print"), \
                    patch.object(verify.platform, "platform", return_value="test"), \
                    patch.object(verify, "read_trace", return_value=(dict.fromkeys(verify.HEADERS, "x"), [])), \
                    patch.object(verify.subprocess, "run", return_value=subprocess.CompletedProcess([], 0, output)) as launch:
                args.evidence = Path(td) / "evidence"
                verify.run(args, args.evidence)
                self.assertEqual([call.kwargs["env"]["S4_HEAP_INDEX"] for call in launch.call_args_list], [flag] * 3)
                report = json.loads((args.evidence / "result.json").read_text("utf-8"))
                self.assertIs(report["heap_index"], flag == "1")
                self.assertIs(report["task7_accepted"], False)

    def test_heap_flag_matches_runtime_and_diagnostic_isolation(self):
        with patch.dict(os.environ):
            os.environ.pop("S4_HEAP_INDEX", None)
            clean = verify.benchmark_environment()
            for flag in ("0", "01", "10", "true", "1 "):
                os.environ["S4_HEAP_INDEX"] = flag
                self.assertEqual(verify.benchmark_environment()["S4_HEAP_INDEX"], flag)
            os.environ["S4_HEAP_INDEX"] = "1"
            self.assertNotIn("S4_HEAP_INDEX", clean)
            self.assertEqual(verify.benchmark_environment(diagnostic=True)["S4_HEAP_INDEX"], "1")


class PreviewTests(unittest.TestCase):
    rows = ["s4 input script 1", "0 1 gamepad none 0 0 0 0 0 0", "0 2 pro none 0 0 0 0 0 0",
            "3190 1 gamepad plus 0 0 0 0 0 0"]

    def test_preview_preserves_preroll_and_covers_both_controllers(self):
        end = verify.PROBE_START + verify.PROBE_COUNT + verify.DEPTH - 1
        tag, *lines = verify.probe_script(self.rows, verify.PROBE_START, end).splitlines()
        self.assertEqual(tag, "# s4 preview probe only")
        self.assertEqual(lines[:3], self.rows[:3])
        self.assertEqual(len(lines[3:]), 2 * 126)
        for i in range(126):
            first, second = [line.split() for line in lines[3 + i * 2:5 + i * 2]]
            self.assertEqual(first[:3], [str(3000 + i), "1", "gamepad"])
            self.assertEqual(second[:3], [str(3000 + i), "2", "pro"])
            self.assertEqual(int(first[4]), -int(second[4]))
            self.assertNotIn("plus", first + second)
        for start, end in [(2999, 3126), (3000, 3162), (3000, 13006)]:
            with self.assertRaises(verify.Failed):
                verify.probe_script(self.rows, start, end)

    def test_preview_identity_and_pause_guard(self):
        digest = hashlib.sha256("\n".join(self.rows).encode()).hexdigest()
        with tempfile.TemporaryDirectory() as td, patch.object(verify, "PREVIEW_ID", digest):
            source = Path(td) / "input.txt"
            source.write_bytes("\r\n".join(x + "  # comment" for x in self.rows).encode())
            self.assertEqual(verify.preview_records(source), self.rows)
            args = argparse.Namespace(start=3000, frames=10000, image="image", script=source,
                                      bin_dir=Path(td), preview_probe=False)
            with self.assertRaisesRegex(verify.Failed, "pauses at 3190"):
                verify.run(args, Path(td))
            source.write_text(verify.probe_script(self.rows, 3000, 3126))
            with self.assertRaisesRegex(verify.Failed, "for profiling"):
                verify.run(args, Path(td))
            source.write_text("\n".join(self.rows[:-1]))
            args.preview_probe = True
            with self.assertRaisesRegex(verify.Failed, "reviewed"):
                verify.run(args, Path(td))

    def test_partial_requires_preview_cli(self):
        result = subprocess.run([sys.executable, verify.__file__, "--probe-base-files", "unused"],
                                capture_output=True, text=True, timeout=15)
        self.assertEqual(result.returncode, 2)
        self.assertIn("--probe-base-files is restricted to --preview-probe", result.stderr)


class EvidenceTests(unittest.TestCase):
    def setUp(self):
        td = tempfile.TemporaryDirectory()
        self.addCleanup(td.cleanup)
        self.trace = Path(td.name) / "trace.txt"
        self.good = """s4 frame log 1
revision test
build clang
platform test
start_memory 123456789ABCDEF0
script 0000000000000000
start_time 0
from 5
frames 7
system_functions_missing 0
frame pictures memory threads drawn heard
5 101 0123456789ABCDEF 0011223344556677 AAAAAAAAAAAAAAAA BBBBBBBBBBBBBBBB
6 102 1123456789ABCDEF 1011223344556677 CCCCCCCCCCCCCCCC DDDDDDDDDDDDDDDD
complete
"""

    def read(self, text):
        self.trace.write_text(text, encoding="ascii")
        return verify.read_trace(self.trace, 5, 7, 0)

    def test_full_boot_comparison(self):
        rev = "f" * 40
        head = self.good.split("5 101 ")[0].replace("revision test", "revision "+rev).replace("frames 7", "frames 12")
        def row(i):
            return f"{i} {max(0,i-4)} " + " ".join([f"{i:016X}"] * 4) + "\n"
        full = head.replace("from 5", "from 0") + "".join(map(row, range(12))) + "complete\n"
        short = head + "".join(map(row, range(5,12))) + "complete\n"
        a, b, ref = (self.trace.with_name(n) for n in ("a", "b", "ref"))
        for p, data in ((a, full), (b, full), (ref, short)):
            p.write_text(data)
        def run():
            return repeat_title.compare(a, b, ref, rev, 5, 12)
        self.assertEqual(run()["fight_frames"], 7)
        with self.assertRaisesRegex(verify.Failed, "expected one"):
            verify.read_trace(a, 0, 12, 0)
        with self.assertRaisesRegex(verify.Failed, "separate"):
            repeat_title.compare(a, a, ref, rev, 5, 12)
        for pair, error in (("3 0 ", "decreased at frame 4"), ("5 1 ", "one display swap")):
            b.write_text(full.replace(pair, pair[:2]+"2 ", 1))
            with self.assertRaisesRegex(verify.Failed, error):
                run()
        b.write_text(full.replace(row(3), row(3).replace("0003", "0004")))
        with self.assertRaisesRegex(verify.Failed, "disagreement at frame 3"):
            run()
        b.write_text(full)
        ref.write_text(short.replace("0009", "000A"))
        with self.assertRaisesRegex(verify.Failed, "disagreement at frame 9"):
            run()

    def test_cpu_target_comparison(self):
        rev = "d" * 40
        paths = [self.trace.with_name(str(i)) for i in range(4)]
        v3 = self.good.replace("revision test", "revision " + rev).replace(
            "build clang", "build clang 23.1.7 config=Release -O3 -ffp-contract=off "
            "-fno-strict-aliasing -march=x86-64-v3 -DS4_CHECK_RETURNS")
        legacy = v3.replace("x86-64-v3", "x86-64 legacy-cpu")

        def run(a, b, c, d):
            for path, text in zip(paths, (a, b, c, d)):
                path.write_text(text, encoding="ascii")
            return compare_cpu.compare(paths, rev, 5, 7, 0)

        result = run(v3, v3, legacy, legacy)
        self.assertEqual(result["frames_per_trace"], 2)
        self.assertFalse(result["match_accepted"] or result["hardware_accepted"])
        with self.assertRaises(verify.Failed):
            compare_cpu.compare(paths[:2] * 2, rev, 5, 7, 0)
        with self.assertRaises(verify.Failed):
            run(v3, v3, legacy, v3)
        for changed in (v3, legacy.replace("23.1.7", "23.1.8"), legacy.replace(rev, "a"*40),
                        legacy.replace(" -DS4_CHECK_RETURNS", ""), legacy.replace("legacy-cpu", "-mavx2"),
                        legacy.replace("platform test", "platform other"),
                        legacy.replace("0011223344556677", "1111223344556677")):
            with self.assertRaises(verify.Failed):
                run(v3, v3, changed, changed)
        for flag in (" -ffast-math", " -march=native", " local-hot-units", " generated-code-O0"):
            a, b = [s.replace(" -O3", " -O3" + flag) for s in (v3, legacy)]
            with self.assertRaises(verify.Failed):
                run(a, a, b, b)

    def test_partial_marker_is_mandatory_and_exclusive(self):
        marker = "diagnostic incomplete base title\n"
        expected = self.read(self.good)
        with self.assertRaisesRegex(verify.Failed, "missing partial title marker"):
            verify.read_trace(self.trace, 5, 7, 0, partial=True)
        with self.assertRaisesRegex(verify.Failed, "wrong trace version"):
            self.read(marker + self.good)
        self.assertEqual(verify.read_trace(self.trace, 5, 7, 0, partial=True), expected)
        self.trace.write_text(marker * 2 + self.good, encoding="ascii")
        with self.assertRaisesRegex(verify.Failed, "wrong trace version"):
            verify.read_trace(self.trace, 5, 7, 0, partial=True)

    def test_preview_commands_and_scope(self):
        # Isolate argument forwarding and reporting from the real game.
        folder = self.trace.parent
        args = argparse.Namespace(start=3000, frames=1, image=Path("image"), script=folder / "route",
                                  bin_dir=folder, archive=Path("game"), preview_probe=True,
                                  ticks=0, timeout=60, probe_base_files=None)
        args.script.write_text("\n".join(PreviewTests.rows), encoding="ascii")
        header = self.good.split("5 101 ")[0].replace("from 5\nframes 7", "from 3000\nframes 3007")
        rows = "".join(f"{f} {f-100} " + " ".join(["0"*16]*4) + "\n" for f in range(3000, 3007))
        summary = ("confirmed=1 depth=7 endpoints=1 predicted=7 divergent_draws=1 differences=0\n"
                   "load_plus_seven_ms n=1 p50=1.0 p95=1.0 p99=1.0 max=1.0 at_or_over_12=0\n")

        def fake(command, **kwargs):
            if "--log" in command:
                marker = "diagnostic incomplete base title\n" if "--probe-update-only" in command else ""
                command[command.index("--log")+1].write_text(marker + header + rows + "complete\n")
                return subprocess.CompletedProcess(command, 0, stdout="")
            return subprocess.CompletedProcess(command, 0, stdout=summary)

        for partial in (False, True):
            args.probe_base_files = Path("loose") if partial else None
            with self.subTest(partial=partial), patch.object(verify, "preview_records", return_value=PreviewTests.rows), \
                    patch.object(verify.platform, "platform", return_value="fixture"), \
                    patch.object(subprocess, "run", side_effect=fake) as launch, patch("builtins.print"):
                verify.run(args, folder)
                self.assertEqual(len(launch.call_args_list), 3)
                extra = ["--probe-base-files", Path("loose")] if partial else []
                for call in launch.call_args_list[:2]:
                    command = call.args[0]
                    self.assertEqual(command[command.index("--game")+1:],
                                     [args.archive] + (["--probe-update-only"] if partial else []) + extra)
                self.assertEqual(launch.call_args_list[-1].args[0][4:], [args.archive] + extra)
                report = json.loads((folder / "result.json").read_text())
                self.assertEqual(report["scope"], "partial-title-diagnostic" if partial else "external-unverified")
                self.assertIs(report["task7_accepted"], False)
                self.assertIs(report["archive_supplied"], True)
                self.assertIn("No match or performance approval", report["diagnostic"])

    def test_identical_incomplete_logs_are_not_accepted(self):
        for variant in [self.good[:-9], self.good + "complete\n", self.good.replace("6 102", "5 102"),
                        self.good.replace("6 102", "6 101"), self.good.replace("6 102", "6 104"),
                        self.good.replace("from 5", "from 4"), self.good.replace("1011223344556677", "bad")]:
            with self.subTest(variant=variant), self.assertRaises(verify.Failed):
                self.read(variant)

    def test_zero_duration_cannot_satisfy_budget(self):
        with self.assertRaisesRegex(verify.Failed, "invalid timing percentile"):
            verify.validate_timings(dict(samples=1, p50=0, p95=0, p99=0, max=0, at_or_over_12=0), 1)

    def test_first_disagreement_is_localized(self):
        left = self.read(self.good)
        verify.compare(left, self.read(self.good))
        for field, marker in zip(verify.FIELDS[2:], self.good.splitlines()[-2].split()[2:]):
            with self.subTest(field=field), self.assertRaisesRegex(verify.Failed, "frame 6 in " + field):
                verify.compare(left, self.read(self.good.replace(marker, "0" * 16)))
        with self.assertRaisesRegex(verify.Failed, "revision"):
            verify.compare(left, self.read(self.good.replace("revision test", "revision other")))

    def test_wrong_counts_and_inert_predictions(self):
        result = ("confirmed=10 depth=7 endpoints=10 predicted=70 divergent_draws=8 differences=0\n"
                  "load_plus_seven_ms n=10 p50=1.0 p95=2.0 p99=2.0 max=2.0 at_or_over_12=0\n")
        self.assertEqual(verify.parse_trial(result, 10)["depth"], 7)
        for change in ["confirmed=10", "endpoints=10", "divergent_draws=8", "n=10", "predicted=70", "depth=7"]:
            with self.subTest(change=change), self.assertRaises(verify.Failed):
                verify.parse_trial(result.replace(change, change.split("=")[0] + "=0"), 10)

    def test_10000_window_budget_and_rounded_boundary(self):
        line = ("confirmed=10000 depth=7 endpoints=10000 predicted=70000 divergent_draws=8 differences=0\n"
                "load_plus_seven_ms n=10000 p50=1.0 p95=2.0 p99=3.0 max=12.00000 at_or_over_12=")
        for over in (0, 1, 100):
            result = verify.parse_trial(line + str(over), 10000)
            self.assertEqual(result["all_windows_under_12_ms"], over == 0)
        for invalid in [line + "101", line.replace("12.00000", "12.00001") + "0",
                        line.replace("12.00000", "11.99999") + "1",
                        line.replace("12.00000", "9" * 400 + ".0") + "1"]:
            with self.assertRaises(verify.Failed):
                verify.parse_trial(invalid, 10000)

    def test_one_sample_cannot_have_multiple_percentile_values(self):
        with self.assertRaises(verify.Failed):
            verify.validate_timings(dict(samples=1, p50=1, p95=2, p99=2, max=2, at_or_over_12=0), 1)


class FixtureTests(unittest.TestCase):
    def setUp(self):
        td = tempfile.TemporaryDirectory()
        self.addCleanup(td.cleanup)
        self.tmp = Path(td.name)
        self.image = verify.FIXTURE / "gen/image.bin"
        self.script = self.tmp / "input.txt"
        self.trace = self.tmp / "trace.txt"
        self.script.write_text(verify.fixture_script(64), encoding="ascii")
        self.ext = ".exe" if os.name == "nt" else ""
        self.bin = verify.FIXTURE / "out"

    def headless(self, count):
        subprocess.run([self.bin / ("headless" + self.ext), "--image", self.image,
                        "--script", self.script, "--frames", str(32 + count + 6),
                        "--from", "32", "--log", self.trace], check=True, capture_output=True, timeout=90)

    def trial(self, progress="0"):
        return subprocess.run([self.bin / ("rollback_trial" + self.ext), self.image, self.script, self.trace],
                              text=True, capture_output=True, timeout=90,
                              env={**os.environ, "S4_ROLLBACK_PROGRESS": progress})

    def test_progress_reports_only_confirmed_intervals(self):
        self.headless(251)
        result = self.trial("1")
        self.assertEqual(result.returncode, 0, result.stderr)
        verify.parse_trial(result.stdout, 251)
        rows = [dict(field.split("=") for field in line.split()[1:])
                for line in result.stderr.splitlines() if line.startswith("PROGRESS ")]
        self.assertEqual(len(rows), 2)
        for row, (done, first, last) in zip(rows, [(250, 32, 281), (251, 282, 282)]):
            self.assertEqual([int(row[k]) for k in ("confirmed", "total", "first", "last")],
                             [done, 251, first, last])
            self.assertTrue(first <= int(row["slowest"]) <= last)
            self.assertGreaterEqual(float(row["max_ms"]), 0)
        self.assertEqual(sum(int(row["at_or_over_12"]) for row in rows),
                         int(result.stdout.split("at_or_over_12=")[1]))
        lines = self.trace.read_text(encoding="ascii").splitlines()
        fields = lines[-2].split()
        fields[5] = f"{int(fields[5],16)^1:016X}"
        lines[-2] = " ".join(fields)
        self.trace.write_text("\n".join(lines) + "\n", encoding="ascii")
        failed = self.trial("1")
        self.assertEqual(failed.returncode, 1)
        self.assertIn("PROGRESS confirmed=250 ", failed.stderr)
        self.assertNotIn("PROGRESS confirmed=251 ", failed.stderr)
        self.assertIn("FAIL frame=288 phase=replay field=heard", failed.stderr)
        self.assertFalse(failed.stdout)
        self.headless(1)
        self.assertNotIn("PROGRESS ", self.trial().stderr)

    def test_wrong_revision_or_build(self):
        self.headless(1)
        trace = self.trace.read_text(encoding="ascii")
        for key in ("revision", "build"):
            with self.subTest(key=key):
                altered = trace.replace(key + " ", key + " mismatch-", 1)
                self.trace.write_text(altered, encoding="ascii")
                result = self.trial()
                self.assertEqual(result.returncode, 2, result.stdout)
                self.assertIn(key + " mismatch", result.stderr)

    def test_short_windows_and_last_confirmation(self):
        for n in [1, 6, 7, 8, 15]:
            with self.subTest(n=n):
                self.headless(n)
                result = self.trial()
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertEqual(verify.parse_trial(result.stdout, n)["confirmed"], n)

    def test_sweep_uses_the_verifiers_actual_straight_trace(self):
        # Exercise the boundary between the two CLIs with the compiled fixture.
        # A straight run has no restore footer. Never synthesize one.
        evidence = self.tmp / "fixture"
        verify_cli = Path(verify.__file__)
        run = subprocess.run([sys.executable, "-B", verify_cli, "--evidence", evidence,
                              "--from-frame", "32", "--frames", "64"],
                             capture_output=True, check=True, text=True, timeout=60)
        result = json.loads(run.stdout)
        self.assertEqual(result["scope"], "synthetic")
        self.assertEqual(result["confirmed"], 64)
        self.assertFalse(result["task7_accepted"])
        reference = evidence / "straight-0.txt"
        self.assertNotIn("restores ", reference.read_text())
        timing = self.tmp / "sweep.txt"
        sweep = ["32", "3", "23", "5"]
        with timing.open("xb") as out:
            subprocess.run([self.bin / ("correction_cost" + self.ext), self.image,
                            evidence / "fixture-input.txt", *sweep, "--match-sweep"],
                           stdout=out, stderr=subprocess.PIPE, check=True, timeout=60)
        analyze = [sys.executable, "-B", verify_cli.with_name("correction_cost.py"),
                   timing, reference, *sweep, "--match-sweep"]
        self.assertNotEqual(subprocess.run(analyze, capture_output=True, timeout=30).returncode, 0)
        analyze.append("--straight-reference")
        # The production CLI also checks that the receipt is external.
        # It must reject this synthetic run even though both logs parse.
        self.assertNotEqual(subprocess.run(analyze, capture_output=True, timeout=30).returncode, 0)
        report = correction_cost.analyze_sweep(timing.read_text().splitlines(),
                                               reference.read_text().splitlines(),
                                               *map(int, sweep), straight_reference=True)
        self.assertEqual(report["samples"], 60)
        self.assertEqual(report["compared_points"], 480)
        self.assertEqual(report["revision"], result["headless"]["revision"])
        self.assertEqual(report["build"], result["headless"]["build"])
        wrong = timing.read_text().splitlines()
        wrong[0] += " mismatched-compiler-flags"
        with self.assertRaisesRegex(ValueError, "mismatched sweep build"):
            correction_cost.analyze_sweep(wrong, reference.read_text().splitlines(),
                                          *map(int, sweep), straight_reference=True)
        self.assertFalse(report["cross_revision"])

    def test_last_replay_and_first_confirmation_faults(self):
        self.headless(5)
        lines = self.trace.read_text(encoding="ascii").splitlines()
        for index, column, expect in [(-2, 5, "frame=42 phase=replay field=heard"),
                                      (11, 2, "frame=32 phase=confirm field=memory")]:
            mutated = lines.copy()
            row = mutated[index].split()
            row[column] = f"{int(row[column], 16) ^ 1:016X}"
            mutated[index] = " ".join(row)
            self.trace.write_text("\n".join(mutated) + "\n", encoding="ascii")
            result = self.trial()
            self.assertEqual(result.returncode, 1)
            self.assertIn(expect, result.stderr)

    def test_different_script_and_missing_footer(self):
        self.headless(1)
        source = self.script.read_text(encoding="ascii")
        self.script.write_text(source + "65 1 gamecube none 0 0 0 0 0 0\n", encoding="ascii")
        self.assertEqual(self.trial().returncode, 2)
        self.script.write_text(source, encoding="ascii")
        self.trace.write_text(self.trace.read_text(encoding="ascii").replace("complete", ""), encoding="ascii")
        self.assertEqual(self.trial().returncode, 2)

    def test_inactive_player_and_stall(self):
        for change in ("0 2 none none 0 0 0 0 0 0", "0 1 gamecube plus 0 0 0 0 0 0"):
            self.script.write_text("s4 input script 1\n0 1 gamecube none 0 0 0 0 0 0\n"
                                   "0 2 pro none 0 0 0 0 0 0\n" + change + "\n", encoding="ascii")
            result = subprocess.run([sys.executable, verify.__file__, "--frames", "7", "--script", self.script],
                                    capture_output=True, text=True, timeout=90)
            self.assertEqual(result.returncode, 1, result.stdout)
            self.assertRegex(result.stderr, r"disconnected|display swap|straight-0 exited 1")


if __name__ == "__main__":
    unittest.main()
