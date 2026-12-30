"""Synthetic extracted trees. No game data or guest execution required."""
# SPDX-License-Identifier: GPL-3.0-or-later
import contextlib
import io
import json
import shutil
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import mount_provenance as probe


def write(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)


def title(root, kind, version):
    identity = probe.inv.base.TITLE_IDS[kind]
    menu = probe.inv.base.TITLE_IDS["base"] if kind=="update" else identity
    write(root/"code/app.xml", (f"<app><title_id>{identity}</title_id>"
         f"<title_version>{version:04x}</title_version></app>").encode())
    write(root/"meta/meta.xml", (f"<menu><title_id>{menu}</title_id><region>00000002</region>"
         f"<title_version>{version}</title_version></menu>").encode())


class Provenance(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        folder = tempfile.TemporaryDirectory()
        cls.addClassCleanup(folder.cleanup)
        cls.exe = probe.build(Path(folder.name))

    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.game = Path(temp.name).resolve()/"tést parent"
        self.base, self.update, self.addon = (self.game/k for k in ("original", "patch", "extras"))
        for root,kind,version in ((self.base,"base",16),(self.update,"update",304),(self.addon,"dlc",96)):
            title(root,kind,version)
        for path in ["code/cross_f.rpx","content/ls","content/dt00","content/dt01"]:
            write(self.base/path,b"lower"*160)
        for path in ["code/cross_f.rpx","content/patch/patchlist","content/patch/resource"]:
            write(self.update/path,b"upper"*145)
        self.marker = self.addon/"content/0010/dummy_content.txt"
        write(self.marker,b"synthetic")
        write(self.base/"saves/save.dat",b"excluded")

    def mounted(self):
        return probe.mounted(self.exe,self.game,self.base,self.update)

    def test_overlay_and_exclusions(self):
        result=self.mounted()
        self.assertEqual(result, dict(base_files=3,update_files=5,sampled_files=7,
                                      sampled_reads=14,add_on_files_mounted=0))
        self.assertEqual(probe.inv.markers(self.addon),{16})
        self.marker.write_bytes(b"")
        self.assertEqual(self.mounted(),result)
        with self.assertRaises(probe.inv.Invalid):
            probe.inv.markers(self.addon)

    def test_without_addon_keeps_base_and_patch_playable_files(self):
        # Keep the reference tree intact. Only copied synthetic files are used.
        bare = self.game.parent / "base and update"
        base = shutil.copytree(self.base, bare / "base")
        update = shutil.copytree(self.update, bare / "update")
        self.assertEqual(probe.mounted(self.exe, bare, base, update), self.mounted())
        with self.assertRaises(probe.inv.Invalid):
            probe.inv.title(bare, "dlc", 96)

    def test_marker_in_base_rejected(self):
        write(self.base/"content/0010/dummy_content.txt", b"unexpected")
        with self.assertRaises(probe.inv.Invalid):
            self.mounted()

    def test_shadowed_archive_rejected_even_with_identical_bytes(self):
        write(self.update/"content/ls",(self.base/"content/ls").read_bytes())
        with self.assertRaises(probe.inv.Invalid):
            self.mounted()

    def test_wrong_root_rejected(self):
        with self.assertRaises(probe.inv.Invalid):
            probe.mounted(self.exe,self.game,self.update,self.base)

    def test_missing_update_program_rejected(self):
        (self.update/"code/cross_f.rpx").unlink()
        with self.assertRaises(probe.inv.Invalid):
            self.mounted()

    def test_empty_base_archive_rejected(self):
        write(self.base/"content/dt01",b"")
        with self.assertRaises(probe.inv.Invalid):
            self.mounted()

    def test_duplicate_base_rejected(self):
        title(self.game/"duplicate","base",16)
        with self.assertRaises(probe.inv.Invalid):
            self.mounted()

    def test_duplicate_addon_fails_only_separate_inventory(self):
        title(self.game/"duplicate","dlc",96)
        self.assertEqual(self.mounted()["add_on_files_mounted"],0)
        with self.assertRaises(probe.inv.Invalid):
            probe.inv.title(self.game,"dlc",96)

    def test_invalid_base_metadata(self):
        write(self.base/"meta/meta.xml",b"<menu/>")
        with self.assertRaises(probe.inv.Invalid):
            probe.inspect(self.exe,self.game)

    def test_safe_report(self):
        capture=io.StringIO()
        with patch.object(probe,"build",return_value=self.exe), \
             patch.object(probe,"inspect",side_effect=OSError("private-location")), \
             contextlib.redirect_stdout(capture):
            self.assertEqual(probe.main(["private-location"]),1)
        self.assertNotIn("private-location",capture.getvalue())
        report=json.loads(capture.getvalue())
        for key in ("passed","gameplay_accepted","entitlement_checked"):
            self.assertIs(report[key],False)


if __name__=="__main__":
    unittest.main()
