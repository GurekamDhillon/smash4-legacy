"""Synthetic damage command boundaries, operand linkage and source checks."""
# SPDX-License-Identifier: GPL-3.0-or-later
from pathlib import Path
import struct
import sys
import unittest
from unittest.mock import Mock, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import hero_moves as m


def words(*values):
    return struct.pack(f">{len(values)}I", *values)


def hit(slot, damage):
    return struct.pack(">IIIIf", 0x7075DC5A, slot, 0, 0, damage) + bytes(4*39)


def change(slot, damage):
    return struct.pack(">IIf", 0xDFA4517A, slot, damage)


class WeaponDamage(unittest.TestCase):
    def test_changes_require_declared_slot_and_finite_nonnegative_damage(self):
        first = hit(0, 10)
        prefix = words(*m.SET) + first + hit(1, 2)
        tail = struct.pack(">If", m.ABS, 5) + words(*m.CLEAR, m.END)
        expected = [dict(timer=1, command="set"), dict(timer=5, command="clear")]
        self.assertEqual(m.flag13_commands(prefix + change(0, 7) + change(0, 3.5) + tail), expected)
        for invalid in (change(2, 1), change(0, -1), change(0, float("inf")), change(0, float("nan")),
                        words(m.REMOVE_ALL) + change(0, 7)):
            self.assertIsNone(m.flag13_commands(prefix + invalid + tail))
        self.assertIsNone(m.flag13_commands(prefix + change(1, 2)[:-4]))
        after = prefix + words(m.DELETE_HITBOX, 0)
        info = {}
        self.assertIsNone(m.flag13_commands(after + change(0, 7) + tail, diagnostic=info))
        self.assertEqual(info, dict(stop_word=len(after)//4, unresolved_damage_slot=0,
                                    declared_slots=[1], prefix_events=expected[:1]))
        self.assertEqual(m.flag13_commands(after + first + change(0, 7) + tail), expected)

    def test_independent_shots_require_exact_revision_labels_and_operands(self):
        path = m.bindings.BODY.rsplit("/", 1)[0]+"/weapon/paralyzer_bullet/game.bin"
        shots, rows = {}, []
        for key, before, after in ((0x18DE2129, 2, 1), (0x1E08F097, 3.5, 2.8)):
            shots[key] = hit(0, before) + struct.pack(">If", m.ABS, 8) + change(0, after) + words(m.END)
            cmd = f"Extended_Special_Hitbox(ID=0x0, Part=0x0, Bone=0x0, Damage={before}" + ", arg=0"*39 + ")"
            rows.append(dict(file=path, hash=key, commands=[cmd, "Asynchronous_Timer(Frames=8)",
                             f"Change_Hitbox_Damage(ID=0x0, Damage={after})", "Script_End()"]))
        dump = Mock(patch=Path("update"))
        dump.package.return_value = (Path("update/data"), None, 0)
        dump.read.return_value = b"fixture"

        def verify(data, labels):
            with patch.object(m.bindings, "read", return_value=b"fixture"), patch.object(m, "scripts", return_value=data):
                m.verify_damage_reference(dump, Path("ref"), labels)

        verify(shots, rows)
        for labels in (rows[:1], rows+rows[:1], [dict(rows[0], file="other"), rows[1]]):
            with self.assertRaises(ValueError):
                verify(shots, labels)
        for key, shot in shots.items():
            for offset in (4, 16, 180, 184, 188, 192, 196):
                altered = bytearray(shot)
                altered[offset+3] ^= 1
                with self.assertRaises(ValueError):
                    verify({**shots, key: altered}, rows)
            with self.assertRaises(ValueError):
                verify({**shots, key: shot + words(0)}, rows)
        dump.read.return_value = b"stale"
        with self.assertRaises(ValueError):
            verify(shots, rows)
        dump.read.return_value = b"fixture"
        dump.package.return_value = (Path("base/data"), None, 0)
        with self.assertRaises(ValueError):
            verify(shots, rows)
        dump.package.return_value = (Path("update/data"), None, 0)
        rows[1]["commands"][2] = rows[0]["commands"][2]
        with self.assertRaises(ValueError):
            verify(shots, rows)
