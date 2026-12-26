"""Regression tests using the built fixture only. Run python tests/rollback/test_verify.py -v."""
# SPDX-License-Identifier: GPL-3.0-or-later
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

import verify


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

    def test_identical_incomplete_logs_are_not_accepted(self):
        for variant in [self.good[:-9], self.good + "complete\n", self.good.replace("6 102", "5 102"),
                        self.good.replace("6 102", "6 101"), self.good.replace("6 102", "6 104"),
                        self.good.replace("from 5", "from 4"), self.good.replace("1011223344556677", "bad")]:
            with self.subTest(variant=variant), self.assertRaises(verify.Failed):
                self.read(variant)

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

    def trial(self):
        return subprocess.run([self.bin / ("rollback_trial" + self.ext), self.image, self.script, self.trace],
                              text=True, capture_output=True, timeout=90)

    def test_short_windows_and_last_confirmation(self):
        for n in [1, 6, 7, 8, 15]:
            with self.subTest(n=n):
                self.headless(n)
                result = self.trial()
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertEqual(verify.parse_trial(result.stdout, n)["confirmed"], n)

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
