"""Synthetic revision comparisons. No game or actor data required."""
# SPDX-License-Identifier: GPL-3.0-or-later
from collections import Counter
from pathlib import Path
import struct
import sys
import unittest
from unittest.mock import Mock
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"tools"))
import ground_revision as revision


def hit(arg=0):
    g = revision.ground
    return (struct.pack(">II", 0xB738EABD, arg) + bytes(23*4)
            + struct.pack(">IfII", g.ABS, 5, g.CLEAR, g.moves.END))


def row(value=0, arg=0):
    return None, [(1, 2, value, 4, 5, 6)], hit(arg)


class TestRevision(unittest.TestCase):
    def compare(self, current, old, label="catchattack"):
        counts = Counter()
        revision.compare(counts, label, current, old)
        return counts

    def test_duplicate_signed_rows_in_actual_order(self):
        key = zlib.crc32(b"attack11")
        params = bytearray(50)
        params[26:38:2] = bytes((0, 127, 128, 252, 254, 255))
        params[38:50:2] = bytes((1, 2, 3, 4, 5, 6))
        ids = (13, key, key)
        self.assertEqual(revision.fields(ids, params, "attack11"),
                         [(0, 127, -128, -4, -2, -1), (1, 2, 3, 4, 5, 6)])
        self.assertEqual(revision.fields(ids, params, "catch"), [])

    def test_missing_or_ambiguous_motion_is_never_filled(self):
        missing = ("missing_motion", [], None)
        duplicate = ("ambiguous_motion", row()[1]*2, hit())
        self.assertEqual(self.compare(missing, None)["gap_update_only"], 1)
        self.assertEqual(self.compare(missing, row())["gap_repeated"], 0)
        result = self.compare(duplicate, duplicate)
        self.assertEqual(result["gap_repeated_equal_fields"], 1)
        self.assertNotIn("zero", result)

    def test_zero_can_change_on_identical_script(self):
        result = self.compare(row(1), row())
        self.assertEqual(result["zero_to_positive_same_script"], 1)
        self.assertEqual(result["zero"], 0)
        self.assertEqual(self.compare(row(-1), row())["negative"], 1)
        self.assertEqual(self.compare(row(), None)["zero_update_only"], 1)

    def test_timing_match_does_not_require_identical_operands(self):
        result = self.compare(row(0, 2), row())
        self.assertEqual(result["zero_same_body"], 0)
        self.assertEqual(result["zero_matching_events"], 1)
        self.assertEqual(result["zero_same_six_fields"], 1)
        self.assertEqual(result["zero_in_both"], 1)

    def test_unsupported_or_aerial_is_never_a_ground_event(self):
        unsupported = None, row()[1], bytes(4) + hit()
        self.assertEqual(self.compare(unsupported, unsupported)["zero_matching_events"], 0)
        self.assertNotIn("zero_with_event", self.compare(row(), row(), "attackairn"))

    def test_read_bounds_and_update_provenance(self):
        view = Mock()
        view.files = {"x": (0, 5, 25 << 20, 0)}
        with self.assertRaises(ValueError):
            revision.resource(view, "x")
        view.files["x"] = (0, 5, 7, 0)
        view.patch = Path("patch")
        view.package.return_value = (Path("base/other"), 0, 5)
        with self.assertRaises(ValueError):
            revision.resource(view, "x", patch=True)
        view.read.assert_not_called()


if __name__ == "__main__":
    unittest.main()
