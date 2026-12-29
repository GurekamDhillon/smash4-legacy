"""Synthetic physical operand tests. No game files, handler or timing claims."""
# SPDX-License-Identifier: GPL-3.0-or-later
from pathlib import Path
import struct
import sys
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT/"tools"), str(ROOT/"tests")]
import aerial_markers as evidence
from aerial_markers import layout, moves
from test_hero_moves import Fixture, words


def number(n):
    return struct.unpack(">I", struct.pack(">f", n))[0]


SIZES = {**moves.LINEAR, layout.NODE: 6, layout.MII: 1,
         moves.SET_LOOP: 2, moves.GOTO: 2}


def scan(*data):
    return evidence.scan(layout.walk(words(*data, moves.END), SIZES))


def sample(op, n, *, before=b"", field=1):
    body = (before + words(moves.ABS, number(2), *moves.SET, moves.REMOVE_ALL, layout.MII,
                           op, number(n), *moves.CLEAR, moves.END))
    trace = {}
    events = moves.flag13_commands(body, diagnostic=trace)
    return body, None, (0, 0, field), dict(commands=events, incomplete=trace)


class MarkerTests(unittest.TestCase):
    def setUp(self):
        self.actor = "miigunner"
        self.archive = Fixture(self.actor)
        self.audit = evidence.MarkerAudit(self.archive, SIZES)

    def test_relative_remains_relative(self):
        new = sample(moves.WAIT, 7, field=0)
        marker = self.audit.add(self.actor, "n", None, new)
        self.assertEqual(marker["rate_word"], 5)
        self.assertEqual(marker["markers"][-1], dict(command="clear", word=8, kind="wait",
                                                    relative=7, timer_word=6))
        self.assertTrue(marker["dynamic_timing_unresolved"])
        self.assertNotIn("requests_after_field", marker)
        self.assertNotIn("same_base_operands", marker)
        self.assertFalse(marker["requests_after_clip"])
        self.assertFalse(self.audit.report["runtime_verified"])
        self.assertIsNone(new[-1]["commands"])
        self.assertNotIn(layout.MII, moves.LINEAR)

    def test_offsets_independent_of_requested_targets(self):
        old = sample(moves.ABS, 9)
        shifted = sample(moves.ABS, 9, before=words(moves.REMOVE_ALL))
        result = self.audit.add(self.actor, "n", old, shifted)
        self.assertFalse(result["same_base_markers"])
        self.assertTrue(result["same_base_operands"])
        self.assertEqual(result["markers"][-1]["requested"], 9)
        self.assertEqual(result["requests_after_clip"], [9])
        self.assertEqual(result["requests_after_field"], [3, 9])
        result = self.audit.add(self.actor, "f", old, sample(moves.ABS, 10))
        self.assertFalse(result["same_base_operands"])
        self.assertEqual(self.audit.counts["compared_to_base"], 2)
        self.assertEqual(self.audit.counts["changed_operands"], 1)
        self.assertEqual(self.audit.mii, {"frame": 2})

    def test_bad_timers_and_malformed_body(self):
        for n in (0, -1, 2.5, float("inf"), float("nan"), 1025):
            with self.subTest(n=n), self.assertRaises(ValueError):
                scan(moves.ABS, number(n), *moves.SET)
            with self.subTest(n=n), self.assertRaises(ValueError):
                scan(moves.WAIT, number(n), *moves.CLEAR)
        with self.assertRaises(ValueError):
            scan(layout.NODE, moves.ABS, *moves.SET)

    def test_no_timer_across_barrier_or_in_operand(self):
        # Fake timer and SET occupy the arguments of a single unknown command.
        row = scan(moves.ABS, number(15), layout.NODE, 1, moves.ABS, number(7),
                   *moves.SET, *moves.CLEAR)
        self.assertEqual(row["markers"], [
            dict(command="clear", word=8, kind="unresolved", preceding_opcode=f"{layout.NODE:08x}")])
        row = scan(moves.ABS, number(7), moves.SET_LOOP, 2, *moves.SET)
        self.assertEqual(row["markers"][0]["kind"], "unresolved")

    def test_explicit_intervening_commands(self):
        row = scan(moves.ABS, number(2), layout.REF, 0, 0, *moves.SET,
                   moves.ABS, number(9), moves.REMOVE_ALL, moves.CLEAR[0], 1, *moves.CLEAR)
        self.assertEqual([event["requested"] for event in row["markers"]], [2, 9])
        self.assertEqual([len(event["intervening"]) for event in row["markers"]], [1, 2])
        row = scan(moves.ABS, number(9), moves.REMOVE_ALL, *moves.CLEAR, *moves.CLEAR)
        self.assertEqual(row["markers"][-1]["kind"], "unresolved")

    def test_entry_and_no_implicit_clear(self):
        row = scan(*moves.SET, moves.ABS, number(3), moves.CLEAR[0], 1)
        self.assertEqual(row["markers"], [dict(command="set", kind="entry", word=0)])

    def test_descending_and_opaque_clock(self):
        row = scan(moves.ABS, number(8), moves.WAIT, number(3), moves.ABS, number(6),
                   layout.NODE, 0, 0, 0, 0, 0, moves.ABS, number(2), *moves.CLEAR)
        self.assertEqual(row["descending_requests"], [dict(word=4, earlier_request=11, request=6)])
        self.assertEqual(row["markers"][0]["requested"], 2)

    def test_contradictory_prefix_and_complete_script(self):
        for key, value in (("stop_word", 0), ("unsupported_opcode", "other")):
            new = sample(moves.WAIT, 7)
            new[-1]["incomplete"][key] = value
            with self.assertRaises(ValueError):
                self.audit.add(self.actor, "n", None, new)
        new = sample(moves.ABS, 3)
        new[-1]["commands"] = []
        with self.assertRaises(ValueError):
            self.audit.add(self.actor, "n", None, new)

    def test_clip_cache_and_duplicates(self):
        with patch.object(self.archive, "read", wraps=self.archive.read) as read:
            for side in moves.SIDES:
                self.assertEqual(self.audit.clip(self.actor, side), 2)
            self.assertEqual(read.call_count, 1)
        self.audit.frames = {name: values*2 for name, values in self.audit.frames.items()}
        with self.assertRaises(ValueError):
            self.audit.clip(self.actor, "n")


if __name__ == "__main__":
    unittest.main()
