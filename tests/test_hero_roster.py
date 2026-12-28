"""Synthetic source checks only. Python 3.12, no dump required."""
from pathlib import Path
import struct
import sys
import unittest
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import hero_roster as hero


class Fake:
    def __init__(self, data):
        self.data = data
        self.files = {k: (0, len(v), len(v), 0) for k, v in data.items()}

    def read(self, path):
        return self.data[path]


class Roster(unittest.TestCase):
    def test_course_is_exhaustive(self):
        self.assertEqual(len(hero.course()), 58)
        self.assertEqual(len(hero.DLC), 7)

    def test_legacy_slots_are_only_references(self):
        row = hero.legacy_row("lizardon", "Charizard", {"Charizard": [0, 21]},
                              {"legacyte/pf/fighter/pokelizardon/fitpokelizardon21.pac"})
        self.assertEqual(row["pac_entries"], [21])
        self.assertEqual(row["without_pac_entry"], [0])

    def test_body_needs_texture_skeleton_and_all_pictures(self):
        for actor in ("mariod", "miigunner"):
            alias = hero.outfits.OTHER_NAME.get(actor, actor)
            base = f"fighter/{actor}/model/body/c00/model."
            files = {base+"nud": b"NDP3", base+"nut": b"NTWU", base+"vbn": b" NBV"}
            views = {v: [v] for v in hero.outfits.PICTURES}
            files.update({v: b"NTWU" for v in views})
            files[f"param/fighter/fighter_param_vl_{actor}.bin"] = b"\xff\xff"

            def inspect():
                return hero.inspect_fighter(Fake(files), actor, {alias: {0: views}},
                                            {actor: {0}}, {}, set(), set(), {})
            row = inspect()
            self.assertEqual(row["native_source_sets"], [] if actor == "miigunner" else [0])
            self.assertIn("action_directory", row["source_findings"])
            self.assertNotIn("fighter_param_vl", row["source_findings"])
            files["stock_90"] = b"bad"
            self.assertEqual(inspect()["native_source_sets"], [])
            files["stock_90"] = b"NTWU"
            del files[base+"vbn"]
            self.assertEqual(inspect()["native_source_sets"], [])

    def test_only_verified_spare_and_modular_sources(self):
        def inspect(actor, count, bodies, pictures, corrupt=None):
            data, views = {}, {}
            for slot in bodies:
                path = f"fighter/{actor}/model/body/c{slot:02}/model."
                data.update({path+"nud": b"NDP3", path+"nut": b"NTWU", path+"vbn": b" NBV"})
            for slot in pictures:
                views[slot] = {kind: [f"{slot}/{kind}"] for kind in hero.outfits.PICTURES}
                data.update({f"{slot}/{kind}": b"NTWU" for kind in hero.outfits.PICTURES})
            if corrupt:
                data[corrupt] = b"bad"
            return hero.inspect_fighter(Fake(data), actor, {actor: views}, {actor: set(bodies)},
                                        {}, set(), set(), {}, count)

        row = inspect("roy", 8, range(9), range(8))
        self.assertEqual(row["extra_body_indices"], [8])
        self.assertEqual(row["native_source_sets"], list(range(8)))
        self.assertNotIn("c08/chr_00", row["source_findings"])
        for actor, count in (("roy", 9), ("roy", None), ("fox", 8)):
            row = inspect(actor, count, range(9), range(8))
            self.assertFalse(row["extra_body_indices"])
            self.assertIn("c08/chr_00", row["source_findings"])
        row = inspect("roy", 8, range(9), range(8), "fighter/roy/model/body/c08/model.vbn")
        self.assertFalse(row["extra_body_indices"])
        self.assertIn("c08/vbn", row["source_findings"])
        row = inspect("roy", 8, range(7), range(7))
        self.assertIn("selectable_slots", row["source_findings"])
        row = inspect("miigunner", 1, range(10), [0])
        self.assertTrue(row["modular_sources"])
        self.assertFalse(row["native_source_sets"])
        self.assertEqual(row["additional_sets_needed"], 10)
        self.assertFalse(inspect("miigunner", 1, range(10), [0], "0/stock_90")["modular_sources"])
        self.assertFalse(inspect("miigunner", 1, range(10), [0, 1])["modular_sources"])
        self.assertFalse(inspect("miigunner", 1, range(1, 11), [0])["modular_sources"])

    def test_action_directory_not_incidental_matches(self):
        dash = struct.pack(">I", zlib.crc32(b"dash"))
        run = struct.pack(">I", zlib.crc32(b"run"))
        header = b"ACMD" + struct.pack(">III", 2, 1, 0)
        blob = header + dash + struct.pack(">I", 24) + run
        row = hero.actions(dash + run + run, blob)
        self.assertEqual(row["run"]["motion_indices"], [1, 2])
        self.assertFalse(row["run"]["game_script"])
        self.assertTrue(row["dash"]["game_script"])
        with self.assertRaises(ValueError):
            hero.actions(dash, blob[:24])

    def test_action_group_alignment(self):
        header = b"\xff\xff" + bytes(6) + b"\x20" + struct.pack(">I", 1)
        params = header + b"\x02\x01"*6
        self.assertTrue(hero.aligned_params(params, bytes(4)))
        self.assertFalse(hero.aligned_params(params, bytes(8)))
        self.assertFalse(hero.aligned_params(params[:-1], bytes(4)))
        self.assertFalse(hero.aligned_params(header + bytes(12), bytes(4)))


if __name__ == "__main__":
    unittest.main()
