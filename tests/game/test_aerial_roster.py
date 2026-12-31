"""Synthetic actor and command-site lookups. No fixtures from private reports."""
# SPDX-License-Identifier: GPL-3.0-or-later
from pathlib import Path
import struct
import sys
import unittest
from hashlib import sha256

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT), str(ROOT / "tests")]
from test_hero_moves import Fixture, words
from game import aerial_roster as roster

m = roster.moves


def timer(op, n):
    return struct.pack(">If", op, n)


def script(*, ref=False, wait=False, slot=0, survivor=1, clear=34, part=0, suffix=b""):
    # Put a fake clear in the first hitbox. It must never become a flag.
    reference = words(roster.layout.REF, 0, 1) if ref else b""
    primary = words(0x14FCC7E4, 0, part, *m.CLEAR, *([0]*37))
    secondary = words(0x7075DC5A, survivor, *([0]*42))
    return (timer(m.ABS, 3) + reference + words(*m.SET) + timer(m.ABS, 8) + primary + secondary
            + (timer(m.WAIT, 2) if wait else timer(m.ABS, 10))
            + words(m.DELETE_HITBOX, 0, m.CHANGE_DAMAGE, slot, 0x41000000)
            + timer(m.ABS, 12) + words(m.REMOVE_ALL) + timer(m.ABS, clear)
            + suffix + words(*m.CLEAR, m.END))


