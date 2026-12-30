"""Generated inputs only. Run python -B tests/test_hero_hitboxes.py."""
from pathlib import Path
import struct
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import hero_hitboxes as hb

G = hb.ground
word = struct.Struct(">I").pack
END = word(G.moves.END)
CLEAR = word(G.CLEAR)


def timer(tick):
    return word(G.ABS) + struct.pack(">f", tick)


def command(kind="Hitbox", **changes):
    op, width = next((code, size) for code, (name, size) in G.HITS.items() if kind == name)
    values = dict.fromkeys(hb.FIELDS, 0)
    values.update(Size=1.25, Damage=13.625, X=-6.5)
    values.update(changes)
    data = bytearray(width * 4)
    struct.pack_into(">I", data, 0, op)
    hb.PREFIX.pack_into(data, 4, *(values[k] for k in hb.FIELDS))
    if kind.startswith("Extended"):
        struct.pack_into(">fff", data, -12, 0.5, -1.75, 4)
    return bytes(data)


class Hitboxes(unittest.TestCase):
    def test_all_forms_and_signed_axes(self):
        for kind, _ in G.HITS.values():
            with self.subTest(kind=kind):
                fields = hb.operands(command(kind, KBG=177, WBKB=18, BKB=9))
                self.assertEqual(fields["Damage"], 13.625)
                self.assertEqual((fields["KBG"], fields["WBKB"], fields["BKB"]), (177, 18, 9))
                self.assertEqual(fields["X"], -6.5)
                self.assertTrue(hb.flags(fields)["negative_coordinates"])
                self.assertEqual("SFXType" in fields, kind != "Hitbox")
                if kind.startswith("Extended"):
                    self.assertEqual(fields["Y2"], -1.75)
                else:
                    self.assertNotIn("Y2", fields)

    def test_no_angle_wrap_or_mask_sign_extension(self):
        for angle in (0, 359, 360, 361, 999):
            fields = hb.operands(command(Angle=angle, Damage=0, **{"Ground/Air": 0x80000002}))
            self.assertEqual(fields["Angle"], angle)
            self.assertEqual(fields["Ground/Air"], 0x80000002)
            flags = hb.flags(fields)
            self.assertEqual(flags["non_degree_angles"], angle > 360)
            self.assertTrue(flags["high_bit_masks"] and flags["zero_damage"])

    def test_unknown_signed_scalars_and_invalid_ranges(self):
        for key in ("ShieldDamage", "KBG", "Angle", "WBKB", "BKB"):
            with self.subTest(field=key), self.assertRaises(ValueError):
                hb.operands(command(**{key: 0xffffffff}))
        for bad in (dict(X=float("nan")), dict(Damage=float("inf")), dict(Damage=-1),
                    dict(SDI=-2), dict(Size=0), dict(Hitlag=-1), dict(Clang=3)):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                hb.operands(command(**bad))

    def test_width_and_control_flow(self):
        hit = command(Bone=G.CLEAR)
        with self.assertRaises(ValueError):
            hb.operands(hit[:-4])
        with self.assertRaises(ValueError):
            hb.operands(hit+END)
        self.assertFalse(hb.decode(hit+timer(3)+CLEAR+word(123)+END))
        self.assertEqual(len(hb.decode(hit+timer(3)+CLEAR+END)), 2)

    def test_remove_one_id_then_reuse_it(self):
        first, other, fresh = command(ID=0), command(ID=2), command(ID=2, Damage=4)
        remove = word(G.moves.DELETE_HITBOX) + word(2)
        events = hb.decode(first + other + timer(2) + remove + timer(3) + fresh + timer(4) + CLEAR + END)
        self.assertEqual(events[2], (2, "Delete_Hitbox", 2))
        survivor = dict(hb.operands(first), kind="Hitbox", created_tick=1)
        removed = dict(hb.operands(other), kind="Hitbox", created_tick=1)
        replacement = dict(hb.operands(fresh), kind="Hitbox", created_tick=3)
        ticks = [dict(t=n, hitboxes=boxes) for n, boxes in enumerate(
            ([survivor, removed], [survivor], [survivor, replacement], []), 1)]
        self.assertEqual(hb.compare(events, ticks), (5, 120))
        for wrong in ([], [removed], [survivor, removed]):
            ticks[1]["hitboxes"] = wrong
            with self.assertRaises(ValueError):
                hb.compare(events, ticks)
        self.assertFalse(hb.decode(other + timer(2) + remove + timer(3) + CLEAR + END))

    def test_replacement_and_false_reference(self):
        first, last = command(), command(Damage=2.25)
        events = hb.decode(first + timer(2) + last + timer(3) + CLEAR + END)
        ticks = [dict(t=n, hitboxes=[dict(hb.operands(data), kind="Hitbox", created_tick=n)])
                 for n, data in enumerate((first, last), 1)]
        ticks.append(dict(t=3, hitboxes=[]))
        self.assertEqual(hb.compare(events, ticks), (2, 48))
        ticks[1]["hitboxes"][0]["Damage"] += 0.01
        with self.assertRaises(ValueError):
            hb.compare(events, ticks)
        with self.assertRaises(ValueError):
            hb.compare(events, ticks[:1])


if __name__ == "__main__":
    unittest.main()
