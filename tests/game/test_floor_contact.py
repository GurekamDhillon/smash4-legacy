# SPDX-License-Identifier: GPL-3.0-or-later
"""Small synthetic floor-contact checks, independent of private captures."""
import math
import unittest
from dataclasses import replace

if __package__:
    from .floor_contact import Sample, validate
else:
    from floor_contact import Sample, validate


class FloorContact(unittest.TestCase):
    def setUp(self):
        self.window = (
            Sample(1, 9, 4.25, 14, (), -6, 0, -2),
            Sample(1, 10, 4, 23, (23,), -6, 0, 0),
            Sample(1, 11, 4, 23, (), -6, 0, 0),
        )
        self.ref = dict(owner=1, frame=10, action=23, origin=(-6, 4), incoming=-2)

    def test_three_supported_landings(self):
        for seat in (0, 1):
            for action in (22, 23, 24):
                a, b, c = self.window
                validate((replace(a, owner=seat), replace(b, owner=seat, status=action, writes=(action,)),
                          replace(c, owner=seat, status=action)), **dict(self.ref, owner=seat, action=action))

    def test_bad_reference(self):
        for spec in (dict(owner=0), dict(frame=8), dict(action=10), dict(incoming=0),
                     dict(incoming=-1), dict(incoming=-math.inf), dict(origin=(-6, math.nan))):
            with self.subTest(spec=spec), self.assertRaises(ValueError):
                validate(self.window, **dict(self.ref, **spec))

    def test_order(self):
        a, b, c = self.window
        for rows in ((a, b), (a, c, b), (a, b, b), (a, b, c, c)):
            with self.assertRaises(ValueError):
                validate(rows, **self.ref)

    def test_wrong_sample(self):
        for index, edits in (
            (0, dict(height=4)), (0, dict(vy=0)), (0, dict(owner=0)),
            (1, dict(height=3)), (1, dict(height=math.inf)), (1, dict(vx=1)),
            (1, dict(writes=(22, 23))), (1, dict(status=22)), (1, dict(writes=())),
            (2, dict(height=5)), (2, dict(vy=-1)), (2, dict(x=0)), (2, dict(writes=(23,))),
        ):
            modified = list(self.window)
            modified[index] = replace(modified[index], **edits)
            with self.subTest(index=index, edits=edits), self.assertRaises(ValueError):
                validate(modified, **self.ref)


if __name__ == "__main__":
    unittest.main()
