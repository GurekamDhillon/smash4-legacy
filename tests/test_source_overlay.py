"""Private-source build guards, exercised with a text-only fake input."""
# SPDX-License-Identifier: GPL-3.0-or-later
import hashlib
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from sourceport import prepare


class OverlayTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.cache = self.root / "cache"
        self.out = self.root / "out"
        self.cache.mkdir()
        self.names = list(prepare.OPS)
        self.functions = [
            "void f_%s(ppc::Context& __restrict c, uint8_t* __restrict m) {\n  fake();\n}" % address
            for address in self.names
        ]
        self.body = "\n".join(self.functions)
        self.other = "void f_AAAAAAAA(ppc::Context& __restrict c, uint8_t* __restrict m) {\n  other();\n}"
        self.program = self.cache / prepare.UNIT
        self.program.write_bytes((self.body + "\n" + self.other).replace("\n", "\r\n").encode())
        self.report = self.cache / "report.json"
        self.report.write_text(json.dumps({"sha1": prepare.IMAGE}))
        mock = patch.object(prepare, "CONTROL", hashlib.sha256(self.body.encode()).hexdigest())
        mock.start()
        self.addCleanup(mock.stop)

    def test_cache_untouched_and_complete_pairs(self):
        before = self.program.read_bytes()
        for _ in range(2):
            prepare.prepare(self.cache, self.out)
        self.assertEqual(before, self.program.read_bytes())
        linked = (self.out / prepare.UNIT).read_text()
        compare = (self.out / "compare.cpp").read_text()
        self.assertNotIn("fake();", linked)
        self.assertIn(self.other, linked)
        self.assertNotIn(self.other, compare)
        self.assertIn(self.body, compare)
        for address, op in prepare.OPS.items():
            self.assertEqual(linked.count(f"slot<sourceport::Op::{op}>"), 1)
            self.assertEqual(compare.count(f"baseline::f_{address}, port::f_{address}"), 1)

    def test_reject_stale_image_and_invalid_targets(self):
        for out in (self.cache, self.cache / "nested"):
            with self.assertRaisesRegex(ValueError, "outside"):
                prepare.prepare(self.cache, out)
        self.report.write_text('{"sha1":"other"}')
        with self.assertRaisesRegex(ValueError, "checked US"):
            prepare.prepare(self.cache, self.out)
        self.assertFalse(self.out.exists())

    def test_reject_stale_or_ambiguous_controls(self):
        for text, reason in [(self.body.replace("fake", "bad", 1), "changed"),
                             (self.body + "\n" + self.functions[0], "duplicate"),
                             ("\n".join(self.functions[1:]), "missing")]:
            with self.subTest(reason=reason), self.assertRaisesRegex(ValueError, reason):
                prepare.overlay(text)


if __name__ == "__main__":
    unittest.main()
