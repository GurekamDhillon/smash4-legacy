"""Compile the production content reader against synthetic title trees and outfit packs.

python -B tests/test_outfit_mount.py
Requires Clang with C++20. On Windows, use an x64 developer environment.
"""
# SPDX-License-Identifier: GPL-3.0-or-later
from pathlib import Path
import os
import struct
import subprocess
import sys
import tempfile
import unittest

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
sys.path.insert(0, str(HERE))
from test_outfit_pack import models, pack, resource, write


def run(*command, cwd):
    flags = (subprocess.CREATE_NO_WINDOW | subprocess.BELOW_NORMAL_PRIORITY_CLASS) if os.name == "nt" else 0
    result = subprocess.run(command, cwd=cwd, capture_output=True, timeout=120, creationflags=flags,
                            env=dict(os.environ, TEMP=str(cwd), TMP=str(cwd), TMPDIR=str(cwd)))
    if result.returncode:
        raise AssertionError(result.stderr.decode("utf-8", "replace"))


def staging(root):
    files = models("fox")
    files["fighter/fox/model/body/c09/model.vbn"] = b"P" * 65535 + b"QR"
    files[pack.TABLE] = b"synthetic table"
    index = resource({key: (len(data), len(data)) for key, data in files.items()})
    for suffix in pack.LOCALES:
        write(root / "patch" / ("resource" + suffix), index)
        write(root / "patch" / ("data" + suffix) / pack.TABLE, files[pack.TABLE])
    for name, data in files.items():
        write(root / "patch/data" / name, data)


def title(folder, *, version=304, region="10144f00", update=True):
    for kind, ver in [("00050000", 0), ("0005000e", version)]:
        if ver and not update:
            return
        identity = kind + region
        root = folder / f"{identity}_v{ver}"
        xml = f"<app><title_id>{identity}</title_id><title_version>{ver:04x}</title_version></app>"
        write(root / "code/app.xml", xml.encode("ascii"))
        write(root / "code/cross_f.rpx", b"update program" if ver else b"base program")
        if ver:
            write(root / "content/patch/resource", b"stock index")
            write(root / "content/patch/update.bin", b"updated")
            write(root / "content/patch/data/fighter/fox/model/body/c08/model.nud", b"stock")
        else:
            write(root / "content/base-only.bin", b"A" * 65535 + b"BC")
            write(root / "content/patch/update.bin", b"superseded")


class Mount(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        folder = tempfile.TemporaryDirectory()
        cls.addClassCleanup(folder.cleanup)
        root = Path(folder.name)
        cls.exe = root / ("mount.exe" if os.name == "nt" else "mount")
        obj = root / ("zstd.obj" if os.name == "nt" else "zstd.o")
        run("clang", "-c", ROOT / "third_party/zstd/zstddeclib.c", "-o", obj, cwd=root)
        run("clang++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-D_CRT_SECURE_NO_WARNINGS", "-I", ROOT / "runtime/ppc",
            HERE / "driver/outfit_mount.cpp", ROOT / "runtime/files/content.cpp", obj, "-o", cls.exe, cwd=root)
        staging(root / "staging")
        output = root / "valid.pack"
        result = pack.build(root / "staging", output)
        if result["fighters"] != 1 or result["tables"] != 4:
            raise AssertionError(result)
        cls.blob = output.read_bytes()

    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.game = self.root / "title"
        self.pack = self.root / "overlay.pack"
        self.pack.write_bytes(self.blob)

    def check_both(self, expectation):
        archive = self.root / "test.wua"
        run(sys.executable, "-B", HERE / "os/make_wua.py", self.game, archive, cwd=self.root)
        for game in (self.game, archive):
            with self.subTest(game=game.name):
                run(self.exe, expectation, game, self.pack, cwd=self.root)

    def test_freeze_precedence_and_stock_reopen(self):
        title(self.game)
        self.check_both("accept")

    def test_no_update(self):
        title(self.game, update=False)
        self.check_both("reject")

    def test_other_region(self):
        title(self.game, region="10145000")
        self.check_both("reject")

    def test_other_update(self):
        title(self.game, version=303)
        self.check_both("reject")

    def test_file_directory_collision(self):
        title(self.game)
        write(self.game / "0005000e10144f00_v304/content/patch/data/param", b"collision")
        self.check_both("reject")

    def test_bad_packs(self):
        title(self.game)
        b = self.blob
        path = b"patch/data/fighter/fox/model/body/c09/model.nut"
        self.assertIn(path, b)
        for case, data in {
            "magic": b"!" + b[1:], "short": b[:-1], "extra": b + b"!", "count": b[:8] + bytes(4) + b[12:],
            "path": b[:12] + struct.pack(">H", 513) + b[14:],
            "size": b[:14] + struct.pack(">I", 0xffffffff) + b[18:],
            "traversal": b.replace(path, path.replace(b"fox", b"../")),
            "missing pair": b.replace(path, path.replace(b"c09", b"c10")),
            "duplicate": b.replace(path, path.replace(b"model.nut", b"model.nud")),
            "unsorted": b.replace(path, path.replace(b"model.nut", b"model.aaa")),
            "locale": b.replace(b"patch/resource(us_fr)", b"patch/resource(us_zz)"),
        }.items():
            with self.subTest(case=case):
                self.pack.write_bytes(data)
                run(self.exe, "reject", self.game, self.pack, cwd=self.root)


if __name__ == "__main__":
    unittest.main()
