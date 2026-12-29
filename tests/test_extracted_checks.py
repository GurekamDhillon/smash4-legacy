"""Synthetic extracted-title inventories. No game, archive reader or hardware needed."""
# SPDX-License-Identifier: GPL-3.0-or-later
import contextlib
import hashlib
import io
import json
from pathlib import Path
import shutil
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch
import zlib

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / "tools"), str(ROOT / "tests")]
import local_checks as checks
from rpx_builder import Builder


def program(path, instruction):
    b = Builder()
    text = b.section(".text", 1, 6, 0x02000000, struct.pack(">I", instruction))
    b.symbol("", 0x02000000, 4, 0x12, text)
    b.write(path, 0x02000000)
    return hashlib.sha1(path.read_bytes()).hexdigest()


class Extracted(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.folder = Path(tmp.name)/"private"
        self.parent = Path(tmp.name)/"titles"
        self.base, self.update, self.dlc = (self.parent/name for name in ("new base", "patch", "extras"))
        for root, kind, version in ((self.base, "base", 16), (self.update, "update", 304), (self.dlc, "dlc", 96)):
            title = checks.base_readiness.TITLE_IDS[kind]
            self.write(root/"code/app.xml", f'<app><title_id>{title}</title_id>'
                       f'<title_version type="hexBinary">{version:04X}</title_version></app>'.encode())
            if kind == "update":
                title = checks.base_readiness.TITLE_IDS["base"]
            self.write(root/"meta/meta.xml", f'<menu><title_id>{title}</title_id><title_version>{version}</title_version>'
                       '<region type="hexBinary">00000002</region></menu>'.encode())
        program(self.base/"code/cross_f.rpx", 0x60000000)
        known = program(self.update/"code/cross_f.rpx", 0x4E800020)
        mock = patch.object(checks.check_smash4_dump, "KNOWN", known)
        mock.start()
        self.addCleanup(mock.stop)
        self.write(self.base/"content/dt00", b"RF" + bytes(200))
        self.write(self.base/"content/ls", b"of\x02\0" +
                   struct.pack("<IIIIHxx", 1, zlib.crc32(b"resource", 0xffffffff), 0, 202, 0))
        for root, files in ((self.base, ["dt01", "movie/movie.mp4", "sound/bgm/music"]),
                            (self.update, ["patch/resource", "patch/patchlist", "patch/data/a"]),
                            (self.dlc, ["0010/a", "0010/b", "002a/a"])):
            for name in files:
                self.write(root/"content"/name, b"RF"+bytes(200))

    def write(self, path, data):
        path.parent.mkdir(exist_ok=True, parents=True)
        path.write_bytes(data)

    def run_check(self, base=True, dlc=True):
        text = io.StringIO()
        with contextlib.redirect_stdout(text), patch.object(checks, "build", side_effect=AssertionError):
            code = checks.main(["--game", str(self.parent), "--folder", str(self.folder)])
        self.assertEqual(code, 0 if base and dlc else 1, text.getvalue())
        self.assertNotIn(str(self.parent), text.getvalue())
        self.assertNotIn("002a", text.getvalue())
        data = json.loads((self.folder/"record.json").read_text(encoding="utf8"))
        self.assertIs(data["results"]["base-content"]["passed"], base)
        self.assertIs(data["results"]["dlc-content"]["passed"], dlc)
        return data

    def test_private_manifest_and_full_reads(self):
        (self.base/"content/dt01").write_bytes(bytes((1 << 20) + 7))
        self.write(self.base/"unmounted/stuff", b"unrelated")
        data = self.run_check()
        self.assertEqual(data["dlc_packs"], {"content/0010/": [2, 404], "content/002a/": [1, 202]})
        self.assertEqual(len(data["titles"]), 3)
        for record in data["titles"]:
            root = self.parent/record["folder"]
            expected = {p.relative_to(root).as_posix(): p.stat().st_size for part in ("meta", "content", "code")
                        for p in (root/part).rglob("*") if p.is_file()}
            self.assertEqual(record["manifest"], expected)
            self.assertEqual((record["files"], record["bytes_read"], record["bytes"]),
                             (len(expected), sum(expected.values()), sum(expected.values())))
            self.assertEqual(record["resource_in_archives"], root == self.base)

    def test_manifest_identity_and_region(self):
        for root, name, old, new in ((self.base, "code/app.xml", "0010", "0000"),
                                     (self.update, "code/app.xml", "0130", "0304"),
                                     (self.dlc, "code/app.xml", "0060", "0096"),
                                     (self.base, "meta/meta.xml", ">16<", ">17<"),
                                     (self.base, "meta/meta.xml", "00000002", "00000004"),
                                     (self.update, "meta/meta.xml", "0005000010", "0005000E10"),
                                     (self.dlc, "meta/meta.xml", "00000002", "00000001"),
                                     (self.dlc, "code/app.xml", "10144F00", "10145000")):
            with self.subTest(root=root.name, name=name, old=old):
                p = root/name
                original = p.read_text()
                p.write_text(original.replace(old, new))
                self.run_check(base=root == self.dlc, dlc=root != self.dlc)
                p.write_text(original)

    def test_duplicate_update_and_absent_dlc(self):
        shutil.copytree(self.update, self.parent/"duplicate")
        self.run_check(base=False)
        self.dlc.rename(self.folder/"unmounted")
        self.run_check(base=False, dlc=False)

    def test_truncated_program_and_wrong_known_program(self):
        app = self.base/"code/cross_f.rpx"
        raw = app.read_bytes()
        app.write_bytes(raw[:32])
        self.run_check(base=False)
        app.write_bytes(raw)
        program(self.update/"code/cross_f.rpx", 0x60000001)
        self.run_check(base=False)

    def test_missing_embedded_resource_and_empty_override(self):
        (self.base/"content/dt00").write_bytes(b"RF")
        self.run_check(base=False)
        (self.base/"content/resource").write_bytes(b"RF"+bytes(200))
        self.run_check()
        (self.base/"content/resource").write_bytes(b"")
        self.run_check(base=False)

    def test_missing_media_or_shadowing(self):
        self.write(self.update/"content/dt00", b"")
        self.run_check(base=False)
        (self.update/"content/dt00").unlink()
        (self.base/"content/movie/movie.mp4").unlink()
        self.run_check(base=False)

    def test_short_reads_and_growth(self):
        file = self.base/"content/dt00"
        info = file.stat()
        for n in (info.st_size-1, info.st_size+1):
            self.assertFalse(checks.whole(file, n, info.st_mtime_ns, info.st_dev, info.st_ino))
        real = checks.whole

        def damaged(path, *args):
            if path == self.update/"content/patch/data/a":
                raise OSError("read failed")
            return real(path, *args)
        with patch.object(checks, "whole", damaged):
            data = self.run_check(base=False)
            self.assertEqual(sum(row["unreadable"] for row in data["titles"]), 1)

    def test_no_hybrid_when_files_change_during_inventory(self):
        real = checks.whole

        def changed(path, *args):
            if path == self.base/"content/dt01":
                self.write(self.base/"content/new", b"late arrival")
            return real(path, *args)
        with patch.object(checks, "whole", changed):
            self.run_check(base=False)


if __name__ == "__main__":
    unittest.main()
