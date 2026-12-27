# SPDX-License-Identifier: GPL-3.0-or-later
import unittest

from peers import Failed, correction_summary


class PeerCostTests(unittest.TestCase):
    rows = [(7, 7, 1, 11_999_999), (8, 7, 0, 35), (9, 7, 1, 12_000_000), (13, 3, 1, 27)]
    stats = {"rewinds": 4, "replayed": 24, "deepest": 7}

    def test_forward_frame_is_separate(self):
        shallow, stopped, advancing = correction_summary(self.rows, self.stats)
        self.assertEqual((shallow["replay_depth"], stopped["forward_steps"]), (3, 0))
        self.assertEqual(stopped["max_ns"], 35)
        self.assertEqual(advancing, dict(replay_depth=7, forward_steps=1, samples=2,
                                         p50_ns=11_999_999, p95_ns=12_000_000, p99_ns=12_000_000,
                                         max_ns=12_000_000, at_or_over_12_ms=1))

    def test_empty_only_when_no_rewinds(self):
        self.assertEqual(correction_summary([], dict.fromkeys(self.stats, 0)), [])
        for field in self.stats:
            with self.subTest(field=field), self.assertRaises(Failed):
                correction_summary(self.rows, {**self.stats, field: self.stats[field]-1})

    def test_rejects_nonmonotonic_ticks_or_impossible_samples(self):
        for last in ((9,3,1,27), (13,3,2,27), (13,3,0,0), (13,3,0,2**63)):
            with self.subTest(last=last), self.assertRaises(Failed):
                correction_summary([*self.rows[:-1], last], self.stats)
