"""Synthetic jump records. Run with unittest discover -s tests/game -p test_jump_recovery.py.
SPDX-License-Identifier: GPL-3.0-or-later
"""
from dataclasses import replace
import unittest

if __package__:
    from .jump_recovery import Recovery, Tick, first_tap, measure
else:
    from jump_recovery import Recovery, Tick, first_tap, measure


class JumpRecoveryTest(unittest.TestCase):
    def setUp(self):
        self.steps = [
            Tick(0, 34, 8, 23, (23,)),
            Tick(0, 35, 8, 23, ()),
            Tick(0, 36, 8, 10, (10,)),
            Tick(0, 37, 8, 10, ()),
            Tick(0, 38, 8, 10, ()),
            Tick(0, 39, 9, 11, (11,)),
        ]

    def test_simple_and_buffered(self):
        for landing in (22, 23, 24):
            for order in ((11,), (11, 12), (11, 13)):
                path = self.steps.copy()
                path[0] = replace(path[0], status=landing, writes=(landing,))
                path[1] = replace(path[1], status=landing)
                path[-1] = replace(path[-1], status=order[-1], writes=order)
                self.assertEqual(measure(path, landing, 3), Recovery(2, 5, len(order) > 1))

    def test_require_full_takeoff(self):
        for order in ((), (12,), (13,), (13, 11), (11, 11), (11, 12, 13)):
            last = replace(self.steps[-1], status=order[-1] if order else 10, writes=order)
            with self.assertRaises(ValueError):
                measure(self.steps[:-1] + [last], 23, 3)
        for steps, duration in ((self.steps[:-1], 3), (self.steps, 4), (self.steps[1:], 3)):
            with self.assertRaises(ValueError):
                measure(steps, 23, duration)

    def test_invalid_tick(self):
        for index, edit in ((0, dict(writes=())), (1, dict(owner=1)), (2, dict(frame=37)),
                            (2, dict(writes=())), (3, dict(writes=(10,))), (4, dict(height=float('nan'))),
                            (4, dict(status=0, writes=(0,))), (5, dict(height=7)), (5, dict(status=12))):
            path = self.steps.copy()
            path[index] = replace(path[index], **edit)
            with self.assertRaises(ValueError):
                measure(path, 23, 3)

    def test_isolated_taps(self):
        for seat, startup, duration in ((0, 14, 5), (1, 16, 4)):
            idle = [Tick(seat, i, 0, 24, (24,) if i == 0 else ()) for i in range(22)]
            idle.append(Tick(seat, 22, 0, 0, (0,)))
            hop = idle[:startup]
            hop.extend(Tick(seat, i, 0, 10, (10,) if i == startup else ())
                       for i in range(startup, startup + duration))
            hop.extend(Tick(seat, i, 1, 11, (11,) if i == startup + duration else ())
                       for i in range(startup + duration, len(idle)))
            args = dict(idle=idle, hop=hop, landing=24, duration=duration)
            k = startup - 10
            sequence = [(i, idle if i < k else hop) for i in range(1, 7)]
            self.assertEqual(first_tap(sequence, **args), k)
            bad = hop.copy()
            bad[-1] = replace(bad[-1], owner=1-seat)
            for trials in ([], [(1, hop)], [(1, idle)], sequence[1:], sequence[:2] + sequence[1:],
                           [(True, idle), (2, hop)], sequence + [(7, idle)], sequence + [(7, bad)]):
                with self.assertRaises(ValueError):
                    first_tap(trials, **args)
            aerial = list(hop)
            j = startup + duration
            aerial[j] = replace(aerial[j], writes=(11, 12), status=12)
            with self.assertRaises(ValueError):
                first_tap(sequence, **dict(args, hop=aerial))

    def test_no_jump(self):
        idle = self.steps[:2] + [Tick(0, n, 8, 0, (0,) if n == 36 else ()) for n in range(36, 40)]
        self.assertIsNone(measure(idle, 23, 3, control=True))
        with self.assertRaises(ValueError):
            measure(idle[:-1] + [replace(idle[-1], writes=(0,))], 23, 3, control=True)
        with self.assertRaises(ValueError):
            measure(self.steps, 23, 3, control=True)
        with self.assertRaises(ValueError):
            measure(idle[:2], 23, 3, control=True)
        with self.assertRaises(ValueError):
            measure([Tick(0, n, 8, 23, (23,) if not n else ()) for n in range(10)], 23, 3, control=True)
