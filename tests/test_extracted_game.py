"""Native extracted-title checks using only synthetic files and an existing wua_get.

    python tests/test_extracted_game.py path/to/wua_get -v
SPDX-License-Identifier: GPL-3.0-or-later
"""
from argparse import Namespace
import hashlib
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import build_game as build

TOOL = None
BASE = "0005000012345678"
UPDATE = "0005000e12345678"


def title(path, number, data):
    (path / "code").mkdir(parents=True)
    (path / "content/sub").mkdir(parents=True)
    app = f'<app><title_id type="hexBinary" length="8">{number}</title_id></app>'.encode()
    (path / "code/app.xml").write_bytes(app)
    (path / "code/cross_f.rpx").write_bytes(data)
    (path / "content/sub/shared.bin").write_bytes(data)
    return app


@unittest.skipUnless(__name__ == "__main__", "supply a compiled wua_get on the command line")
class Extracted(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve()
        self.dump = self.root / "tést dump"
        self.base = self.dump / "installation"
        self.update = self.dump / "patch"

    def get(self, name, expected=None, folder=None):
        out = self.root / "one.bin"
        out.unlink(missing_ok=True)
        log = self.root / "read.log"
        code = build.run([TOOL, folder or self.dump, name, out.name], log, cwd=self.root)
        if expected is None:
            self.assertNotEqual(code, 0)
            self.assertFalse(out.exists())
        else:
            self.assertEqual(code, 0, build.tail(log))
            self.assertEqual(out.read_bytes(), expected)

    def test_overlay(self):
        title(self.base, BASE, b"old")
        xml = title(self.update, UPDATE, b"new")
        title(self.dump / "extra", "0005000c12345678", b"unrelated DLC")
        (self.base / "content/sub/base.bin").write_bytes(b"retained")
        (self.update / "content/sub/update.bin").write_bytes(b"added")
        (self.base / "saves").mkdir()
        (self.base / "saves/private.txt").write_bytes(b"unmounted")
        self.get("code/app.xml", xml)
        self.get("code/cross_f.rpx", b"new")
        self.get("content/SUB/shared.bin", b"new")
        self.get("content/sub/base.bin", b"retained")
        self.get("content/sub/update.bin", b"added")
        self.get("saves/private.txt")
        self.get("code/cross_f.rpx", b"old", self.base)
        self.assertEqual((self.base / "code/cross_f.rpx").read_bytes(), b"old")

    def test_update_only_never_counts_as_game(self):
        title(self.update, UPDATE, b"patch")
        self.get("code/app.xml")
        self.get("code/cross_f.rpx", folder=self.update)

    def test_mismatched_and_ambiguous_layers(self):
        title(self.base, BASE, b"base")
        title(self.update, "0005000e99999999", b"other")
        self.get("code/cross_f.rpx")
        title(self.dump / "duplicate", UPDATE, b"extra")
        self.get("code/cross_f.rpx")

    def test_bad_xml_and_missing_content(self):
        title(self.base, BASE, b"base")
        xml = self.base / "code/app.xml"
        valid = xml.read_bytes()
        xml.write_bytes(valid + valid)
        self.get("code/app.xml", folder=self.base)
        xml.write_bytes(valid)
        (self.base / "content").rename(self.base / "unused")
        self.get("code/cross_f.rpx")

    def test_build_path_checks_the_mounted_program(self):
        title(self.base, BASE, b"base")
        title(self.update, UPDATE, b"patch")
        args = Namespace(game=self.dump, rpx=None, other_file=False)
        original = build.run

        def extract(command, log, **opts):
            if command[0] == "cmake":
                return 0  # use the already built tool, never compile a game
            self.assertEqual(Path(command[0]).stem, "wua_get")
            return original([TOOL, *command[1:]], log, **opts)

        with patch.object(build, "run", side_effect=extract):
            with self.assertRaisesRegex(build.Failed, "v304"):
                build.program(args, self.root, [], {})
            with patch.object(build.check_smash4_dump, "KNOWN", hashlib.sha1(b"patch").hexdigest()):
                path = build.program(args, self.root, [], {})
                self.assertEqual(path.read_bytes(), b"patch")
                args.game = self.update
                with self.assertRaises(build.Failed):
                    build.program(args, self.root, [], {})
                self.assertEqual(path.read_bytes(), b"patch")


if __name__ == "__main__":
    if len(sys.argv) < 2 or not (TOOL := Path(sys.argv.pop(1)).resolve()).is_file():
        sys.exit("supply an existing wua_get path")
    unittest.main()
