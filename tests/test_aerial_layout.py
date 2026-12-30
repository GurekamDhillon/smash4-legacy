"""Synthetic checks for the optional physical audit. No title data needed."""
from pathlib import Path
import struct
import sys
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import aerial_layout as a
from aerial_layout import moves as m


def words(*values):
    return struct.pack(">" + str(len(values)) + "I", *values)


class LayoutTests(unittest.TestCase):
    sizes = {**m.LINEAR, a.NODE: 6, a.MII: 1, a.START: 3}

    def test_external_calls_have_exact_reference_operands(self):
        sizes = {**self.sizes, a.CALL: 2}
        scripts, labels = {}, []
        for source, target in a.CALL_ANCHORS.items():
            scripts[source] = words(a.CALL, target, m.END)
            scripts[target] = words(m.REMOVE_ALL, m.END)
            labels.append(dict(file=m.bindings.BODY+"/game.bin", hash=source,
                               commands=[f"External_Subroutine(Unknown=0x{target:X})", "Script_End()"]))
        a.verify_calls(scripts, labels, sizes)
        for changed in (labels[:-1], labels+labels, [*labels[:-1], dict(labels[-1], file="other")]):
            with self.assertRaises(ValueError):
                a.verify_calls(scripts, changed, sizes)
        scripts[source] = words(a.CALL, target+1, m.END)
        with self.assertRaises(ValueError):
            a.verify_calls(scripts, labels, sizes)

    def test_calls_do_not_upgrade_unresolved_traces(self):
        sizes = {**self.sizes, a.CALL: 2}
        hit = words(0xB738EABD, a.CALL, 9, *m.CLEAR, *([0]*20))
        leaf = hit*2 + words(m.WAIT, 0x3F800000, m.REMOVE_ALL, m.END)
        caller = words(m.ABS, 0x40800000, *m.SET, a.CALL, 3, a.CALL, 3, *m.CLEAR, m.END)
        result = a.call_evidence(caller, {3: leaf}, sizes)
        self.assertEqual([s["word"] for s in result["sites"]], [4, 6])
        self.assertEqual(result["hypothetical_commands"],
                         [dict(command="set", timer=4), dict(command="clear", timer=6)])
        self.assertFalse(result["runtime_verified"])
        self.assertIsNone(a.call_evidence(leaf, {}, sizes))
        self.assertIsNone(m.flag13_commands(caller))
        self.assertNotIn(a.CALL, m.LINEAR)

    def test_call_missing_nested_or_opaque_blocks_the_entire_model(self):
        sizes = {**self.sizes, a.CALL: 2}
        caller = words(a.CALL, 3, *m.SET, a.CALL, 4, *m.CLEAR, m.END)
        bones = words(0xF13BFE8D, 4, 2)*8 + words(m.END)
        for unknown in (None, caller, words(*m.SET, m.END), words(a.MII, m.END)):
            scripts = {4: bones}
            if unknown:
                scripts[3] = unknown
            result = a.call_evidence(caller, scripts, sizes)
            self.assertIsNone(result["hypothetical_commands"])
            self.assertEqual(len(result["sites"]), 2)
            self.assertEqual(result["sites"][-1]["leaf"], "bone_modes")
        for bad in (bones[:-4], bones*2, words(m.END)*1025):
            with self.assertRaises(ValueError):
                a.call_evidence(caller, {3: bad}, sizes)
        with self.assertRaises(ValueError):
            a.call_evidence(words(a.CALL, 3)*17+words(m.END), {}, sizes)

    def test_table_requires_revision_and_bijection(self):
        widths = {**self.sizes, m.SET_LOOP: 2, m.GOTO: 2}
        widths.update({k: 0 for k in range(a.COUNT-len(widths))})
        self.assertEqual(len(widths), a.COUNT)
        index = [(key, n) for n, key in enumerate(sorted(widths))]
        raw = words(*(widths[k] for k, _ in index), *(v for pair in index for v in pair))
        with self.assertRaisesRegex(ValueError, "unsupported command table"):
            a.table(raw)
        with patch.object(a, "TABLE_SHA", a.sha256(raw).hexdigest()):
            self.assertEqual(a.table(raw), widths)
        for data, phrase in ((raw[:-1], "short width"),
                             (raw[:-4] + words(0), "ambiguous width"),
                             (raw[:-8] + raw[-16:-8], "unordered"),
                             (raw[:4*(len(widths)-1)] + words(123) + raw[4*len(widths):], "width mismatch")):
            with self.assertRaisesRegex(ValueError, phrase):
                a.table(data)

    def test_word_in_operand_not_marker(self):
        body = words(a.NODE, 0, 2, *m.SET, m.END, m.END)
        self.assertEqual(len(a.walk(body, self.sizes)), 2)
        self.assertNotIn(a.NODE, m.LINEAR)
        self.assertIsNone(m.flag13_commands(body))

    def test_truncated_unknown_zero_or_early_end(self):
        for body in (b"", words(0, m.END), words(1, m.END), words(m.END, m.END),
                     words(m.ABS, 0), words(a.NODE, 1, 2, 3, m.END), words(m.END)[:-1]):
            with self.assertRaises(ValueError):
                a.walk(body, {**self.sizes, 1: 0})

    def test_forward_links_and_coordinate_disagreement(self):
        seq = [(m.ABS, (1,)), (a.NODE, (2, 3, 0, 0, 0)), (a.REF, (2, 0xffffffff)), (m.ABS, (2,)),
               (m.SET[0], (m.SET[1],)), (next(iter(m.HITBOX_WIDTHS)), (2, 0, 3, *([0]*9))), (m.END, ())]
        self.assertEqual(a.link(seq)["equal_xyz"], 1)
        def replace_node(entry):
            return [seq[0], (a.NODE, entry), *seq[2:]]
        self.assertEqual(a.link(replace_node((2, 3, 0, 0, 1)))["different_xyz"], 1)
        for entry in ((1, 3, 0, 0, 0), (2, 4, 0, 0, 0), (2, 3, 0, 0, 0x7f800000)):
            with self.assertRaises(ValueError):
                a.link(replace_node(entry))
        with self.assertRaises(ValueError):
            a.link([seq[0], seq[1], *seq[1:]])
        with self.assertRaises(ValueError):
            a.link(seq[:2] + seq[3:])

    @staticmethod
    def node_group(timer=1, bone=3, node=0, hit=0):
        return [(m.ABS, (timer,)), (a.NODE, (2, bone, 0, 0, node)), (a.REF, (2, 0xffffffff)),
                (m.ABS, (timer+1,)), (next(iter(m.HITBOX_WIDTHS)), (2, 0, bone, *([0]*8), hit))]

    def test_xyz_changes_with_reused_slots_are_group_local(self):
        base = sum((self.node_group(i) for i in range(4)), []) + [(m.END, ())]
        update = (self.node_group(0, hit=1) + self.node_group(1, node=1) +
                  self.node_group(2, node=1, hit=1) + self.node_group(3) + [(m.END, ())])
        result = a.compare_nodes(update, base)
        self.assertEqual(result["alignment"], "aligned")
        self.assertEqual(result["xyz_changes"], dict(unchanged=1, both=1, node_only=1, hit_only=1))
        self.assertEqual(result["new_xyz_mismatches"], dict(node_only=1, hit_only=1))
        self.assertEqual(result["base"]["equal_xyz"], 4)
        self.assertEqual(result["update"]["different_xyz"], 2)
        self.assertFalse(result["runtime_verified"])
        self.assertFalse(a.compare_nodes(update, update)["new_xyz_mismatches"])

    def test_unaligned_or_absent_base_never_compares_coordinates(self):
        seq = self.node_group() + [(m.END, ())]
        for old in (None, self.node_group(2), self.node_group(bone=9), self.node_group()+self.node_group(),
                    [*seq[:2], (a.REF, (1, 0xffffffff)), *seq[3:]],
                    [*seq[:4], (m.SET[0], (m.SET[1],)), *seq[4:]]):
            result = a.compare_nodes(seq, old)
            self.assertEqual(result["alignment"], "update_only" if old is None else "different_context")
            self.assertNotIn("xyz_changes", result)
            self.assertFalse(result["runtime_verified"])
        with self.assertRaisesRegex(ValueError, "different bone"):
            a.compare_nodes(seq, [*seq[:4], *self.node_group(bone=9)[4:]])

    def test_unverified_control_flow(self):
        self.assertEqual(a.group("reflet", [(0xa21bc6ea, (1,)), (m.END, ())]), "other")
        self.assertEqual(a.group("koopa", [(0xfa1bc28a, (2,)), (m.END, ())]), "other")
        with self.assertRaises(ValueError):
            a.group("pit", [(a.START, (2, 0)), (m.END, ())])
        suffix = [(m.REMOVE_ALL, ()), (a.MII, ()), (m.ABS, (1,)), (m.CLEAR[0], (m.CLEAR[1],)), (m.END, ())]
        self.assertEqual(a.group("miigunner", suffix), "one_word")
        for actor, seq in (("pit", suffix), ("miigunner", suffix[1:]),
                           ("miigunner", suffix[:-2]+[(m.SET[0], (m.SET[1],)), (m.END, ())])):
            with self.assertRaises(ValueError):
                a.group(actor, seq)

    def test_physical_markers_do_not_imply_timer_evidence(self):
        layout = a.Layout.__new__(a.Layout)
        layout.sizes = self.sizes
        layout.counts, layout.flags, layout.links, layout.groups = (a.Counter() for _ in range(4))
        body = words(a.START, 0, 1, *m.SET, *m.CLEAR, m.END)
        check = {"commands": None}
        layout.add("pit", None, (body, None, None, check))
        self.assertEqual(layout.flags["set_and_clear"], 1)
        self.assertEqual(layout.counts["incomplete_bodies"], 1)
        self.assertIsNone(check["commands"])


if __name__ == "__main__":
    unittest.main()
