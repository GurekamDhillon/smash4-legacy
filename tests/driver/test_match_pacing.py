"""Synthetic continuous-window checks."""
# SPDX-License-Identifier: GPL-3.0-or-later
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
from match_pacing import measure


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
