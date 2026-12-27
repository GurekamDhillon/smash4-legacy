"""What tools/card_check.py says about the screens of a run, with made-up numbers. Run: python tests/driver/test_card_check.py
SPDX-License-Identifier: GPL-3.0-or-later"""
import contextlib
import io
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import card_check


class Judge(unittest.TestCase):
    def judge(self, change=lambda frame: 700, last=3530, timed=False, samples=False, keep=lambda frame: True):
        with tempfile.TemporaryDirectory() as folder:
            lines = [f"{f} {change(f)} 1" for f in range(1, last) if keep(f)]
            (Path(folder) / "screens.txt").write_text("\n".join(["frame lit_per_1000 changed", *lines]) + "\n")
            said = io.StringIO()
            with contextlib.redirect_stdout(said):
                good = card_check.judge(Path(folder), timed, samples)
            return good, said.getvalue()

    def test_a_good_run(self):
        good, said = self.judge()
        self.assertTrue(good)
        self.assertIn("PAUSED 3210-3399: 190 screens, 0 black", said)

    def test_the_two_paused_frames(self):
        for frame in (3230, 3520):
            good, said = self.judge(lambda f: 0 if f == frame else 700)
            self.assertFalse(good)
            self.assertIn(f"1 black at [{frame}]", said)

    def test_a_swap_without_a_picture_counts_as_black(self):
        self.assertFalse(self.judge(lambda f: -1 if f == 3300 else 700)[0])

    def test_black_loading_screens_are_fine(self):
        self.assertTrue(self.judge(lambda f: 0 if f < 1400 or 2800 < f < 2900 else 700)[0])

    def test_a_picture_that_stops_coming(self):
        good, said = self.judge(keep=lambda f: not 3250 <= f < 3350)
        self.assertFalse(good)
        self.assertIn("100 frames in a row without a new one", said)

    def test_the_whole_timed_match(self):
        self.assertTrue(self.judge(lambda f: 0 if 10640 < f < 10660 else 700, 12101, timed=True)[0])
        self.assertFalse(self.judge(lambda f: 0 if f == 9000 else 700, 12101, timed=True)[0])

    def test_samples_have_gaps(self):
        wanted = {f - k for f in (3230, 3520) for k in range(3)}
        self.assertTrue(self.judge(samples=True, keep=lambda f: f in wanted)[0])

    def test_nothing_known(self):
        with tempfile.TemporaryDirectory() as folder, contextlib.redirect_stdout(io.StringIO()):
            self.assertFalse(card_check.judge(Path(folder), False, False))


if __name__ == "__main__":
    unittest.main()
