"""Synthetic ground action sources only. No private inputs are needed."""
from pathlib import Path
import struct
import sys
import unittest
from unittest.mock import patch
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import hero_ground as ground


def words(*values):
    return struct.pack(f">{len(values)}I", *values)


class Fixture:
    def __init__(self):
        self.body = "fighter/fox/script/animcmd/body/"
        self.params = "param/fighter/fighter_param_vl_fox.bin"
        self.pac = "fighter/fox/motion/body/main.pac"
        self.keys = [zlib.crc32(label.encode()) for label in ground.DASH_PAIR]
        first = b"FitFoxBodyMainC00AttackDash.omo\0"
        names = first + b"FitFoxBodyMainC04AttackHi4.omo\0"
        start = 40 + len(names)
        script = words(42, ground.moves.END)
        self.data = {
            self.pac: b"KCAP" + words(0, 2, 0, 40, 40+len(first), start, start+4, 4, 4) + names + b"OMO "*2,
            self.body+"motion.mtable": words(*reversed(self.keys)),
            self.body+"game.bin": b"ACMD"+words(2, 2, 0, self.keys[0], 32, self.keys[1], 40)+script*2,
            self.params: b"\xff\xff"+bytes(6)+b"\x20"+words(2)+b"\x02\x01"*12,
        }

    @property
    def files(self):
        return {path: (0, len(data), len(data), 0) for path, data in self.data.items()}

    def read(self, path):
        return self.data[path]


class TestGround(unittest.TestCase):
    def setUp(self):
        self.dump = Fixture()
        self.data = self.dump.data

    def row(self):
        return ground.fighter(self.dump, "fox")

    def test_pair_and_separate_variants(self):
        with patch.dict(ground.VARIANTS, {"fox": {"other": "c02"}}):
            result = ground.summarize([self.row()])
        self.assertEqual(result["probes"], 18)
        self.assertEqual(result["linked"], 2)
        self.assertEqual(result["dash_and_up_smash_positive"], 1)
        self.assertEqual(result["separate_variants"], {"no_exact_motion": 1})
        self.assertFalse(result["gameplay_accepted"])

    def test_signed_field_in_reordered_table(self):
        data = bytearray(self.data[self.dump.params])
        data[18] = 255
        self.data[self.dump.params] = data
        actions, _ = self.row()
        self.assertEqual(actions["attackhi4"], "review_field_2")
        self.assertEqual(actions["attackdash"], "positive_field_2")
        self.assertEqual(ground.summarize([(actions, {})])["dash_and_up_smash_positive"], 0)

    def test_duplicate_motion(self):
        self.data[self.dump.body+"motion.mtable"] = words(self.dump.keys[0], self.dump.keys[0])
        actions, _ = self.row()
        self.assertEqual(actions["attackdash"], "ambiguous_motion")
        self.assertEqual(actions["attackhi4"], "no_exact_motion")

    def test_wrong_namespace(self):
        self.data[self.dump.pac] = self.data[self.dump.pac].replace(b"C04", b"C05")
        self.assertEqual(self.row()[0]["attackhi4"], "unresolved_animation")

    def test_no_article_fallback(self):
        path = self.dump.body+"game.bin"
        self.data[path.replace("/body/", "/weapon/")] = self.data[path]
        self.data[path] = self.data[path].replace(words(self.dump.keys[0]), words(10))
        self.assertEqual(self.row()[0]["attackdash"], "no_body_script")

    def test_invalid_end(self):
        path = self.dump.body+"game.bin"
        self.data[path] = self.data[path][:-4] + words(0)
        with self.assertRaises(ValueError):
            self.row()

    def test_misaligned(self):
        self.data[self.dump.params] = self.data[self.dump.params][:-1]
        with self.assertRaises(ValueError):
            self.row()


if __name__ == "__main__":
    unittest.main()
