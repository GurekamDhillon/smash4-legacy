"""Synthetic calibration files only. No player, USB or controller access."""
# SPDX-License-Identifier: GPL-3.0-or-later
from dataclasses import FrozenInstanceError
from itertools import permutations
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from launcher.gc_ports import PortPair


# Deliberately asymmetric centers and travel at each allowed upper bound.
CENTERS = (1, 254, 100, 173, 0, 54)
VALUES = (*CENTERS, *CENTERS[:4], *(255 - c for c in CENTERS))
OTHER = (128, 128, 128, 128, 0, 2, 80, 90, 70, 60, 90, 80, 60, 75, 150, 155)


def row(port, values=VALUES):
    return " ".join(map(str, (port, *values))).encode("ascii")


FIRST = row(4)
SECOND = row(1, OTHER)
PAIR = FIRST + b"\n" + SECOND + b"\n"


class GameCubePorts(unittest.TestCase):
    def setUp(self):
        self.root = Path(self.enterContext(tempfile.TemporaryDirectory()))
        self.path = self.root / "private-filename.txt"

    def read(self, data):
        self.path.write_bytes(data)
        return PortPair.read(self.path)

    def reject(self, data):
        with self.assertRaises(ValueError) as caught:
            self.read(data)
        self.assertNotIn(self.path.name, str(caught.exception))
        self.assertNotIn("private-value", str(caught.exception))

    def test_every_ordered_pair_preserves_seats(self):
        for a, b in permutations(range(1, 5), 2):
            with self.subTest(ports=(a, b)):
                data = row(a) + b"\n" + row(b, OTHER) + b"\n"
                result = self.read(data)
                self.assertEqual(result.ports, (a, b))
                self.assertEqual(result.contents, data)
        for port in range(1, 5):
            self.reject(row(port) + b"\n" + row(port, OTHER))
        for port in (0, 5, 256):
            self.reject(row(port) + b"\n" + SECOND)
            self.reject(FIRST + b"\n" + row(port))

    def test_whitespace_and_decimal_canonicalization(self):
        decorated = b"\t" + b"\v\f\r ".join(b"000" + f for f in FIRST.split()) + b" \t"
        for suffix in (b"", b"\n", b"\r\n", b" \t\r\n\v \f\n\n"):
            result = self.read(decorated + b"\r\n" + SECOND + suffix)
            self.assertEqual(result.contents, PAIR)
            self.assertEqual(result.ports, (4, 1))

    def test_row_and_file_boundaries(self):
        for newline in (b"\n", b"\r\n"):
            data = FIRST.ljust(256) + newline + SECOND.rjust(256) + newline
            self.assertEqual(self.read(data.ljust(1024)).contents, PAIR)
            self.reject(data.ljust(1025))
            self.reject(b" " + data)
            self.reject(FIRST + newline + SECOND.ljust(257))
        self.assertEqual(self.read(FIRST.rjust(256, b"0") + b"\n" + SECOND).contents, PAIR)

    def test_missing_extra_and_non_decimal_fields(self):
        for data in (b"", b"\n", b" " * 1024, FIRST, FIRST + b"\n", b"\n" + PAIR,
                     FIRST + b"\n\n" + SECOND, FIRST + b"\r" + SECOND,
                     PAIR + SECOND, PAIR + b"\0", PAIR + b"#private-value", PAIR + b"\x1a",
                     FIRST + b" 0\n" + SECOND, PAIR[:-5], b"\xef\xbb\xbf" + PAIR):
            self.reject(data)
        for token in (b"+4", b"-4", b"4.0", b"0x04", b"0_4", b"4\x00",
                      b"private-value", b"\xef\xbc\x94", b"\xff", b"4" * 80):
            self.reject(token + PAIR[1:])

    def test_per_axis_boundaries(self):
        self.assertEqual(self.read(PAIR).contents, PAIR)
        # Minimum positive distances and zero trigger centers are also legal.
        minimum = row(4, (1, 1, 1, 1, 0, 0) + (1,) * 10)
        self.assertEqual(self.read(minimum + b"\n" + SECOND).contents,
                         minimum + b"\n" + SECOND + b"\n")
        for index, limit in enumerate(VALUES):
            bad = (255, 256) if index < 6 else (0, limit + 1)
            if index < 4:
                bad += (0,)
            for value in bad:
                with self.subTest(index=index, value=value):
                    changed = list(VALUES)
                    changed[index] = value
                    self.reject(row(4, changed) + b"\n" + SECOND)
                    self.reject(SECOND + b"\n" + row(4, changed))

    def test_missing_and_non_regular_paths_are_private(self):
        for path in (self.path, self.root):
            with self.assertRaises(ValueError) as caught:
                PortPair.read(path)
            self.assertNotIn(str(path), str(caught.exception))
        self.path.write_bytes(PAIR)
        with patch.object(Path, "open", side_effect=PermissionError("private-value")):
            with self.assertRaises(ValueError) as caught:
                PortPair.read(self.path)
        self.assertNotIn("private-value", str(caught.exception))

    def test_size_change_during_read_is_rejected(self):
        self.path.write_bytes(PAIR)
        for changed in (PAIR[:-1], PAIR + b"\n", PAIR.ljust(1025)):
            with self.path.open("rb", buffering=0) as stream, \
                    patch.object(Path, "open", return_value=stream), \
                    patch.object(stream, "read", return_value=changed), \
                    self.assertRaises(ValueError):
                PortPair.read(self.path)

    def test_cannot_supply_different_ports_or_mutable_contents(self):
        with self.assertRaises(TypeError):
            PortPair(ports=(2, 3), contents=PAIR)
        for invalid in (bytearray(PAIR), None, b"", PAIR.ljust(1025)):
            with self.assertRaises(ValueError):
                PortPair(invalid)
        self.assertEqual(PortPair(PAIR).contents, PAIR)

    def test_one_bounded_read_and_immutable_snapshot(self):
        self.path.write_bytes(PAIR)
        with self.path.open("rb", buffering=0) as stream, \
                patch.object(Path, "open", return_value=stream) as opened, \
                patch.object(stream, "read", wraps=stream.read) as read:
            result = PortPair.read(self.path)
            opened.assert_called_once()
            read.assert_called_once_with(1025)
        self.path.write_bytes(b"changed")
        self.assertEqual(result.contents, PAIR)
        self.assertNotIn("128", repr(result))
        with self.assertRaises(FrozenInstanceError):
            result.ports = (1, 4)
        with self.assertRaises(FrozenInstanceError):
            result.contents = b""


if __name__ == "__main__":
    unittest.main()
