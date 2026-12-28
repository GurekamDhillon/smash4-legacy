"""Synthetic s4-overlay-1 receipts and private launcher packs. No builder or retail content."""
# SPDX-License-Identifier: GPL-3.0-or-later
from pathlib import Path
import hashlib
import json
import os
import struct
import tempfile
import unittest
from unittest.mock import patch
import zlib

from test_outfit_pack import pack, resource, write
from launcher import client
from tools import base_readiness

BODY = "data/fighter/fox/model/body/c08/packed"
UI = "data/ui/replace/chr/chr_11/packed"
PART = "data/fighter/fox/model/gun/packed"
UPDATE = "0005000e10144f00_v304/content/patch"


def listing(names):
    head = struct.pack("<4sI", b"\1\0PL", len(names)).ljust(128, b"\0")
    return head + b"".join(n.encode().ljust(128, b"\0") for n in sorted(names))


def publish(root, game):
    originals, entries = {}, {}
    folder = root / "content/patch"
    for path in folder.rglob("*"):
        if path.is_file():
            name = path.relative_to(folder).as_posix()
            entries[name] = dict(size=path.stat().st_size, sha256=hashlib.sha256(path.read_bytes()).hexdigest())
            source = game / UPDATE / name
            if source.is_file():
                originals[name] = hashlib.sha256(source.read_bytes()).hexdigest()
    doc = dict(schema="s4-overlay-1", profile="legacy", files=entries, over=originals)
    write(root / "overlay.json", json.dumps(doc).encode())
    return doc


def packed_staging(root, game, *, regional=False):
    from test_outfit_mount import title
    title(game)
    patch = root / "content/patch"
    packages = set()
    for lang in pack.LOCALES:
        entries, rows = {}, {}

        def package(name, contents):
            data = bytearray(b"\xcc" * 128)
            folder = name.split("/", 1)[1].removesuffix("packed")
            for leaf, payload in contents.items():
                raw = zlib.compress(payload) if len(payload) > 1024 else payload
                data += b"\xcc" * (-len(data) % 128)
                entries[folder + leaf] = len(raw), len(payload)
                rows[folder + leaf] = len(data), len(raw), len(payload), 0x800
                data += raw
            rows[folder] = 0, len(data), len(data), 0x1e00
            write(patch / name, data)
            packages.add(name)

        for slot in ("08", "09"):
            package(BODY.replace("08", slot), {f"model.{ext}": f"fox-{slot}-{ext}".encode()
                                                for ext in ("nud", "nut")})
        package(PART, {"c08/model.nud": b"part 8", "c09/model.nud": b"part 9"})
        if regional:
            for fighter in ("cloud", "robot"):
                for slot in (("c08", "c09", "l09") if fighter == "cloud" else ("c08", "c09")):
                    package(f"data/fighter/{fighter}/model/body/{slot}/packed",
                            {"model.nud": b"mesh", "model.nut": b"color"})
            for part in ("gyro", "gyroholder"):
                suffix = f"/fighter/robot/model/{part}/packed"
                package("data" + suffix, {"c08/model.nud": b"common"})
                if lang:
                    package("data" + lang + suffix, {"c08/model.nud": b"regional"})
            portraits = "/ui/replace/append/chr/packed"
            package("data" + portraits, {"chr_11/chr_11_Cloud_09.nut": b"picture"})
            if lang in ("(us_fr)", "(us_sp)"):
                package("data" + lang + portraits, {"chr_11/chr_11_Cloud_09.nut": b"local picture"})
        package(UI, {"chr_11_Fox_09.nut": b"image 9", "chr_11_Fox_10.nut": b"image 10"})
        if lang == "(us_fr)":
            package(UI.replace("data/", "data(us_fr)/"), {"chr_11_Fox_09.nut": b"regional alternative"})
        package("data" + lang + "/param/packed", {"ui/ui_character_db.bin": b"Synthetic slots" * 90})
        write(patch / ("resource" + lang), resource(entries, rows))
        write(game / UPDATE / ("resource" + lang), b"original " + lang.encode())
    write(game / UPDATE / PART, b"original parts")
    write(game / UPDATE / "patchlist", listing({PART, "data/original/packed"}))
    write(patch / "patchlist", listing(packages | {"data/original/packed"}))
    return publish(root, game)


