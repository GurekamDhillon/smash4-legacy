"""From the project root run python -B -m unittest discover -s tests/launcher."""
# SPDX-License-Identifier: GPL-3.0-or-later
import contextlib
import io
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch
import zlib

from launcher import client, glory


class Files(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name) / "private-test-parent"
        self.base = self.title("base")
        self.update = self.title("update")

    def title(self, key, suffix="", version=304, identity=None):
        path = self.root / ("private-" + key + suffix)
        (path / "code").mkdir(parents=True, exist_ok=True)
        (path / "meta").mkdir(exist_ok=True)
        value = identity or glory.layout.TITLE_IDS[key]
        (path / "code/app.xml").write_text(
            f"<app><title_id>{value}</title_id><title_version>{version:x}</title_version></app>")
        for entry in glory.layout.EXPECTED[key]:
            target = path / entry
            if entry.endswith("/"):
                target.mkdir(parents=True, exist_ok=True)
            else:
                target.write_bytes(b"synthetic")
        return path

    def invoke(self, expected, profile="vanilla", extra=()):
        output = io.StringIO()
        args = ["client", "--profile", profile, "--4glory-check", str(self.root), *extra]
        with patch.object(sys, "argv", args), patch.object(client, "Profile") as profile_type, \
                patch.object(client, "run") as run, contextlib.redirect_stdout(output), \
                contextlib.redirect_stderr(output):
            try:
                client.main()
                code = 0
            except SystemExit as exc:
                code = exc.code
            profile_type.assert_not_called()
            run.assert_not_called()
        text = output.getvalue()
        self.assertNotIn("private-", text)
        self.assertNotIn(str(self.root), text)
        self.assertEqual(expected, code, text)
        if expected != 2:
            report = json.loads(text)
            self.assertFalse(report["crossplay_verified"])
            self.assertEqual(report["file_check_passed"], expected == 0)
            return report

    def test_dlc_optional_and_multiblock(self):
        program = b"X" * (1024 * 1024) + b"tail"
        (self.update / "code/cross_f.rpx").write_bytes(program)
        with patch.object(glory, "UPDATE_CRC32", zlib.crc32(program)):
            self.assertEqual(self.invoke(0)["titles"]["dlc"], "absent (optional)")
            self.title("dlc")
            self.assertTrue(self.invoke(0)["update_crc32_matches"])
            self.title("dlc", identity="0005000C10144E00")
            self.assertIn("wrong title", self.invoke(1)["titles"]["dlc"])

    def test_wrong_crc_independent_of_legacy(self):
        self.assertEqual(glory.UPDATE_CRC32, 0x63FAA900)
        with patch.object(glory.layout.check_smash4_dump, "KNOWN", glory.hashlib.sha1(b"synthetic").hexdigest()):
            report = self.invoke(1)
        self.assertTrue(report["legacy_update_matches"])
        self.assertFalse(report["update_crc32_matches"])

    def test_incomplete_directories(self):
        (self.base / "meta").rmdir()
        (self.update / "code/cross_f.rpx").unlink()
        report = self.invoke(1)
        self.assertIsNone(report["update_crc32_matches"])
        self.assertIn("meta/", str(report["issues"]))
        (self.base / "code/app.xml").write_text("<app>")
        self.assertEqual(self.invoke(1)["titles"]["base"], "missing")

    def test_wrong_version_region_and_duplicate(self):
        self.title("update", version=303)
        self.assertIn("v304", str(self.invoke(1)["issues"]))
        self.title("update", identity="0005000E10144E00")
        self.assertEqual(self.invoke(1)["titles"]["update"], "wrong title")
        self.title("base", suffix="2")
        self.assertEqual(self.invoke(1)["titles"]["base"], "ambiguous")

    def test_isolation(self):
        self.invoke(2, profile="legacy")
        self.invoke(2, extra=["--legacy-outfits", "private-overlay"])
        self.invoke(2, extra=["--rollback-check"])
        with patch.object(glory.layout, "_plain", side_effect=AssertionError):
            self.assertFalse(glory.inspect(r"\\fixture\share")["file_check_passed"])
