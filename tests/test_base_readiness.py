"""Synthetic extracted titles only. Run python tests/test_base_readiness.py."""
import contextlib
import hashlib
import io
import json
from pathlib import Path
import stat
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import base_readiness as preflight  # noqa: E402


PROGRAM = b"synthetic test program"


def title(path, kind, version, identity=None):
    code = path / "code"
    code.mkdir(parents=True)
    identity = identity or preflight.TITLE_IDS[kind].lower()
    (code / "app.xml").write_text(
        f'<app><title_id type="hexBinary">{identity}</title_id>'
        f'<title_version type="hexBinary">{version:04x}</title_version></app>',
        encoding="utf-8")
    for name in preflight.EXPECTED[kind]:
        if name.endswith("/"):
            (path / name).mkdir(exist_ok=True, parents=True)
        else:
            (path / name).write_bytes(PROGRAM if name.endswith(".rpx") else b"synthetic")
    return path


class PreflightTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        root = Path(temp.name)
        self.dump = root / "private-user-folder"
        self.update = title(self.dump / "title-a", "update", 304)
        self.loose = root / "archives"
        self.loose.mkdir()
        for name in preflight.ARCHIVES:
            (self.loose / name).write_bytes(b"synthetic archive")
        expected = patch.object(preflight.check_smash4_dump, "KNOWN", hashlib.sha1(PROGRAM).hexdigest())
        expected.start()
        self.addCleanup(expected.stop)

    def run_cli(self):
        output = io.StringIO()
        with contextlib.redirect_stdout(output):
            result = preflight.main(["--game", str(self.dump), "--probe-base-files", str(self.loose)])
        text = output.getvalue()
        for forbidden in ("private-user-folder", "title-a", str(self.loose), PROGRAM.decode()):
            self.assertNotIn(forbidden, text)
        report = json.loads(text)
        self.assertFalse(report["complete_content_verified"])
        return result, report

    def test_explain_distinguishes_update_dlc_and_archives_from_base(self):
        title(self.dump / "title-b", "dlc", 96)
        output = io.StringIO()
        with contextlib.redirect_stdout(output):
            result = preflight.main(["--game", str(self.dump), "--probe-base-files", str(self.loose),
                                     "--explain"])
        message = output.getvalue()
        self.assertEqual(result, 1)
        for expected in ("0005000010144F00", "update v304", "DLC v96", "four loose archives",
                         "code/app.xml", "movie/", "sound/", "common parent"):
            self.assertIn(expected, message)
        for private in ("private-user-folder", "title-a", "title-b", str(self.loose)):
            self.assertNotIn(private, message)

    def test_explain_names_partial_tree_and_duplicate_without_suggesting_another_copy(self):
        base = title(self.dump / "title-b", "base", 16)
        (base / "content/movie").rmdir()
        message = preflight.guidance(preflight.inspect(self.dump))
        self.assertIn("Missing or invalid in base folder: content/movie/", message)
        self.assertNotIn("Restore the complete", message)
        title(self.dump / "title-c", "base", 16)
        message = preflight.guidance(preflight.inspect(self.dump))
        self.assertIn("Multiple base titles", message)
        self.assertNotIn("Restore the complete", message)

    def test_embedded_resource_is_base_only_and_never_overrides_invalid_loose_entry(self):
        base = title(self.dump / "base", "base", 16)
        loose = base / "content/resource"
        loose.unlink()
        table = base / "content/ls"
        data = base / "content/dt01"
        row = struct.pack("<IIIHxx", zlib.crc32(b"resource", 0xffffffff), 7, 129, 1)
        header = b"of\x02\0" + struct.pack("<I", 1)
        data.write_bytes(b"paddingRF" + bytes(127))
        table.write_bytes(header + row)
        self.assertEqual(preflight.inspect(self.dump)["route"], "layout_candidate")
        loose.touch()
        self.assertIn("content/resource", preflight.missing_entries(base, "base"))
        loose.unlink()
        for bad in (header + row[:-1], header + row + b"x", b"no" + header[2:] + row,
                    header[:4] + struct.pack("<I", 2) + row * 2,
                    header + row[:12] + bytes([2, 0, 0, 0])):
            table.write_bytes(bad)
            self.assertIn("content/resource", preflight.missing_entries(base, "base"))
        table.write_bytes(header + row)
        for bad in (b"paddingRF" + bytes(126), b"paddingXX" + bytes(127)):
            data.write_bytes(bad)
            self.assertIn("content/resource", preflight.missing_entries(base, "base"))

    def test_probe_is_never_a_complete_title(self):
        title(self.dump / "title-b", "dlc", 96)
        result, report = self.run_cli()
        self.assertEqual(result, 1)
        self.assertEqual(report["route"], "partial_probe_only")
        self.assertEqual(report["titles"]["dlc"]["version"], 96)
        self.assertEqual(report["titles"]["update"]["version"], 304)
        self.assertTrue(report["titles"]["update"]["rpx_matches_target"])
        self.assertEqual(report["loose_archives"]["present"], 4)
        self.assertIn("code/app.xml", report["titles"]["base"]["missing_or_invalid"])
        self.assertIn("content/movie/", report["titles"]["base"]["missing_or_invalid"])
        self.assertEqual(preflight.inspect(self.update, self.loose)["route"], "partial_probe_only")
        self.assertEqual(preflight.inspect(self.update)["route"], "blocked")

    def test_recovery_separates_the_loose_files_from_the_missing_files(self):
        _, report = self.run_cli()
        recovery = report["base_recovery"]
        self.assertEqual(recovery["loose_copies_available"],
                         ["content/" + name for name in preflight.ARCHIVES])
        self.assertEqual(recovery["still_missing_from_base_inputs"], [
            "code/app.xml", "code/cross_f.rpx", "content/movie/", "content/sound/"])
        self.assertTrue(recovery["update_supplies_executable"])
        self.assertFalse(recovery["recognized_base"])
        self.assertEqual(set(recovery["observed_media_paths"].values()), {"missing"})
        (self.loose / "ls").unlink()
        _, report = self.run_cli()
        self.assertIn("content/ls", report["base_recovery"]["still_missing_from_base_inputs"])

    def test_media_probes_are_exact_and_follow_the_overlay(self):
        base = title(self.dump / "base", "base", 0)
        movie, menu, other = preflight.STARTUP_MEDIA
        for root, path in [(base, movie), (self.update, movie), (base, menu)]:
            (root / path).parent.mkdir(exist_ok=True, parents=True)
            (root / path).write_bytes(b"synthetic")
        (base / other).write_bytes(b"")
        _, report = self.run_cli()
        self.assertEqual(report["base_recovery"]["observed_media_paths"],
                         {movie: "update", menu: "base", other: "missing"})
        self.assertEqual(report["base_recovery"]["still_missing_from_base_inputs"], [])
        self.assertEqual(report["base_recovery"]["loose_copies_available"], [])
        self.assertFalse(report["complete_content_verified"])

    def test_candidate_without_dlc_or_loose_archives(self):
        base = title(self.dump / "base", "base", 16)
        result, report = self.run_cli()
        self.assertEqual(result, 0)
        self.assertEqual(report["route"], "layout_candidate")
        self.assertEqual(preflight.inspect(self.dump)["route"], "layout_candidate")
        # Neither an update directory nor loose archives can stand in for the base.
        (self.update / "content/movie").mkdir()
        (base / "content/movie").rmdir()
        (base / "content/dt00").write_bytes(b"")
        result, report = self.run_cli()
        self.assertEqual(result, 1)
        self.assertEqual(report["route"], "blocked")
        self.assertEqual(report["titles"]["base"]["missing_or_invalid"], ["content/dt00", "content/movie/"])

    def test_bad_update_archive_blocks_loose_and_base_fallback(self):
        entry = self.update / "content/dt00"
        entry.write_bytes(b"")
        _, report = self.run_cli()
        self.assertEqual(report["route"], "blocked")
        self.assertIn("Invalid update entry masks content/dt00", report["issues"])
        title(self.dump / "base", "base", 16)
        self.assertEqual(preflight.inspect(self.dump)["route"], "blocked")
        entry.write_bytes(b"synthetic")
        self.assertEqual(preflight.inspect(self.dump)["route"], "layout_candidate")
        entry.unlink()
        entry.mkdir()
        self.assertEqual(preflight.inspect(self.dump)["route"], "blocked")

    def test_invalid_update_media_does_not_expose_hidden_base_file(self):
        base = title(self.dump / "base", "base", 16)
        movie, menu, other = preflight.STARTUP_MEDIA
        for path in (movie, menu, other):
            (base / path).parent.mkdir(parents=True, exist_ok=True)
            (base / path).write_bytes(b"synthetic")
        (self.update / "content/movie").write_bytes(b"file instead of directory")
        (self.update / menu).parent.mkdir(parents=True)
        (self.update / menu).write_bytes(b"")
        report = preflight.inspect(self.dump)
        result = report["base_recovery"]["observed_media_paths"]
        self.assertEqual(result, {movie: "missing", menu: "missing", other: "base"})
        self.assertEqual(report["route"], "blocked")
        self.assertEqual(report["issues"], ["Invalid update entry masks " + path for path in (movie, menu)])
        self.assertNotIn("Restore the complete original", preflight.guidance(report))
        # A restored update file wins. No update entry allows the base copy.
        (self.update / "content/movie").unlink()
        (self.update / menu).write_bytes(b"repaired")
        repaired = preflight.inspect(self.dump)
        self.assertEqual(repaired["route"], "layout_candidate")
        self.assertEqual(repaired["base_recovery"]["observed_media_paths"],
                         {movie: "base", menu: "update", other: "base"})

    def test_no_content_or_media_payload_reads(self):
        base = title(self.dump / "base", "base", 16)
        (base / "content/movie/unused.bin").write_bytes(b"never read")
        read_paths = []
        original = Path.open

        def audit(path, *args, **kwargs):
            read_paths.append(path)
            return original(path, *args, **kwargs)

        with patch.object(Path, "open", audit):
            self.assertEqual(preflight.inspect(self.dump, self.loose)["route"], "layout_candidate")
        self.assertCountEqual(read_paths, [base / "code/app.xml", self.update / "code/app.xml",
                                           self.update / "code/cross_f.rpx"])

    def test_wrong_region_display_name_and_deeper_paths(self):
        title(self.dump / preflight.TITLE_IDS["base"], "base", 16, "0005000012345678")
        title(self.dump / "nested" / "deeper", "base", 16)
        _, report = self.run_cli()
        self.assertEqual(report["route"], "blocked")
        self.assertEqual(report["titles"]["base"]["matching_titles"], 0)
        self.assertEqual(preflight.inspect(self.dump / "not-found")["route"], "blocked")
        self.assertEqual(preflight.inspect(self.loose / "dt00")["route"], "blocked")

    def test_multiple_titles_are_ambiguous(self):
        title(self.dump / "base", "base", 16)
        title(self.dump / "other", "update", 304)
        _, report = self.run_cli()
        self.assertEqual(report["route"], "blocked")
        self.assertIn("Multiple update titles in the same directory", report["issues"])
        self.assertFalse(report["titles"]["update"]["rpx_matches_target"])

    def test_missing_or_invalid_loose_file(self):
        (self.loose / "dt00").write_bytes(b"")
        (self.loose / "ls").unlink()
        (self.loose / "resource").unlink()
        (self.loose / "resource").mkdir()
        result, report = self.run_cli()
        self.assertEqual(result, 1)
        self.assertEqual(report["route"], "blocked")
        self.assertEqual(report["loose_archives"]["missing_or_invalid"], ["dt00", "ls", "resource"])

    def test_update_identity_version_digest_and_patch(self):
        app = self.update / "code/app.xml"
        xml = app.read_text()
        for malformed in (
            xml.replace("0130", "0304"), xml.replace("0130", "zzz"), xml.replace("0130", "012f"),
            xml.replace("</app>", "<title_id>0005000e10144f00</title_id></app>"),
            xml.replace("0005000e10144f00", "0005000e12345678"), "<app>",
            "<!DOCTYPE app>" + xml, xml + " " * 65536,
        ):
            with self.subTest(data=malformed[:45]):
                app.write_text(malformed)
                self.assertEqual(preflight.inspect(self.dump, self.loose)["route"], "blocked")
        app.write_text(xml)
        exe = self.update / "code/cross_f.rpx"
        exe.write_bytes(b"wrong")
        self.assertEqual(preflight.inspect(self.dump, self.loose)["route"], "blocked")
        exe.write_bytes(PROGRAM)
        (self.update / "content/patch/resource").unlink()
        _, report = self.run_cli()
        self.assertEqual(report["route"], "blocked")
        self.assertEqual(report["titles"]["update"]["missing_or_invalid"], ["content/patch/resource"])

    def test_links_and_oversize_files_rejected_without_opening(self):
        # Mock the metadata so no symlink privilege or huge file is needed.
        class Info:
            st_file_attributes = 0
            st_mode = stat.S_IFREG
            st_size = 2**32

        with patch.object(Path, "lstat", return_value=Info):
            self.assertFalse(preflight._plain(self.dump, False))
            Info.st_size = 8
            Info.st_file_attributes = stat.FILE_ATTRIBUTE_REPARSE_POINT
            self.assertFalse(preflight._plain(self.dump, False))
            Info.st_file_attributes = 0
            Info.st_mode = stat.S_IFLNK
            self.assertFalse(preflight._plain(self.dump, True))


if __name__ == "__main__":
    unittest.main()
