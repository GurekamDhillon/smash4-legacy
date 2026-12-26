"""In-memory synthetic metadata tests. No local game files are required.

    python tests/test_legacy_te_inventory.py
"""
import contextlib
import io
import json
from pathlib import Path
import sys
import unittest
from unittest import mock
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import legacy_te_inventory as lte  # noqa: E402


SLOT = lte.SLOTS + "00.masq"
GUIDE = lte.SLOTS + "ids and info.txt"
MENU = "legacyte/cm.bin"
MARKER = "UNPUBLISHED_SAMPLE"


def fixture():
    return {
        MENU: b"\0".join((
            b"Legacy TE 2.5 Code Menu", b"Code Menu Activation: %s", b"Default", b"PM 3.6", b"OFF",
            b"Alternate Stages: %s", b"Enabled", b"Random", b"OFF", b"Hold Z = Scroll Faster",
            b"|Player 3 Codes >", b"P3 Character Select: %s", b"Disable DPad: %s",
            b"Press DPad to select percent: %s", b"Tag Hex: %s", MARKER.encode(),
        )),
        "legacyte/rsbe01.txt": "[Legacy TE] Team Glow CSS Toggle [Tester]\n" + MARKER,
        "credits.txt": "Code Menu button by Tester\n" + MARKER,
        GUIDE: "00 = " + MARKER + "\n01 = Test\n",
        SLOT: bytes([0, 2, 3, 5, 1, 7, 12, 0, 0, 4]),
        lte.SLOTS + "01.masq": bytes([4, 8, 0, 8, 12, 0]),
        "LegacyTE/pf/STAGE/melee/STGsample_00.PAC": MARKER,
        "LegacyTE/pf/stage/melee/STGsample_00_X.pac": MARKER,
        "LegacyTE/pf/stage/melee/STGsample_00_y.pac": MARKER,
        "LegacyTE/pf/stage/melee/STGsample_00_z.pac": MARKER,
        "LegacyTE/pf/stage/melee/STGsample_01_W.pac": MARKER,
        "LegacyTE/pf/module/st_sample_X.rel": MARKER,
        "LegacyTE/pf/module/ft_sample_X.rel": MARKER,
        "LegacyTE/pf/fighter/test/FitTestAltZ.pac": MARKER,
        "LegacyTE/pf/info/portrite/InfFace0876.brres": MARKER,
        "LegacyTE/pf/menu/common/MenSelchrFaceB010.brres": MARKER,
        "LegacyTE/pf/info/costumeslots/notes.masq": MARKER,
        "LegacyTE/ignored.bin": MARKER,
        "LegacyTE/tool.exe": MARKER,
        "LegacyTE/pf/stage/melee/" + MARKER + ".txt": MARKER,
        "other/credits.txt": MARKER,
        "other/LICENSE.txt": MARKER,
    }


def archive_data(files):
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w", compression=zipfile.ZIP_DEFLATED) as archive:
        archive.writestr("LegacyTE/", b"")
        for name, data in files.items():
            archive.writestr(name, data)
    buf.seek(0)
    return buf


def read(files):
    with zipfile.ZipFile(archive_data(files)) as archive:
        return lte.inventory(archive)


