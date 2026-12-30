"""All operands and commands here are synthetic."""
# SPDX-License-Identifier: GPL-3.0-or-later
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from aerial_branches import IF_BIT, YES, NO, flag_paths, moves as m

SIZES = {**m.LINEAR, IF_BIT: 2, YES: 2, NO: 2, m.SET_LOOP: 2}
BIT = 0x2000007A
ABS = (m.ABS, 0x40800000)
HIT = (0xB738EABD, 1) + (0,) * 23
CLEAR = (m.REMOVE_ALL,)


def branch(a=HIT, b=CLEAR, *, bit=BIT, skip=0, join=0):
    return (IF_BIT, bit, YES, len(a)+4+skip, *a, NO, len(b)+2+join, *b)


def compare(*words):
    code = (*ABS, *m.SET, *words, *m.CLEAR, m.END)
    return flag_paths(struct.pack(f">{len(code)}I", *code), SIZES)


class Paths(unittest.TestCase):
    def test_independent_branch_labels_and_operands(self):
        from unittest.mock import Mock, patch
        from aerial_branches import verify_branches
        data, labels = {}, []
        sound = 0xE5751F0A
        sizes = {**SIZES, sound: 2}
        folder = Mock()
        for key, length in ((0x126E356F, 8), (0x9B6B7EF6, 4)):
            wait = (m.WAIT, 0x41C00000, sound, 0x6E) if length == 8 else ()
            words = (m.ABS, 0x40000000,
                     *branch(wait, (sound, 0x1B0031, *wait), bit=0x21000014), m.END)
            data[key] = struct.pack(f">{len(words)}I", *words)
            tail = ["Synchronous_Timer(Frames=24)", "Sound_Effect(SFX=0x6E)"] if wait else []
            labels.append(dict(file=m.bindings.BODY+"/sound.bin", hash=key, commands=[
                "Asynchronous_Timer(Frames=2)", "If_Bit_is_Set(Variable=RA-Bit[20])",
                f"TRUE(Unknown=0x{length})", *tail, f"FALSE(Unknown=0x{length})",
                "Sound_Effect(SFX=0x1B0031)", *tail, "Script_End()"]))
        with patch.object(m, "scripts", return_value=data):
            verify_branches(folder, labels, sizes)
            for invalid in (labels[:1], labels+labels,
                            [labels[0], dict(labels[1], file="wrong")],
                            [dict(labels[0], commands=labels[1]["commands"]), labels[1]]):
                with self.assertRaises(ValueError):
                    verify_branches(folder, invalid, sizes)
            data[key] = data[key][:20] + struct.pack(">I", 5) + data[key][24:]
            with self.assertRaises(ValueError):
                verify_branches(folder, labels, sizes)

    def test_separate_reads(self):
        result = compare(*branch(), *branch())
        self.assertEqual(result, dict(tests=2, paths=4, runtime_verified=False,
                                     common_commands=[dict(timer=4, command="set"),
                                                      dict(timer=4, command="clear")]))
        self.assertIsNone(compare(*branch(), *branch(), *branch()))
        self.assertIsNone(compare(*CLEAR))

    def test_reject_bad_joins(self):
        for kwargs in [dict(skip=1), dict(skip=-1), dict(join=-1), dict(join=1),
                       dict(bit=BIT-1), dict(a=()), dict(b=()), dict(join=10000),
                       dict(a=branch()), dict(a=(m.SET_LOOP, 2))]:
            with self.subTest(kwargs=kwargs):
                self.assertIsNone(compare(*branch(**kwargs)))

    def test_disagreement_is_not_a_pair(self):
        self.assertIsNone(compare(*branch((m.WAIT, 0x40000000)))["common_commands"])
        self.assertIsNone(compare(*branch(m.CLEAR))["common_commands"])

    def test_one_bad_arm_invalidates_all(self):
        self.assertIsNone(compare(*branch(), m.DELETE_HITBOX, 1))
        self.assertIsNone(compare(*branch(HIT, HIT), m.DELETE_HITBOX, 2))
        # Each arm declares the same slot. Deletion after the join is valid.
        self.assertIsNotNone(compare(*branch(HIT, HIT), m.DELETE_HITBOX, 1))
        self.assertIsNone(compare(*branch(HIT, HIT), *branch((m.DELETE_HITBOX, 2))))

    def test_only_reachable_boundaries(self):
        # A FALSE command ID inside a hitbox must never become a target.
        embedded = HIT[:3] + (NO, 3) + HIT[5:]
        self.assertIsNone(compare(*branch(embedded, skip=3-len(embedded))))
        self.assertIsNotNone(compare(*branch(embedded)))
        with self.assertRaises(ValueError):
            flag_paths(b"abc", SIZES)


if __name__ == "__main__":
    unittest.main()
