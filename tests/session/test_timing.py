"""Headless regression checks for timing receipts. Run python tests/session/test_timing.py."""
# SPDX-License-Identifier: GPL-3.0-or-later
import unittest

from pair import FIELDS, Failed, validate_timing


class TimingTest(unittest.TestCase):
    def setUp(self):
        self.report = dict.fromkeys(FIELDS, 0)
        # Matches the aggregate in session_trial.cpp check_times().
        self.report.update(count=3, ticks=5, stalls=2, rewinds=2, replayed=4, max_depth=3,
                           elapsed_us=90000, advance_us=121, max_advance_us=55,
                           rewind_tick_us=95, stalled_tick_us=70, late_ticks=2,
                           late_stalls=1, max_late_us=20000)

    def test_overlap(self):
        validate_timing(self.report)
        validate_timing(dict(self.report, max_late_us=16684))
        validate_timing(dict(self.report, max_late_us=16683, late_ticks=0, late_stalls=0))

    def test_zero_resolution(self):
        validate_timing(dict(self.report, advance_us=0, max_advance_us=0,
                             rewind_tick_us=0, stalled_tick_us=0))

    def test_reject_inconsistent(self):
        for changes in (
            dict(ticks=4), dict(stalls=0), dict(stalls=1), dict(rewinds=1, replayed=3),
            dict(rewinds=0, replayed=0, max_depth=0), dict(max_depth=8), dict(replayed=3),
            dict(replayed=7), dict(max_advance_us=20), dict(elapsed_us=120),
            dict(max_late_us=16683), dict(max_late_us=90001), dict(late_ticks=6),
            dict(late_ticks=0, late_stalls=0), dict(late_stalls=3), dict(late_ticks=5),
            dict(rewind_tick_us=-1), dict(stalled_tick_us=True), dict(advance_us=276),
            dict(rewind_tick_us=111), dict(stalled_tick_us=111),
            dict(advance_us=250, rewind_tick_us=10),
        ):
            with self.subTest(changes=changes), self.assertRaises(Failed):
                validate_timing(dict(self.report, **changes))


if __name__ == "__main__":
    unittest.main()
