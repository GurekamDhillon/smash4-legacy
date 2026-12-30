"""Inputs constructed here. No owner data or title process required."""
# SPDX-License-Identifier: GPL-3.0-or-later
import csv
from io import StringIO
import struct
import unittest

import compare_roster_trace as oracle


RULES = dict(air_dodge_speed=3.1, air_dodge_decay=.9, air_dodge_landing_lag=10)
DASH = oracle.Dash(1., .25, 2., 3., .125, .5)
SEATS = (oracle.Profile(8, (10,) * 5, DASH), oracle.Profile(10, (16,) * 5))


def route():
    return list(oracle.trial_rows(1, SEATS, 0, 1, 1, RULES))


def check(rows):
    stream = StringIO()
    csv.writer(stream).writerows([oracle.HEADER, *rows])
    stream.seek(0)
    return oracle.compare(stream, route())


class RosterComparison(unittest.TestCase):
    def test_dash_taper_braking_and_clamp(self):
        # Synthetic exact fractions. Entry from a positive slide, then
        # untapered dash, two tapered run inputs, release, and a full stop.
        speed = 1.625
        for age, expected in enumerate((1., 1.25, 1.296875, 1.3408203125, 1.2158203125)):
            speed = DASH.advance(speed, age)
            self.assertEqual(speed, expected)
        self.assertEqual(DASH.advance(.0625, 10), 0)
        self.assertEqual(DASH.advance(2.25, 1), 2.125)
        self.assertEqual(DASH.advance(1.9375, 1), 2.)
        self.assertEqual(DASH.advance(1., 0), 1.25)

    def test_schedule_and_manual_replay(self):
        rows = route()
        counts = check(rows)
        self.assertEqual(counts["seat_frames"], 104)
        self.assertEqual(counts["replayed_ticks"], 14)
        self.assertEqual((counts["dash"], counts["run"], counts["brake"]), (2, 2, 24))
        self.assertEqual(rows[2][10], 0)
        self.assertEqual(rows[3][10], 16)
        self.assertEqual((rows[8][13], rows[9][13]), (5, 8))
        self.assertEqual((rows[8][18], rows[9][18]), (0, oracle.f32(.85)))
        self.assertEqual(rows[24][9:13], (3, 32, 60, -80))
        self.assertEqual(rows[31][9:13], (2, 32, -60, -80))
        self.assertEqual((rows[28][14], rows[35][14]), (2, 3))
        self.assertEqual(rows[48][15:17], (2, 1.))
        self.assertEqual(rows[52][15:17], (3, 1.296875))
        self.assertEqual(rows[56][15:17], (4, 1.2158203125))

    def test_one_ulp_of_post_entry_speed_disagreement_is_detected(self):
        for tick in (26, 27, 29):
            rows = [list(row) for row in route()]
            idx = 2 * (tick - 1)
            word, = struct.unpack(">I", struct.pack(">f", rows[idx][16]))
            rows[idx][16], = struct.unpack(">f", struct.pack(">I", word + 1))
            with self.subTest(tick=tick), self.assertRaisesRegex(ValueError, f"frame {tick}, seat 0: vx"):
                check(rows)

    def test_reject_missing_extra_and_reordered_rows(self):
        rows = route()
        for bad in (rows[:-1], rows + rows[:1], rows[::-1], [rows[0]] + rows):
            with self.assertRaises(ValueError):
                check(bad)

    def test_reject_mismatched_input_clock_state_or_output(self):
        for col in range(len(oracle.HEADER)):
            rows = [list(row) for row in route()]
            rows[31][col] = "nan" if col >= 16 else -999
            with self.subTest(column=col), self.assertRaisesRegex(ValueError, "frame 16, seat 1"):
                check(rows)


if __name__ == "__main__":
    unittest.main()
