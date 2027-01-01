"""Synthetic continuous-window checks."""
# SPDX-License-Identifier: GPL-3.0-or-later
from io import StringIO
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
from match_pacing import costs, main, measure
from run_evidence import SCREENS, TIMES, WINDOWS


class Pacing(unittest.TestCase):
    def setUp(self):
        self.times = dict.fromkeys(range(10, 30), 10.)
        self.screens = {f: {"tv": ("new", 500, 1), "gamepad": ("new", 500, 0)} for f in self.times}

    def test_stalls(self):
        self.times.update({11: 17., 14: 20., 15: 83.})
        self.screens[14]["tv"] = ("old", -1, 0)
        self.assertEqual(measure(self.times, self.screens, 10, 29),
                         (20000 / 290, 20., 3, 2, 14, 19, 0))

    def test_threshold(self):
        self.times.update({11: 16.666, 12: 16.667})
        self.assertEqual(measure(self.times, self.screens, 11, 12)[2:5], (1, 1, 12))
        self.assertEqual(measure(self.times, self.screens, 13, 13)[2:5], (0, 0, None))

    def test_cumulative_misses(self):
        rows = {10: (21., 17., 3., 1.), 11: (21., 13., 7., 1.),
                12: (18., 12., 3., 3.), 13: (16., 10., 5., 1.)}
        self.assertEqual(costs(rows, 10, 13), ((13., 4.5, 1.5), (1, 1, 1)))
        rows[12] = (18., 13., 3., 3.)
        with self.assertRaises(ValueError):
            costs(rows, 10, 13)

    def test_isolated_rematch(self):
        rows = dict.fromkeys(range(13163, 14601), (15., 10., 4., 1.))
        screens = dict.fromkeys(rows, self.screens[10])
        with patch("match_pacing.read_timing_rows", return_value=rows), \
             patch("match_pacing.read_screens", return_value=screens), \
             patch("builtins.print") as output, patch("sys.stderr"), \
             patch.object(sys, "argv", ["match_pacing", ".", "--window", "rematch", "--costs"]):
            main()
            self.assertIn("rematch 13163-14600  66.67 FPS", output.call_args_list[-2].args[0])
            with patch.object(sys, "argv", ["match_pacing", "."]), self.assertRaises(SystemExit):
                main()
            rows.pop(14600)
            with self.assertRaises(SystemExit):
                main()

    def test_missing_data(self):
        for rows in (self.times, self.screens):
            old = rows.pop(20)
            with self.assertRaises(ValueError):
                measure(self.times, self.screens, 10, 29)
            rows[20] = old
        self.times[10] = 0.
        with self.assertRaises(ValueError):
            measure(self.times, self.screens, 10, 10)


