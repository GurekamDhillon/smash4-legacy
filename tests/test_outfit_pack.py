"""Headless synthetic Legacy outfit staging. No game files or devices.

python -B tests/test_outfit_pack.py
"""
# SPDX-License-Identifier: GPL-3.0-or-later
from pathlib import Path
import os
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from launcher import outfit_pack as pack


def resource(entries, overrides=None):
    """Synthetic named RF rows. Packed fixtures may supply explicit offsets and flags."""
    labels = bytearray(b"\0")
    rows = bytearray()
    seen = set()
    for path, (stored, full) in sorted(entries.items()):
        parts = path.split("/")
        for depth, part in enumerate(parts, 1):
            prefix = tuple(parts[:depth])
            if prefix in seen:
                continue
            seen.add(prefix)
            folder = depth < len(parts)
            key = "/".join(prefix) + ("/" if folder else "")
            default = (0, 0, 0, 0x200) if folder else (416, stored, full, 0x800)
            offset, size, decoded, flags = (overrides or {}).get(key, default)
            rows += struct.pack("<6I", offset, len(labels), size, decoded, 0, depth | flags)
            labels += part.encode("ascii") + (b"/" if folder else b"") + b"\0"
    assert len(labels) < 0x2000
    body = struct.pack("<6I", 0, 0, 0, 0, 0, 0x200) + rows
    strings = 128 + len(body)
    body += struct.pack("<I", 1) + labels.ljust(0x2000, b"\0") + struct.pack("<II", 1, 0)
    header = struct.pack("<4s10I", b"RF\6\0", 128, 0, 128, len(rows) + 24, 0, 0, len(body), strings, 0, len(seen) + 1)
    return header.ljust(128, b"\0") + zlib.compress(body)


def models(fighter, kind="c"):
    return {f"fighter/{fighter}/model/body/{kind}{slot}/model.{suffix}": f"{fighter}-{slot}-{suffix}".encode()
            for slot in ("08", "09") for suffix in ("nud", "nut")}


def write(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)


