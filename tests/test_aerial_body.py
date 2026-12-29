"""Synthetic checks for straight-line aerial command boundaries."""
# SPDX-License-Identifier: GPL-3.0-or-later
from pathlib import Path
import struct
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import aerial_body
import hero_moves as moves


def words(*values):
    return struct.pack(f">{len(values)}I", *values)


def fixtures():
    momentum = (struct.pack(">IffII", 0x26E9C6BE, 1.5, -2, 1, 0),
                "Add/Set_Momentum2(Horizontal=1.5, Vertical=-2, Add/SetHorizontal=0x1, Add/SetVertical=0x0)")
    bone = (words(0xF13BFE8D, 4, 2), "Set_Bone_Intangability(Bone=0x4, Mode=0x2)")
    weight = (words(0x853CD75E, 1), "Set_Weight_All_Hitboxes(Flag=0x1)")
    scripts = {
        0xDE3CDC95: [momentum, (words(0x6D8D18B7, 2), "Disallow_Certain_Movements(Type=0x2)"),
                     momentum, (words(0x3D155C42, 2), "Enable_Certain_Movements(Type=0x2)")],
        0x211A601B: [bone, bone, (words(0xCEDC237E, 0), "Undo_Bone_Collision(State=0x0)")],
        0xF0F84867: [weight]*4,
        0x9AE29B92: [(struct.pack(">Iff", 0xF1FBEFEE, -2, 0.3), "Add_Momentum(Horizontal=-2, Vertical=0.3)")],
    }
    body, labels = {}, []
    for key, commands in scripts.items():
        body[key] = b"".join(raw for raw, _ in commands) + words(moves.END)
        labels.append(dict(file="body/game.bin", hash=key,
                           commands=[label for _, label in commands]+["Script_End()"]))
    return body, labels


class BodyCommands(unittest.TestCase):
    def test_boundaries_and_unknowns(self):
        body, _ = fixtures()
        start = struct.pack(">If", moves.ABS, 4) + words(*moves.SET)
        finish = struct.pack(">If", moves.WAIT, 5) + words(*moves.CLEAR, moves.END)
        for data in body.values():
            self.assertEqual(moves.flag13_commands(start+data[:-4]+finish),
                             [dict(timer=4, command="set"), dict(timer=9, command="clear")])
            self.assertIsNone(moves.flag13_commands(start+data[:-8]))
            for op in (0xA21BC6EA, 0xFA1BC28A, 0x1234):
                self.assertIsNone(moves.flag13_commands(start+data[:-4]+words(op, 0)+finish))
        # The pair below is an operand, not a flag command.
        self.assertEqual(moves.flag13_commands(words(0xF13BFE8D, *moves.SET, moves.END)), [])

    def test_anchors_require_complete_inputs(self):
        body, labels = fixtures()

        def verify(data, rows):
            aerial_body.verify(data, rows, "body/game.bin", moves.LINEAR)

        verify(body, labels)
        for altered in (labels[:-1], labels+labels[:1], [dict(labels[0], file="effect.bin")]+labels[1:]):
            with self.assertRaises(ValueError):
                verify(body, altered)
        for key, script in body.items():
            for invalid in (script[:-4], script+words(0), script[:7]+bytes([script[7]^1])+script[8:]):
                with self.assertRaises(ValueError):
                    verify({**body, key: invalid}, labels)
        labels[1]["commands"][0] = "Set_Bone_Intangability(Bone=0x4, Mode=0x3)"
        with self.assertRaises(ValueError):
            verify(body, labels)
