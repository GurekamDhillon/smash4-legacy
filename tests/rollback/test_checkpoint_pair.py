"""Negative controls for the shared-route loopback diagnostic.
SPDX-License-Identifier: GPL-3.0-or-later
"""
from pathlib import Path
import subprocess
import tempfile
import unittest

from checkpoint_pair import split
from peers import check_frame, EXT
from verify import Failed, FIXTURE

HEADER = "s4 input script 1\n"
BOTH = HEADER + "0 1 gamecube none 0 0 0 0 0 0\n0 2 pro none 0 0 0 0 0 0\n"
FUTURE = "40 2 pro plus 0 0 0 0 0 0\n"


class RouteChecks(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.script = self.root / "route"
        self.script.write_text(BOTH + FUTURE, encoding="ascii")

    def test_no_route_input_after_origin(self):
        own, prefix, linear = split(self.root, self.script, 40, 36)
        self.assertEqual(prefix.read_text(), BOTH)
        self.assertNotIn("plus", linear.read_text())
        joined = []
        for player, path in enumerate(own, 1):
            for line in path.read_text().splitlines()[1:]:
                frame, slot, rest = line.split(" ", 2)
                self.assertEqual(int(slot), player)
                joined.append((int(frame) + 40, player, rest))
        self.assertEqual(linear.read_text(), BOTH + "".join(
            f"{n} {slot} {pad}\n" for n, slot, pad in sorted(joined)))

    def test_missing_or_disconnected_player(self):
        for text in (HEADER, BOTH.replace("0 2 pro", "0 2 none"), BOTH.replace("0 2 pro", "0 3 pro")):
            self.script.write_text(text, encoding="ascii")
            with self.assertRaises(Failed):
                split(self.root, self.script, 40, 36)

    def test_any_single_different_value_stops_confirmation(self):
        row = ["40", "41", "A", "B", "C", "D"]
        for i in range(6):
            actual = row[:]
            actual[i] = "0000"
            with self.assertRaises(Failed):
                check_frame(actual, [row], 1, 0)
        with self.assertRaises(Failed):
            check_frame(row, [row], 0, 1)

    def test_binary_rejects_leaks_and_bad_origin(self):
        exe = FIXTURE.parent / "session" / "driver" / ("peer_trial" + EXT)
        if not exe.is_file():
            self.skipTest("build session/driver/peer_trial first")
        own, prefix, both = split(self.root, self.script, 40, 36)
        for local, route, origin, why in (
            (both, prefix, "40", "opponent input leaked"),
            (own[0], self.script, "40", "future input leaked"),
            (own[0], prefix, "0", ""),
            (own[0], prefix, "40xyz", ""),
            (own[0], prefix, "18446744073709551615", ""),
        ):
            r = subprocess.run([exe, FIXTURE / "gen/image.bin", local, "0", "36", "1",
                                "--from-checkpoint", route, origin], timeout=10,
                               stdin=subprocess.DEVNULL, capture_output=True, text=True)
            self.assertEqual(r.returncode, 1 if why else 2)
            self.assertIn(why, r.stderr)
            self.assertFalse(r.stdout)


if __name__ == "__main__":
    unittest.main()
