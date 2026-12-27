"""Synthetic offline checks. Run python -B tests/test_pc_benchmark_preflight.py."""
import contextlib
import hashlib
import io
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parent))
from test_base_readiness import PROGRAM, title  # noqa: E402
import pc_benchmark_preflight as pc  # noqa: E402


class Preflight(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name) / "private-benchmark-data"
        self.base = title(self.root / "game", "base", 16)
        self.update = title(self.root / "patch", "update", 304)
        for relative in pc.layout.STARTUP_MEDIA:
            media = self.base / relative
            media.parent.mkdir(exist_ok=True, parents=True)
            media.write_bytes(b"fixture")
        known = patch.object(pc.layout.check_smash4_dump, "KNOWN", hashlib.sha1(PROGRAM).hexdigest())
        known.start()
        self.addCleanup(known.stop)

    def invoke(self, *args, titles=True):
        inputs = ["--base", str(self.base), "--update", str(self.update)] if titles else []
        text = io.StringIO()
        with contextlib.redirect_stdout(text):
            status = pc.main(inputs + [str(a) for a in args])
        self.assertNotIn(self.root.name, text.getvalue())
        data = json.loads(text.getvalue())
        self.assertFalse(data["content_integrity_verified"])
        self.assertFalse(data["release_approved"])
        self.assertEqual(data["benchmark"], "not_run")
        return status, data

    def test_missing_partial_and_candidate(self):
        self.assertEqual(self.invoke(titles=False)[0], 1)
        rc, partial = self.invoke("--update", self.update, titles=False)
        self.assertEqual((rc, partial["layout"]), (1, "incomplete"))
        self.assertTrue(partial["update"]["rpx_matches_target"])
        rc, report = self.invoke()
        self.assertEqual((rc, report["layout"]), (0, "candidate"))
        self.assertTrue(all(p["status"] == "not_supplied" for p in report["packages"].values()))

    def test_bad_identity_metadata_and_version(self):
        for root, kind in ((self.base, "base"), (self.update, "update")):
            xml = root / "code/app.xml"
            original = xml.read_text()
            for change in (original.replace("10144f00", "10145000"),
                           original.replace("</app>", "<title_id>0005000010144f00</title_id></app>"),
                           original.replace(">0130<" if kind == "update" else ">0010<", ">012f<"),
                           "<!DOCTYPE app>" + original, "<app/>"):
                xml.write_text(change)
                self.assertEqual(self.invoke()[0], 1)
            xml.write_text(original)
        (self.update / "code/cross_f.rpx").write_bytes(b"different program")
        self.assertFalse(self.invoke()[1]["update"]["rpx_matches_target"])
        self.assertEqual(self.invoke()[0], 1)

    def test_tree_and_media(self):
        relative = pc.layout.STARTUP_MEDIA[0]
        (self.base / relative).write_bytes(b"")
        rc, result = self.invoke()
        self.assertEqual((rc, result["missing_startup_media"]), (1, [relative]))
        media = self.update / relative
        media.parent.mkdir(parents=True)
        media.write_bytes(b"overlay")
        self.assertEqual(self.invoke()[0], 0)
        (self.base / "content/dt00").write_bytes(b"")
        self.assertEqual(self.invoke()[0], 1)
        (self.base / "content/dt00").write_bytes(b"fixture")
        (self.update / "content/patch/patchlist").write_bytes(b"")
        self.assertEqual(self.invoke()[0], 1)

    def test_pins_and_untrusted_files(self):
        file = self.root / "binary"
        file.write_bytes(b"synthetic")
        sha = hashlib.sha256(b"synthetic").hexdigest()
        args = ["--smash4pc-zip", file, "--fourglory-installer", file, "--cemu", file]
        rc, result = self.invoke(*args)
        self.assertEqual(rc, 1)
        packages = result["packages"]
        self.assertEqual(packages["cemu"], {"status": "unverified_file", "sha256": sha})
        self.assertEqual(packages["smash4pc_v0.1.2_zip"]["status"], "different_file")
        self.assertEqual(packages["fourglory_0.3.17_installer"]["status"], "different_file")
        with patch.object(pc, "SMASH4PC", sha), patch.object(pc, "FOURGLORY", sha):
            rc, result = self.invoke(*args)
            self.assertEqual(rc, 0)
            self.assertEqual(result["packages"]["smash4pc_v0.1.2_zip"]["status"], "matches_pin")
            self.assertEqual(self.invoke(*args, titles=False)[0], 1)
        for rejected in (self.root, self.root / "missing", self.root / ".." / "binary"):
            self.assertEqual(self.invoke("--cemu", rejected)[0], 1)
        file.write_bytes(b"")
        self.assertEqual(self.invoke("--cemu", file)[0], 1)


if __name__ == "__main__":
    unittest.main()
