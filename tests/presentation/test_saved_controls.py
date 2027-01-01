"""Synthetic panel comparisons, with no game data."""
# SPDX-License-Identifier: GPL-3.0-or-later
from pathlib import Path
import sys
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/presentation"))
import check_saved_controls as audit


class Controls(unittest.TestCase):
    def setUp(self):
        self.on = (bytes([30])*32, bytes([180])*32, bytes([252])*32)
        self.off = (bytes([157])*32,)*3
        a, b = (self.off, self.on), (self.on, self.off)
        edit = (self.off, self.off)
        self.a = [a, a, edit, a, a]
        self.b = [b, b, edit, b, b]

    def test_distinct(self):
        audit.check([self.a, self.b])
        with self.assertRaises(ValueError):
            audit.check([self.a, self.a])

    def test_leaked_edits(self):
        for step in (1, 3, 4):
            broken = list(self.b)
            broken[step] = broken[2]
            with self.assertRaises(ValueError):
                audit.check([self.a, broken])

    def test_invalid_changes(self):
        for edit in (self.a[0], self.b[0], (self.off, (bytes(32),)*3)):
            self.a[2] = edit
            with self.assertRaises(ValueError):
                audit.check([self.a, self.b])

    def test_resolution(self):
        with patch.object(audit, "read_picture", return_value=(640, 360, b"")):
            with self.assertRaises(ValueError):
                audit.panel("small.bmp")


if __name__ == "__main__":
    unittest.main()