class InventoryTests(unittest.TestCase):
    def test_only_metadata_opened(self):
        files = fixture()
        with zipfile.ZipFile(archive_data(files)) as archive:
            with mock.patch.object(archive, "open", wraps=archive.open) as opened:
                report = lte.inventory(archive)
            inspected = [call.args[0].filename for call in opened.call_args_list]
            self.assertCountEqual(inspected, [MENU, "legacyte/rsbe01.txt", "credits.txt",
                                              GUIDE, SLOT, lte.SLOTS + "01.masq"])
            self.assertTrue(all(call.args[1] == "r" for call in opened.call_args_list))
        self.assertEqual(report["archive_files"], len(files))
        self.assertEqual(report["license_named_files"], 1)
        self.assertEqual(report["filename_counts"], {
            "alt_z_packages": 1, "alt_r_packages": 0, "portrait_files": 1, "select_face_files": 1,
        })
        self.assertNotIn(MARKER.lower(), json.dumps(report).lower())

    def test_variant_groups_preserve_numbered_parts(self):
        report = read(fixture())
        self.assertEqual(report["stage_packages"], {
            "files": 5, "filename_stems": 2, "stems_without_base_file": 1,
            "stems_with_xyz": 1, "stems_with_wxyz": 0,
            "suffixes": {"base": 1, "w": 1, "x": 1, "y": 1, "z": 1},
        })
        self.assertEqual(report["stage_modules"]["files"], 1)

    def test_team_mapping_and_footer(self):
        self.assertEqual(read(fixture())["costumes"], {
            "tables": 2, "mapped_slots": 5, "tables_by_size": {"2": 1, "3": 1},
            "team_slots": {"red": 2, "green": 1, "blue": 1, "other": 1},
            "tables_with_all_three_teams": 1, "repeated_ids_within_tables": 1,
        })
        files = fixture()
        files[SLOT] = bytes([1, 2] * 50 + [12, 0])
        self.assertEqual(read(files)["costumes"]["tables_by_size"]["50"], 1)

    def test_known_labels_only(self):
        report = read(fixture())
        menu = report["menu_labels"]
        self.assertEqual(menu["activation_choices"], 3)
        self.assertEqual(menu["alternate_stage_choices"], 3)
        self.assertEqual(menu["friendlies_choices"], 0)
        self.assertEqual(menu["player_pages"], 1)
        self.assertEqual(menu["dpad_disable_controls"], 1)
        self.assertEqual(menu["dpad_percent_controls"], 1)
        self.assertEqual(menu["navigation_hints"], 1)
        self.assertEqual(report["documented_headings"]["team_color"], 1)
        self.assertEqual(report["documented_headings"]["code_menu_button_credit"], 1)
        files = fixture()
        files[MENU] = files[MENU].replace(b"PM 3.6", b"Unknown")
        self.assertEqual(read(files)["menu_labels"]["activation_choices"], 0)

    def test_bad_directory_or_metadata_fails_closed(self):
        for name, data in [
            ("../outside", "x"), (MENU.upper(), "x"), (GUIDE, "00 = A\n00 = B\n"),
            (GUIDE, "00 = A\n"), (MENU, "Unexpected version"), (SLOT, b""), (SLOT, b"\x00\x01"),
            (SLOT, b"\x00\x0c\x00\x01"), (SLOT, b"\x0c\x00\x00"),
            (SLOT, bytes([1, 2] * 51 + [12, 0])),
        ]:
            with self.subTest(name=name), self.assertRaises(ValueError):
                read({**fixture(), name: data})
        files = fixture()
        del files[MENU]
        with self.assertRaises(ValueError):
            read(files)

    def test_encrypted_metadata_is_not_opened(self):
        with zipfile.ZipFile(archive_data(fixture())) as archive:
            archive.getinfo(MENU).flag_bits |= 1
            with mock.patch.object(archive, "open") as opened:
                with self.assertRaises(ValueError):
                    lte.inventory(archive)
                opened.assert_not_called()

    def test_json_only_and_no_private_error_details(self):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            self.assertEqual(lte.main([archive_data(fixture())]), 0)
        self.assertEqual(json.loads(out.getvalue()), read(fixture()))
        self.assertNotIn(MARKER.lower(), out.getvalue().lower())
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            self.assertEqual(lte.main([io.BytesIO(MARKER.encode())]), 1)
            self.assertEqual(lte.main([]), 2)
        self.assertEqual(out.getvalue(), "")
        self.assertNotIn(MARKER, err.getvalue())


if __name__ == "__main__":
    unittest.main()
