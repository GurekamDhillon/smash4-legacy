"""All operands and commands here are synthetic."""
# SPDX-License-Identifier: GPL-3.0-or-later
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from aerial_branches import IF_BIT, YES, NO, choice_model, flag_paths, moves as m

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
    @staticmethod
    def choices(*, first=(), second=(), operand=2, slot=0, skip=0, link=0, end=0,
                wait=0x40000000, middle=()):
        selector = 0x477705C2
        hit = (HIT[0], slot, *HIT[2:])

        def group(extra):
            return (selector, 0x11000004, 0, 1, YES, 29+skip, *hit, NO, 33+link,
                    selector, 0x11000004, 0, operand, YES, 29, *hit,
                    NO, 27+len(extra)+end, *hit, *extra)

        code = (*ABS, *m.SET, *group(first), m.WAIT, wait, *middle, *group(second),
                m.ABS, 0x41000000, m.REMOVE_ALL, m.ABS, 0x41200000, *m.CLEAR, m.END)
        body = struct.pack(f">{len(code)}I", *code)
        return choice_model(body, {**SIZES, selector: 4})

    def test_independent_choices_do_not_borrow_slots(self):
        model = self.choices()
        self.assertEqual(model["candidate_paths"], 9)
        self.assertFalse(model["selector_verified"] or model["runtime_verified"])
        self.assertEqual(model["common_commands"], [dict(timer=4, command="set"),
                                                    dict(timer=10, command="clear")])
        model = self.choices(first=HIT, second=(m.DELETE_HITBOX, 1))
        self.assertEqual(model["unlinked_deletes"], [[1, 3], [2, 3]])
        self.assertIsNone(model["common_commands"])
        model = self.choices(second=(m.DELETE_HITBOX, 1))
        self.assertEqual(model["unlinked_deletes"], [[1, 3], [2, 3], [3, 3]])

    def test_reject_unrecognized_choice_or_invalid_non_delete_path(self):
        for kwargs in [dict(operand=3), dict(slot=1), dict(skip=1), dict(link=-1),
                       dict(end=2), dict(wait=0x7f800000), dict(middle=m.SET),
                       dict(first=(m.DELETE_HITBOX, 1)), dict(second=HIT),
                       dict(second=(m.DELETE_HITBOX, 0))]:
            with self.subTest(kwargs=kwargs):
                self.assertIsNone(self.choices(**kwargs))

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
