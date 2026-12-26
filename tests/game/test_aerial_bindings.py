"""Synthetic, temporary report set. No private assets required.
SPDX-License-Identifier: GPL-3.0-or-later
"""
from hashlib import sha256
import json
from pathlib import Path
import struct
from tempfile import TemporaryDirectory
import unittest
import zlib

from game import aerial_bindings as ab


class BodyMotions(unittest.TestCase):
    def setUp(self):
        temp = TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        root = Path(temp.name)
        self.patch, self.ref = root / "patch", root / "ref"
        contracts = self.ref / "references/source-contracts-update"
        params = self.ref / "references/source-params-update"
        self.reports = self.ref / "reports"
        self.mtable = contracts / ab.BODY / "motion.mtable"
        package = self.patch / "data/fighter/szerosuit/script/packed"
        for folder in (package.parent, self.mtable.parent, params, self.reports):
            folder.mkdir(parents=True)
        package.write_bytes(b"fixture")
        for directory in (self.patch, contracts, params):
            (directory / "resource").write_bytes(b"same fixture")
        (self.patch / "patchlist").write_bytes(
            b"data/fighter/szerosuit/script/packed\0data/fighter/other/script/packed\0")
        (params / "param_paths.txt").write_text(
            "data/param/fighter/fighter_param_vl_szerosuit.bin\tFILE\ttest\n"
            "data/param/fighter/fighter_param_vl_alt.bin\tFILE\ttest\n", encoding="ascii")
        self.names, self.commands, self.moves, self.rows = [], [], [], []
        self.values = []
        # Deliberately interleave attack and landing in a noncanonical order.
        for suffix in ("B", "Lw", "F", "N", "Hi"):
            for kind in ("LandingAir", "AttackAir"):
                label = kind + suffix
                index = len(self.rows)
                key = zlib.crc32(label.lower().encode("ascii"))
                self.rows.append(dict(index=index, hash=key))
                self.names.append(f"FitSZerosuitBodyMainC05{label}.omo")
                row = [index + i for i in range(6)]
                self.values.extend(dict(value=v) for v in row)
                if kind == "AttackAir":
                    self.moves.append(dict(motion=label, raw_values=row,
                                           source_action_index=index, faf=row[2]))
                    self.commands.append(dict(file=ab.BODY + "/game.bin",
                                              hash=key, commands=["example"]))
                self.commands.append(dict(file=ab.BODY.replace("/body", "/weapon/test")
                                          + "/game.bin", hash=key, commands=["example"]))
        self.binary = b"".join(struct.pack(">I", row["hash"]) for row in self.rows)
        self.mtable.write_bytes(self.binary)
        self.docs = {
            ab.NAMES: self.names, ab.COMMANDS: self.commands, ab.MOVES: dict(moves=self.moves),
            ab.TABLE: dict(rows=self.rows, sha256=sha256(self.binary).hexdigest()),
            ab.GROUPS: [dict(index=0, type="ParamGroup", entry_count=10,
                             entry_size=6, values=self.values)],
        }

    def write(self):
        checks = {}
        for name, doc in self.docs.items():
            data = json.dumps(doc).encode()
            (self.reports / name).write_bytes(data)
            checks[name] = sha256(data).hexdigest()
        (self.reports / "source-ticks.json").write_text(
            json.dumps(dict(schema="source-ticks/1", inputs_sha256=checks)), encoding="ascii")

    def reject(self):
        self.write()
        with self.assertRaises(ValueError):
            ab.inspect(self.patch, self.ref)

    def test_pair_requires_the_correct_body_and_direction(self):
        self.write()
        index = ab.inspect(self.patch, self.ref)
        self.assertEqual((index.script_packages, index.parameter_files, index.shared_names),
                         (2, 2, 1))
        self.assertFalse(any(p.landing_script for p in index.pairs))
        table = sha256(self.binary).hexdigest()
        self.assertEqual(index.match_body(ab.ACTOR, table, 1, 0), ab.Aerial.Back)
        self.assertEqual(index.match_body(ab.ACTOR, table, 7, 6), ab.Aerial.Neutral)
        self.assertIsNone(index.match_body(ab.ACTOR, "0" * 64, 1, 0))
        for actor, attack, landing in (("other", 1, 0), (ab.ACTOR, 1, 2),
                                       (ab.ACTOR, 0, 1), (ab.ACTOR, True, 0)):
            self.assertIsNone(index.match_body(actor, table, attack, landing))

    def test_dedicated_landing_script_optional(self):
        self.commands.append(dict(file=ab.BODY + "/game.bin", hash=self.rows[0]["hash"],
                                  commands=["example"]))
        self.write()
        index = ab.inspect(self.patch, self.ref)
        self.assertEqual([p.side for p in index.pairs if p.landing_script], [ab.Aerial.Back])

    def test_weapon_cannot_replace_body_script(self):
        self.commands.pop(1)
        self.reject()

    def test_ambiguous_body_script(self):
        self.commands.append(self.commands[1])
        self.reject()

    def test_wrong_parameter_slot(self):
        self.moves[0]["source_action_index"] = 3
        self.reject()

    def test_wrong_parameter_field(self):
        self.values[6]["value"] += 1
        self.reject()

    def test_wrong_reported_motion_order(self):
        self.rows.reverse()
        self.reject()

    def test_wrong_byte_order(self):
        binary = b"".join(struct.pack("<I", row["hash"]) for row in self.rows)
        self.mtable.write_bytes(binary)
        self.docs[ab.TABLE]["sha256"] = sha256(binary).hexdigest()
        self.reject()

    def test_ambiguous_name(self):
        self.names.append(self.names[0])
        self.reject()

    def test_stale_report(self):
        self.write()
        (self.reports / ab.NAMES).write_bytes(b"[]")
        with self.assertRaisesRegex(ValueError, "stale"):
            ab.inspect(self.patch, self.ref)

    def test_missing_actor(self):
        (self.patch / "patchlist").write_bytes(b"data/fighter/other/script/packed\0")
        self.reject()

    def test_mismatched_update(self):
        (self.patch / "resource").write_bytes(b"other revision")
        self.reject()


if __name__ == "__main__":
    unittest.main()
