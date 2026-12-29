"""Synthetic special source cross-checks, no title data required."""
# SPDX-License-Identifier: GPL-3.0-or-later
from pathlib import Path
import struct
import sys
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from hero_moves import END
import special_review as review

SCRIPT = struct.pack(">II", 1, END)
KEY = review.crc("specialn")
ROW = bytes([2, 1])*6


class SpecialReview(unittest.TestCase):
    def setUp(self):
        self.bins = {channel: {KEY: SCRIPT} for channel in ("sound", "expression", "game", "effect")}

    def classify(self, *rows):
        return review.duplicate(KEY, [KEY]*len(rows), bytes(13)+b"".join(rows), self.bins)

    def test_equal_values_all_cues(self):
        self.assertEqual(self.classify(ROW, ROW), "equal_fields_all_channels")
        self.bins["effect"].clear()
        self.assertEqual(self.classify(ROW, ROW), "equal_fields_partial_channels")

    def test_last_field_on_last_row(self):
        self.assertEqual(self.classify(ROW, ROW, ROW, ROW[:-1]+b"\x05"), "conflicting_fields")
        with self.assertRaises(ValueError):
            self.classify(ROW, ROW[:-1])
        with self.assertRaises(ValueError):
            self.classify(ROW, ROW[:-2]+b"\x03\x01")

    def test_single_or_missing_body(self):
        with self.assertRaises(ValueError):
            self.classify(ROW)
        self.bins["game"].clear()
        with self.assertRaises(ValueError):
            self.classify(ROW, ROW)

    def test_invalid_auxiliary(self):
        self.bins["sound"][KEY] = SCRIPT[:-4]
        with self.assertRaises(ValueError):
            self.classify(ROW, ROW)

    def test_stale_cause_and_labels(self):
        labels = {"specialn": "duplicate_motion"}
        row = dict(labels={"duplicate_motion": 1}, reason="duplicate_motion_with_script_equal_fields")
        args = ("fixture", labels, row, [KEY]*2, bytes(13)+ROW*2, self.bins, None)
        self.assertEqual(review.verify_family(*args), row["reason"])
        row["reason"] = "duplicate_motion_with_script_different_fields"
        with self.assertRaises(ValueError):
            review.verify_family(*args)
        row["labels"] = {"linked": 1}
        with self.assertRaises(ValueError):
            review.verify_family(*args)

    def test_weapon_namespace(self):
        path = "fighter/fixture/script/animcmd/weapon/test/sound.bin"
        header = b"ACMD\0\0\0\2" + struct.pack(">IIII", 1, 0, KEY, 24)
        files = {path: header + SCRIPT, path.replace("test/", "other/").replace("sound", "effect"): header + SCRIPT}
        with (patch.dict(review.special.ARTICLES, {("fixture", "specialn"): "test"}),
              patch.object(review.special, "article_link", return_value=True) as matched):
            self.assertEqual(review.weapon("fixture", "specialn", files.__getitem__, files), {"sound"})
            matched.return_value = False
            with self.assertRaises(ValueError):
                review.weapon("fixture", "specialn", files.__getitem__, files)


if __name__ == "__main__":
    unittest.main()