class RosterBindings(unittest.TestCase):
    def setUp(self):
        self.view = Fixture("lucario")
        self.scope = roster.Bindings((), "", 3, 4, 2)

    def test_flag_write_requires_exact_body_motion_and_instruction(self):
        # Identical attack and landing bytes must still be disambiguated
        # by the current motion. Clear-like operands never become sites.
        opaque = 0x12345678
        widths = {**m.LINEAR, opaque: 3}
        body = words(*m.SET, opaque, *m.CLEAR, *m.CLEAR, m.END)
        key = sha256(body).hexdigest()
        side = roster.Aerial.Neutral
        pair = roster.bind_pair(side, 1, 2, body, body, sizes=widths)
        b = roster.Bindings((pair,), "abc", 3, 4, 2)
        self.assertIsNone(m.flag13_commands(body))
        self.assertEqual(len(pair.flag_sites), 4)
        for motion in (1, 2):
            for word, state in ((0, True), (5, False)):
                args = [b.actor, "abc", 1, 2, motion, key, word, state]
                self.assertEqual(b.match_flag_write(*args), side)
                for i, bad in enumerate(["luigi", "", True, 3, True, "", float(word), int(state)]):
                    other = args.copy()
                    other[i] = bad
                    self.assertIsNone(b.match_flag_write(*other))
                self.assertIsNone(b.match_flag_write(*args[:-1], not state))
            self.assertIsNone(b.match_flag_write(b.actor, "abc", 1, 2, motion, key, 3, False))

    def test_no_synthetic_clear_or_ambiguous_source(self):
        attack = words(*m.SET, m.END)
        landing = words(*m.CLEAR, m.END)
        args = (roster.Aerial.Up, 5, 7, attack)
        self.assertIsNone(roster.bind_pair(*args, landing).flag_sites)
        a, l = (sha256(x).hexdigest() for x in (attack, landing))
        pair = roster.bind_pair(*args, landing, sizes=m.LINEAR)
        b = roster.Bindings((pair,), "abc", 3, 4, 2)
        lookup = lambda *e: b.match_flag_write(b.actor, "abc", 5, 7, *e)
        self.assertEqual(lookup(5, a, 0, True), pair.side)
        self.assertEqual(lookup(7, l, 0, False), pair.side)
        self.assertIsNone(lookup(5, a, 2, False))
        self.assertIsNone(lookup(5, l, 0, False))
        self.assertIsNone(lookup(7, a, 0, True))
        absent = roster.bind_pair(*args, None, sizes=m.LINEAR)
        self.assertEqual(absent.flag_sites, (roster.FlagSite(5, a, 0, True),))
        empty = roster.bind_pair(pair.side, 5, 7, words(m.REMOVE_ALL, m.END), None, sizes=m.LINEAR)
        self.assertEqual(empty.flag_sites, ())
        for bad in (words(0x12345678, m.END), words(*m.SET, m.END, *m.CLEAR, m.END)):
            with self.assertRaises(ValueError):
                roster.bind_pair(*args, bad, sizes=m.LINEAR)

    def test_match_actor_and_table_not_just_shared_indices(self):
        a = roster.bind_actor(self.view, self.view.actor, self.scope)
        b = roster.bind_actor(Fixture("duckhunt"), "duckhunt", self.scope)
        self.assertEqual(a.table_digest, b.table_digest)
        self.assertEqual(len(a.pairs), 5)
        for p in a.pairs:
            self.assertEqual(a.match_body(a.actor, a.table_digest, p.attack, p.landing), p.side)
            self.assertIsNone(a.match_body(b.actor, b.table_digest, p.attack, p.landing))
            self.assertIsNone(a.match_body(a.actor, a.table_digest, p.attack, p.landing+1))
            self.assertFalse(p.landing_script)
            self.assertIsNone(p.damage_probe)
            self.assertIsNone(p.flag_sites)
        indexed = roster.bind_actor(self.view, self.view.actor, self.scope, sizes=m.LINEAR)
        self.assertTrue(all(len(p.flag_sites)==2 for p in indexed.pairs))

    def test_lookup_requires_matching_script_and_physical_offset(self):
        path = self.view.body + "game.bin"
        self.view.data[path] = self.view.data[path][:-20] + script(wait=True)
        b = roster.bind_actor(self.view, self.view.actor, self.scope)
        p = b.pairs[-1]
        expected = roster.DamageProbe(96, 0, 1, 3, 10, 34)
        self.assertEqual(p.damage_probe, expected)
        args = [b.actor, b.table_digest, p.attack, p.landing, p.script_digest, expected.word]
        self.assertEqual(b.match_damage_write(*args), expected)
        for i, bad in enumerate(["duckhunt", "0"*64, True, 1, "f"*64, 96.0]):
            wrong = args.copy()
            wrong[i] = bad
            with self.subTest(field=i):
                self.assertIsNone(b.match_damage_write(*wrong))
        self.assertIsNone(b.match_damage_write(*args[:-1], 97))

    def test_locate_only_never_resume_interpreter(self):
        for ref, wait in ((True, False), (False, True)):
            body = script(ref=ref, wait=wait)
            trace = {}
            self.assertIsNone(m.flag13_commands(body, diagnostic=trace))
            site = roster.damage_probe(body)
            self.assertEqual(site, roster.DamageProbe(99 if ref else 96, 0, 1, 3, 10, 34))
            self.assertEqual(site.word, trace["stop_word"])
            self.assertEqual(trace["prefix_events"], [dict(command="set", timer=3)])
            self.assertIsNone(m.flag13_commands(body))

    def test_declared_damage_nonmonotonic_and_alternate_paths_excluded(self):
        for change in (dict(slot=1), dict(survivor=0), dict(clear=11),
                       dict(part=1), dict(suffix=words(*m.SET))):
            with self.subTest(change=change):
                self.assertIsNone(roster.damage_probe(script(**change)))
        with self.assertRaises(ValueError):
            roster.damage_probe(script(suffix=words(0x12345678)))

    def test_bad_params_or_body_labels(self):
        for path in (self.view.pack, self.view.params, self.view.body + "motion.mtable"):
            f = Fixture(self.view.actor)
            f.data[path] = f.data[path][:-1]
            with self.subTest(path=path), self.assertRaises(ValueError):
                roster.bind_actor(f, f.actor, self.scope)


if __name__ == "__main__":
    unittest.main()