class PackedOutfits(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.home = Path(tmp.name)
        self.root, self.game = self.home / "overlay", self.home / "title"
        self.files = self.root / "content/patch"
        self.out = self.home / "outfits.bin"
        self.doc = packed_staging(self.root, self.game)

    def reject(self):
        write(self.out, b"previous")
        with self.assertRaises(ValueError):
            pack.build(self.root, self.out, game=self.game)
        self.assertEqual(self.out.read_bytes(), b"previous")
        self.assertEqual(set(self.home.iterdir()), {self.game, self.root, self.out})

    def test_exact_pack(self):
        summary = pack.build(self.root, self.out, game=self.game)
        blob = self.out.read_bytes()
        names = sorted(self.doc["files"], key=str.lower)
        self.assertEqual(summary, dict(fighters=1, tables=4, files=len(names), bytes=len(blob)))
        self.assertEqual(blob[:12], b"S4OUTF2\n" + struct.pack(">I", len(names)))
        at = 12
        for name in names:
            length, size = struct.unpack_from(">HI", blob, at)
            at += 6
            self.assertEqual(blob[at:at+length], ("patch/" + name).encode())
            at += length
            self.assertEqual(blob[at:at+size], (self.files / name).read_bytes())
            at += size
        self.assertEqual(at, len(blob))
        pack.build(self.root, self.out, game=self.game)
        self.assertEqual(blob, self.out.read_bytes())

    def test_regional_parts_and_odd_cloud_low_detail(self):
        packed_staging(self.root, self.game, regional=True)
        summary = pack.build(self.root, self.out, game=self.game)
        self.assertEqual((summary["fighters"], summary["tables"]), (3, 4))

    def test_regional_parts_require_common_and_paired_bodies(self):
        packed_staging(self.root, self.game, regional=True)
        inventory, _ = pack.inventory(self.files.parent)
        update = self.game / UPDATE
        names, *_ = pack.receipt(self.root, inventory, update)
        for path, expected in [
                ("data/fighter/robot/model/gyro/packed", "shared data"),
                ("data/ui/replace/append/chr/packed", "shared data"),
                ("data/fighter/cloud/model/body/c08/packed", "paired outfit"),
                ("data/fighter/cloud/model/body/c09/packed", "paired outfit")]:
            with self.subTest(path=path), self.assertRaisesRegex(ValueError, expected):
                pack.validate_packages({k: v for k, v in names.items() if k != path}, update)
        for extra in ("data(us_en)/ui/replace/append/chr/packed", "data(us_fr)/fighter/fox/model/gun/packed",
                      "data(us_jp)/fighter/robot/model/gyro/packed", "data(us_en)/fighter/robot/model/body/c08/packed"):
            with self.subTest(extra=extra), self.assertRaisesRegex(ValueError, "Unsupported"):
                pack.validate_packages({**names, extra: names[PART]}, update)
        with self.assertRaisesRegex(ValueError, "paired outfit"):
            pack.validate_packages({**names, BODY.replace("c08", "l09"): names[BODY]}, update)

    def test_exact_receipt(self):
        manifest = self.root / "overlay.json"
        manifest.unlink()
        self.reject()
        write(manifest, b'{"schema":"wrong",' + json.dumps(self.doc).encode()[1:])
        self.reject()
        entry = self.doc["files"][BODY]
        for change in [
            {"schema": "s4-overlay-2"}, {"profile": "vanilla"}, {"other": True},
            {"over": {}}, {"files": {}}, {"over": self.doc["over"] | {BODY: "0"*64}},
            {"over": self.doc["over"] | {PART: "0"*64}},
            *({"files": self.doc["files"] | {BODY: entry | delta}} for delta in (
                {"size": True}, {"size": float(entry["size"])}, {"size": entry["size"]-1},
                {"sha256": "0"*64}, {"sha256": "x"}, {"extra": "field"})),
        ]:
            write(manifest, json.dumps(self.doc | change).encode())
            self.reject()

    def test_manifest_paths_never_drive_reads(self):
        for path in ("../other", "content/patch/patchlist", "C:/outside", "/absolute", "data\\bad",
                     "data//file", BODY.upper(), "patch/resource"):
            doc = self.doc | {"files": self.doc["files"] | {path: self.doc["files"][BODY]}}
            write(self.root / "overlay.json", json.dumps(doc).encode())
            self.reject()

    def test_wrong_version_wrong_region_and_missing_update(self):
        xml = (self.game / UPDATE).parents[1] / "code/app.xml"
        data = xml.read_bytes()
        for changed in (data.replace(b"0130", b"012f"), data.replace(b"10144f00", b"10145000")):
            write(xml, changed)
            self.reject()
        xml.unlink()
        self.reject()
        write(xml, data)
        write(self.game / "another/code/app.xml", data)
        self.reject()

    def test_update_changes(self):
        original = self.game / UPDATE / PART
        data = original.read_bytes()
        original.write_bytes(b"?" * len(data))
        self.reject()
        original.unlink()
        self.reject()
        original.write_bytes(data)
        write(self.game / UPDATE / BODY, b"newly added package")
        self.reject()

    def test_stale_output_and_source_links(self):
        body = self.files / BODY
        previous = body.read_bytes()
        body.write_bytes(b"X" * len(previous))
        self.reject()
        body.write_bytes(previous)
        linked = self.game / UPDATE / PART
        linked.unlink()
        os.link(body, linked)
        self.reject()

    def test_missing_or_mixed_content(self):
        for path in (self.root / "loose", self.root / "content/not-patch", self.files / "data/code.bin"):
            write(path, b"extra")
            self.reject()
            path.unlink()
        for name in (BODY, UI, "data(us_en)/param/packed", "resource(us_fr)", "patchlist"):
            path = self.files / name
            data = path.read_bytes()
            path.unlink()
            self.reject()
            path.write_bytes(data)
        write(self.files / "data/stage/unrelated/packed", b"contents")
        publish(self.root, self.game)
        self.reject()

    def test_unsupported_files_and_stale_index_with_new_receipt(self):
        for name in ("patchlist", "resource(us_fr)", "data(us_sp)/param/packed", BODY):
            path = self.files / name
            old = path.read_bytes()
            path.write_bytes(old[:-1])
            publish(self.root, self.game)
            self.reject()
            path.write_bytes(old)
        write(self.files / "patchlist", listing({PART, "data/original/packed"}))
        publish(self.root, self.game)
        self.reject()

    def test_missing_paired_body_with_rebuilt_receipt_and_patchlist(self):
        path = self.files / BODY
        path.unlink()
        path.parent.rmdir()
        names = pack.patchlist(self.files / "patchlist")
        write(self.files / "patchlist", listing(names - {BODY}))
        publish(self.root, self.game)
        with self.assertRaisesRegex(ValueError, "paired outfit"):
            pack.build(self.root, self.out, game=self.game)

    def test_wrong_table_with_matching_size_and_receipt(self):
        path = self.files / "data(us_sp)/param/packed"
        data = path.read_bytes()
        changed = zlib.compress(b"Different slots" * 90)
        self.assertEqual(len(changed), len(data) - 128)
        path.write_bytes(data[:128] + changed)
        publish(self.root, self.game)
        with self.assertRaisesRegex(ValueError, "tables differ"):
            pack.build(self.root, self.out, game=self.game)

    def test_source_changes_while_streaming(self):
        original = pack.copy_checked

        def change(item, *args):
            result = original(item, *args)
            if item[1] == "patch/" + BODY:
                write(self.game / UPDATE / PART, b"replaced")
            return result

        with patch.object(pack, "copy_checked", side_effect=change):
            self.reject()

    def test_no_archive_or_title_overwrite(self):
        archive = self.home / "test.wua"
        write(archive, b"test")
        for game in (None, archive, self.game / "0005000e10144f00_v304"):
            with self.assertRaises(ValueError):
                pack.build(self.root, self.out, game=game)
        original = self.game / UPDATE / PART
        data = original.read_bytes()
        with self.assertRaises(ValueError):
            pack.build(self.root, original, game=self.game)
        self.assertEqual(data, original.read_bytes())

    def test_offline_boot_and_cleanup(self):
        legacy = client.Profile(storage=self.home / "profiles")
        vanilla = client.Profile("vanilla", self.home / "profiles")
        for item in (self.home / "build/game" / ("headless" + client.EXT), self.home / "generated/image.bin"):
            write(item, b"unused synthetic placeholder")
        staged = []

        def start(command, **kwargs):
            self.assertEqual(command[command.index("--profile") + 1], "legacy")
            staged.append(command[command.index("--legacy-outfits") + 1])
            self.assertEqual(staged[-1].read_bytes()[:8], b"S4OUTF2\n")
            self.assertEqual(command[command.index("--saves") + 1], staged[-1].parent / "saves")

        # Only the full-title preflight and native process/log are substituted.
        with patch.dict("sys.modules", {"base_readiness": base_readiness}), \
                patch.object(base_readiness, "inspect", return_value={"route": "layout_candidate"}), \
                patch.object(client, "run", side_effect=start), patch.object(client, "check_outfit_trace") as checked:
            with self.assertRaises(client.Unavailable):
                vanilla.boot(self.game, self.home, outfits=self.root)
            self.assertIn("1 fighter", legacy.boot(self.game, self.home, outfits=self.root))
            self.assertFalse(staged[0].parent.exists())
            write(self.game / UPDATE / PART, b"changed")
            with self.assertRaises(client.Unavailable):
                legacy.boot(self.game, self.home, outfits=self.root)
            checked.assert_called_once()
            self.assertEqual(len(staged), 1)


if __name__ == "__main__":
    unittest.main()
