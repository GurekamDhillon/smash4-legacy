"""Synthetic special-move evidence checks. No title data required."""
from pathlib import Path
import struct
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import hero_moves as moves
import hero_specials as check

SCRIPT = struct.pack(">II", 1, moves.END)


def anim(label):
    return ("fitfoxbodymain" + label + ".omo").encode()


class SpecialTests(unittest.TestCase):
    def test_direction_and_actor(self):
        names = {anim(label): [True] for label in
                 ("d00specialnstart", "d01specialairs", "d02specialhi", "d03specialairlw",
                  "d01special", "d03specialairappear", "d01specialn", "d05specialn")}
        names[b"fitotherbodymaind00specialn.omo"] = [True]
        families, excluded, custom = check.inventory("fox", names, [], {})
        self.assertEqual(len(families), 8)
        self.assertEqual({k for k, v in families.items() if v},
                         {"specialn", "specialairs", "specialhi", "specialairlw"})
        self.assertEqual(excluded, {"outside_groups": 1, "noncanonical": 3})
        self.assertFalse(custom)

    def test_custom_cannot_fill_stock(self):
        names = {anim("d00specialn"): [True]}
        key = check.crc("specialn_c2")
        families, _, custom = check.inventory("fox", names, [key], {key: SCRIPT})
        self.assertEqual(families["specialn"], {"specialn": "no_motion"})
        self.assertEqual(custom, {"linked": 1})
        self.assertFalse(families["specialairn"])

    def test_missing_and_ambiguous(self):
        key = check.crc("specialn")
        for ids, commands, result in (([key], {}, "no_body_script"),
                                       ([key, key], {key: SCRIPT}, "duplicate_motion"),
                                       ([], {key: SCRIPT}, "script_without_motion"),
                                       ([key], {key: SCRIPT}, "linked")):
            families, _, _ = check.inventory("fox", {anim("d00specialn"): [True]}, ids, commands)
            self.assertEqual(families["specialn"]["specialn"], result)

    def test_invalid_anchors(self):
        key = check.crc("specialn")
        for headers, script in (([True, True], SCRIPT), ([False], SCRIPT), ([True], SCRIPT[:4])):
            with self.assertRaises(ValueError):
                check.inventory("fox", {anim("d00specialn"): headers}, [key], {key: script})

    def test_reference_integrity(self):
        labels = ["SpecialN", "SpecialN_C2", "SpecialN_C3"]
        ids = [check.crc(name.lower()) for name in labels]
        ticks = {name: dict(name=name, owner="body", motion_table_index=i, hash_decimal=ids[i],
                            raw_action_values=[-1] * 6, scripts_present={"game": int(i == 0)})
                 for i, name in enumerate(labels)}
        commands = {ids[0]: SCRIPT}
        rows = [dict(file=check.bindings.BODY + "/game.bin", hash=ids[0], commands=[{}]),
                dict(file="article/game.bin", hash=ids[1], commands=[{}])]

        def verify():
            return check.compare({"specialn": {"specialn": "linked"}}, ids, b"\xff" * 50,
                                 commands, ticks, rows)

        self.assertEqual(verify(), {"stock_script": 1, "custom_no_script": 2})
        for change in (dict(owner="article"), dict(motion_table_index=1),
                       dict(raw_action_values=[255] * 6), dict(scripts_present={"game": 0})):
            prev = ticks["SpecialN"]
            ticks["SpecialN"] = dict(prev, **change)
            with self.assertRaises(ValueError):
                verify()
            ticks["SpecialN"] = prev
        ticks.pop(labels[-1])
        with self.assertRaises(ValueError):
            verify()


if __name__ == "__main__":
    unittest.main()
