"""Reject inconsistent CPU rollback reports without running a game."""
# SPDX-License-Identifier: GPL-3.0-or-later
from copy import deepcopy
import unittest

from title_cpu import graphics


class CpuReports(unittest.TestCase):
    def setUp(self):
        game = dict(confirmed=60, swaps=60, depth=7, replayed=7, presented=0,
                    cpu=dict(captures=60, followed=6, redrawn=0, scan_swaps=61,
                             draws=0, rendered=0, last_swap_frame=60,
                             width=0, height=0, tv_digest=None))
        self.fixture = [game, deepcopy(game)]
        self.title = deepcopy(self.fixture)
        for g in self.title:
            g["cpu"].update(draws=70, rendered=70, width=320, height=240, tv_digest="a"*64)

    def test_modes(self):
        for reports, synthetic in ((self.fixture, True), (self.title, False)):
            graphics(reports, 60, synthetic=synthetic, stress=True)
            with self.assertRaises(RuntimeError):
                graphics(reports, 60, synthetic=not synthetic, stress=True)

    def test_unconfirmed_or_displaced(self):
        for patch in (dict(last_swap_frame=59), dict(captures=0), dict(scan_swaps=0),
                      dict(rendered=69), dict(followed=8), dict(redrawn=True),
                      dict(width=0), dict(height=239), dict(tv_digest="b"*64)):
            with self.subTest(patch=patch), self.assertRaises(RuntimeError):
                reports = deepcopy(self.title)
                reports[1]["cpu"].update(patch)
                graphics(reports, 60, synthetic=False, stress=True)

    def test_missing_or_miscounted(self):
        for patch in (dict(confirmed=59), dict(presented=1), dict(swaps=0)):
            with self.subTest(patch=patch), self.assertRaises(RuntimeError):
                reports = deepcopy(self.title)
                reports[0].update(patch)
                graphics(reports, 60, synthetic=False, stress=False)
        with self.assertRaises(RuntimeError):
            graphics(self.title[:1], 60, synthetic=False, stress=False)
        self.fixture[0]["cpu"]["scan_swaps"] += 1
        with self.assertRaises(RuntimeError):
            graphics(self.fixture, 60, synthetic=True, stress=False)

    def test_full_correction_required_under_stress(self):
        self.title[0]["cpu"]["followed"] = 5
        self.title[1]["depth"] = 6
        with self.assertRaises(RuntimeError):
            graphics(self.title, 60, synthetic=False, stress=True)


if __name__ == "__main__":
    unittest.main()