class OutfitPack(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name) / "staging"
        self.out = self.root.parent / "legacy" / "outfits.bin"
        self.patch = self.root / "patch"
        self.body = self.patch / "data/fighter/fox/model/body/c08/model.nud"
        self.records = {"misc/stock-only.bin": (300, 300)}
        self.add(models("fox"))
        self.table = b"synthetic character data" * 50
        for lang in pack.LOCALES:
            data = zlib.compress(self.table) if lang == "(us_fr)" else self.table
            write(self.patch / ("data" + lang) / pack.TABLE, data)
        self.reindex()

    def add(self, contents):
        for name, data in contents.items():
            write(self.patch / "data" / name, data)
            self.records[name] = (len(data), len(data))

    def reindex(self):
        for lang in pack.LOCALES:
            length = (self.patch / ("data" + lang) / pack.TABLE).stat().st_size
            write(self.patch / ("resource" + lang), resource(self.records | {pack.TABLE: (length, len(self.table))}))

    def reject(self):
        write(self.out, b"old")
        with self.assertRaises(ValueError):
            pack.build(self.root, self.out)
        self.assertEqual(self.out.read_bytes(), b"old")
        self.assertEqual(list(self.out.parent.iterdir()), [self.out])

    def test_stream(self):
        self.add(models("mario") | models("fox", "l") | {
            "ui/replace/chr/chr_11/chr_11_Fox_09.nut": b"portrait",
            "ui/replace/append/chr/stock_90/stock_90_Fox_10.nut": b"stock",
        })
        self.reindex()
        write(self.patch / "patchlist", b"synthetic\0patchlist")
        result = pack.build(self.root, self.out)
        blob = self.out.read_bytes()
        paths = {p.relative_to(self.root).as_posix(): p.read_bytes() for p in self.root.rglob("*") if p.is_file()}
        self.assertEqual(result, dict(fighters=2, tables=4, files=len(paths), bytes=len(blob)))
        self.assertEqual(blob[:12], b"S4OUTF1\n" + struct.pack(">I", len(paths)))
        at = 12
        for name in sorted(paths, key=str.lower):
            length, size = struct.unpack_from(">HI", blob, at)
            at += 6
            self.assertEqual(blob[at:at+length], name.encode("ascii"))
            at += length
            self.assertEqual(blob[at:at+size], paths[name])
            at += size
        self.assertEqual(at, len(blob))
        pack.build(self.root, self.out)
        self.assertEqual(self.out.read_bytes(), blob)

    def test_all_four_tables_and_indexes(self):
        for lang in pack.LOCALES:
            for f in (self.patch / ("data" + lang) / pack.TABLE, self.patch / ("resource" + lang)):
                old = f.read_bytes()
                f.unlink()
                self.reject()
                f.write_bytes(b"!" * len(old))
                self.reject()
                f.write_bytes(old)

    def test_model_pairs(self):
        self.add(models("mario"))
        self.reindex()
        for name in models("mario"):
            with self.subTest(name=name):
                file = self.patch / "data" / name
                old = file.read_bytes()
                file.unlink()
                self.reject()
                file.write_bytes(old)
        self.add(models("unknown"))
        self.reindex()
        self.reject()

    def test_index_coverage(self):
        key = self.body.relative_to(self.patch / "data").as_posix()
        entries = self.records | {pack.TABLE: (len(self.table), len(self.table))}
        for bad in ({k: v for k, v in entries.items() if k != key}, entries | {key: (1, 1)},
                    entries | {key: (self.body.stat().st_size, 200)},
                    entries | {key.upper(): entries[key]}, entries | {"../escape": (4, 4)},
                    entries | {key.replace(".nud", ".vbn"): (9, 9)}):
            write(self.patch / "resource(us_sp)", resource(bad))
            self.reject()

    def test_host_files(self):
        for key in ("unexpected", "patch/extra.bin", "patch/data/stage/packed", "patch/resource.dec",
                    "patch/data/param/other.bin", "patch/data/with space", "patch/data/aliasé"):
            file = self.root / key
            write(file, b"other")
            self.reject()
            file.unlink()
            if file.parent.name == "stage":
                file.parent.rmdir()
        self.add({"fighter/fox/model/body/c08/packed": b"packed"})
        self.reindex()
        self.reject()

    def test_limits(self):
        for key, cap in (("LIMIT", 64), ("MAX_FILES", 3), ("MAX_PATH", 24)):
            with patch.object(pack, key, cap):
                self.reject()
        self.body.write_bytes(b"")
        self.reject()

    def test_read_or_write_failure_keeps_previous(self):
        with patch.object(pack.os, "replace", side_effect=OSError("full")):
            self.reject()
        copy = pack.copy_checked

        def change(item, output, full):
            result = copy(item, output, full)
            if item[0] == self.body:
                self.body.write_bytes(b"changed")
            return result

        with patch.object(pack, "copy_checked", side_effect=change):
            self.reject()

    def test_traversal_and_output(self):
        for folder, dest in ((self.root, self.root / "bad"), (self.root / ".." / "staging", self.out),
                             (self.root, self.root / ".." / "bad"), (self.root, pack.ROOT / "docs" / "bad")):
            with self.assertRaises(ValueError):
                pack.build(folder, dest)

    def test_hardlinks(self):
        twin = self.root.parent / "twin"
        os.link(self.body, twin)
        self.reject()
        twin.unlink()
        self.out.unlink()
        os.link(self.body, self.out)
        with self.assertRaises(ValueError):
            pack.build(self.root, self.out)

    def test_symlinks(self):
        other = self.root.parent / "outside"
        self.body.rename(other)
        try:
            self.body.symlink_to(other)
        except OSError as error:
            self.skipTest(str(error))
        self.reject()


if __name__ == "__main__":
    unittest.main()