class VerifyPacing(unittest.TestCase):
    """Exercise the real CLI parsers with a small, private, synthetic route."""
    phases = (("route", 10, 17), ("combat", 11, 12), ("results", 13, 14), ("rematch", 15, 17))

    def setUp(self):
        folder = TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.path = Path(folder.name)
        self.drawn = "10 17 8 8 0"
        self.samples = {f: "1 new 500 1 new 500 1" for f in range(10, 18)}
        self.times = dict.fromkeys(self.samples, "20.000 11.000 8.000 1.000")

    def report(self, *args, error=None):
        if self.drawn is not None:
            (self.path / "windows.txt").write_text(
                "s4 drawn windows 1\nwarm_up 2\nscene_clears_on 0\nscene_clears 0\n"
                f"{WINDOWS}\n{self.drawn}\n", encoding="utf8")
        for name, header, rows in (("times", TIMES, self.times), ("screens", SCREENS, self.samples)):
            (self.path / f"{name}.txt").write_text(
                header + "\n" + "".join(f"{f} {value}\n" for f, value in rows.items()), encoding="utf8")
        with patch("match_pacing.WINDOWS", self.phases), \
             patch.object(sys, "argv", ["match_pacing", str(self.path), *args]), \
             patch("sys.stdout", new_callable=StringIO) as out, patch("sys.stderr", new_callable=StringIO) as err:
            if error is None:
                main()
            else:
                with self.assertRaises(SystemExit) as failure:
                    main()
                self.assertEqual(failure.exception.code, 2)
                self.assertIn(error, err.getvalue())
                self.assertEqual(out.getvalue(), "")
            return out.getvalue()

    def test_slow_route_and_enclosed_window(self):
        self.samples[11] = "1 new 0 0 new 0 0"
        report = self.report("--verify")
        self.assertIn("50.00 FPS", report)
        self.assertIn("late 8/8", report)
        self.assertIn("mean ms 11.000 / 8.000 / 1.000  late 0 / 8 / 0", report)
        only = self.report("--verify", "--window", "rematch", "--costs")
        self.assertIn("rematch 15-17", only)
        self.assertNotIn("combat", only)
        self.drawn = "15 17 13 3 0"
        self.assertIn("rematch 15-17", self.report("--verify", "--window", "rematch"))
        self.report("--verify", error="no continuous drawn window")

    def test_separate_drawn_intervals_require_exact_times(self):
        self.drawn = "10 12 8 3 0\n15 17 13 3 0"
        self.report("--drawn", error="timer rows")
        del self.times[13], self.times[14]
        report = self.report("--drawn")
        self.assertIn("drawn 10-12", report)
        self.assertIn("drawn 15-17", report)
        self.report("--verify", error="incomplete times")
        del self.times[17]
        self.report("--drawn", error="timer rows")

    def test_extended_checks_each_phase_and_keeps_distinct_costs(self):
        phases = (("extended", 10, 17), ("rematch", 10, 11), ("active", 12, 15), ("scores", 16, 17))
        with patch("match_pacing.EXTENDED", phases):
            self.times[10] = "20.000 3.000 16.000 1.000"
            report = self.report("--extended", "--verify")
            self.assertIn("mean ms 10.000 / 9.000", report)
            self.assertIn("mean ms 7.000 / 12.000", report)
            self.samples[17] = "1 new 500 1 new 500 0"
            self.report("--extended", "--verify", error="no visible gamepad change within 16-17")

    def test_missing_windows_remains_diagnostic_by_default(self):
        self.drawn = None
        self.assertIn("50.00 FPS", self.report())
        self.report("--verify", error="windows.txt")

    def test_drawn_record(self):
        for drawn, reason in (("bad", "windows.txt"), ("10 17 8 7 0", "incomplete draw"),
                              ("10 17 9 8 0", "incomplete draw"),
                              ("10 12 8 3 0\n14 17 12 4 0", "no continuous drawn window")):
            with self.subTest(record=drawn):
                self.drawn = drawn
                self.report("--verify", error=reason)

    def test_screen_evidence(self):
        for sample, reason in (("0 new 500 1 new 500 1", "no swap"),
                               ("1 old -1 0 new 500 1", "no fresh tv"),
                               ("1 new 500 1 unknown -1 0", "no fresh gamepad"),
                               ("1 new 500 1 empty -1 0", "no fresh gamepad"),
                               ("1 new 500 1 new -1 1", "no fresh gamepad")):
            with self.subTest(sample=sample):
                self.samples[11] = sample
                self.report("--verify", error=reason)
        self.samples.pop(11)
        self.report("--verify", error="incomplete times or screens")

    def test_first_signature_and_dark_change_do_not_prove_activity(self):
        self.samples[14] = "1 new 500 0 new 500 1"
        self.report("--verify", "--window", "route", error="no visible tv change within 13-14")
        self.samples[14] = "1 new 500 1 new 0 1"
        self.report("--verify", error="no visible gamepad change within 13-14")
        self.assertIn("rematch", self.report("--verify", "--window", "rematch"))

    def test_costs_always_checked_in_verify_mode(self):
        self.times[11] = "20.000 1.000 8.000 1.000"
        self.assertIn("50.00 FPS", self.report())
        self.report("--verify", error="inconsistent timer categories at frame 11")
        self.times[11] = "0.000 0.000 0.000 0.000"
        self.report("--verify", error="no elapsed time at frame 11")
        self.times = dict.fromkeys(self.times, "20.000 19.000 0.000 1.000")
        self.report("--verify", error="no measured game or drawing time")


if __name__ == "__main__":
    unittest.main()
