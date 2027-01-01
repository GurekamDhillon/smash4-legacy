"""Synthetic regression cases for the two-match diagnostic."""
# SPDX-License-Identifier: GPL-3.0-or-later
import contextlib
import io
import struct
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace

sys.path.insert(0, str(Path(__file__).resolve().parent))
import continuous_swaps as route


class Swaps(unittest.TestCase):
    summary = ["DRAWN 2 of 3 draws,", "APPROXIMATE 1 draws with a fallback",
               "25421 frames in 400.0 s, 25138 pictures asked for"]

    def test_sparse_counter(self):
        guest, draws = route.counters(["DRAWN 0 of 0 draws,", "GUEST_SWAP 2628 9 9",
                                        "GUEST_SWAP 23240 17 18", *self.summary])
        self.assertEqual(draws, (2, 3, 1))
        self.assertEqual(guest.get(2628), 0)
        self.assertEqual(guest.get(23240), 1)
        self.assertIsNone(guest.get(23241))
        self.assertEqual(route.counters(self.summary)[0], {})

    def test_incomplete_or_invalid(self):
        for lines in (self.summary[:-1], ["GUEST_SWAP 2628 1", *self.summary],
                      ["GUEST_SWAP 2628 1 0", *self.summary],
                      ["GUEST_SWAP 2628 1 1"] * 2 + self.summary):
            with self.assertRaises(ValueError):
                route.counters(lines)

    def capture(self, folder):
        folder.mkdir()
        pictures = folder / "pictures"
        pictures.mkdir()
        for name in route.DISPLAYS:
            bmp = bytearray(58)
            struct.pack_into("<2sI4xI4xiiHH", bmp, 0, b"BM", 58, 54, 1, -1, 1, 32)
            (pictures / f"2628-{name}.bmp").write_bytes(bmp)
        log = SimpleNamespace(header=dict.fromkeys(route.SAME_ROUTE, "test"), rows={25420: []})
        return SimpleNamespace(folder=folder, log=log, draws=(2, 2, 0),
                               screens={2628: dict(tv=("old", -1, 0), gamepad=("old", -1, 0), swaps=0)})

    def test_compare_both_displays(self):
        with tempfile.TemporaryDirectory() as tmp, contextlib.redirect_stdout(io.StringIO()) as out:
            a, b = (self.capture(Path(tmp) / name) for name in ("a", "b"))
            self.assertTrue(route.compare(a, b))
            b.screens[2628]["tv"] = ("new", 50, 1)
            self.assertFalse(route.compare(a, b))
            self.assertIn("tv first screen row difference: 2628", out.getvalue())
            b.screens = a.screens
            path = b.folder / "pictures/2628-gamepad.bmp"
            path.write_bytes(path.read_bytes()[:-1] + b"\x01")
            self.assertFalse(route.compare(a, b))
            self.assertIn("gamepad differing captures 1/1, first 2628", out.getvalue())
            b.log.header["script"] = "different"
            with self.assertRaises(ValueError):
                route.compare(a, b)


if __name__ == "__main__":
    unittest.main()
