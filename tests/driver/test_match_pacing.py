"""Synthetic continuous-window checks."""
# SPDX-License-Identifier: GPL-3.0-or-later
from pathlib import Path
import sys
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
from match_pacing import costs, main, measure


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


if __name__ == "__main__":
    unittest.main()
