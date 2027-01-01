"""Compare synthetic directory and WUA views. Pass the built reader library."""
# SPDX-License-Identifier: GPL-3.0-or-later
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parent / "presentation")]
from archive_stages import mounted
from test_dump import Game
from dump import Dump, Invalid


class Archive(unittest.TestCase):
    reader = None

    def setUp(self):
        if not self.reader:
            self.skipTest("run with the content reader library")
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.fixture = Game(self.root)
        self.archive = self.root / "test.wua"
        self.tree = self.root / "tree"
        shutil.copytree(self.fixture.game, self.tree / "0005000010144f00_v16")
        shutil.copytree(self.fixture.update, self.tree / "0005000e10144f00_v304")

    def pack(self):
        subprocess.run([sys.executable, "-B", HERE.parent / "os/make_wua.py", self.tree, self.archive],
                       check=True, timeout=30)

    def test_overlay_and_reopen(self):
        self.pack()
        original = Dump(self.fixture.game, self.fixture.update)
        previous = None
        for _ in range(2):
            with mounted(self.reader, self.archive) as view:
                if previous is not None:
                    with self.assertRaises(Invalid):
                        previous.read_at(0, 1)
                self.assertEqual(view.files, original.files)
                for key in original.files:
                    if not key.endswith("/"):
                        self.assertEqual(view.read(key), original.read(key), key)
                member = view.base / "dt01"
                self.assertFalse((view.base / "../dt00").is_file())
                with self.assertRaises(Invalid):
                    member.read_at(member.st_size, 1)
                with self.assertRaises(Invalid):
                    member.read_at(-1, 1)
                with self.assertRaises(Invalid), mounted(self.reader, self.archive):
                    self.fail("nested open replaced the live mount")
                self.assertTrue(member.read_at(0, 1))
            previous = member
            with self.assertRaises(Invalid):
                member.read_at(0, 1)

    def test_bad_index_releases_mount(self):
        resource = self.tree / "0005000e10144f00_v304/content/patch/resource"
        resource.write_bytes(b"bad")
        self.pack()
        with self.assertRaisesRegex(Invalid, "not an index"), mounted(self.reader, self.archive):
            self.fail("bad resource accepted")
        self.archive = self.root / "repaired.wua"
        shutil.copyfile(self.fixture.patch / "resource", resource)
        self.pack()
        with mounted(self.reader, self.archive) as view:
            self.assertTrue(view.files)


if __name__ == "__main__":
    if len(sys.argv) > 1 and not sys.argv[1].startswith("-"):
        Archive.reader = Path(sys.argv.pop(1))
    unittest.main()
