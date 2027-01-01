"""Check the optional neutral aerial build using artificial call sites."""
# SPDX-License-Identifier: GPL-3.0-or-later
from hashlib import sha256
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from sourceport import prepare_landing as overlay


def function(entry, statements):
    return ("void f_" + entry + "(ppc::Context& __restrict c, uint8_t* __restrict m) {\n  " +
            "\n  ".join(statements) + "\n}\n").encode()


def call(target):
    return f"c.lr = 0x{target}u; ppc::call(c, m, c.ctr & ~3u); ppc::returned(c, 0x{target}u);"


class Trial(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.src = Path(temp.name) / "input"
        self.out = Path(temp.name) / "output"
        self.src.mkdir()
        self.calls, self.commit = self.src / "code_0002.cpp", self.src / "code_0524.cpp"
        self.calls.write_bytes(function("0200E898", [call("200EED8"), call("200EBD0")]) +
                               function("0200F470", [call("200F508")]))
        self.commit.write_bytes(function("02E882AC", ["ppc::st16(c, m, (c.r[31] + 160u), c.r[3]);"]))
        pins = {p.name: sha256(p.read_bytes()).hexdigest() for p in (self.calls, self.commit)}
        self.pins = patch.dict(overlay.PINS, pins, clear=True)
        self.pins.start()
        self.addCleanup(self.pins.stop)

    def test_only_scoped_sites_in_separate_output(self):
        original = self.calls.read_bytes(), self.commit.read_bytes()
        for _ in range(2):
            overlay.prepare(self.src, self.out)
            self.assertEqual(original, (self.calls.read_bytes(), self.commit.read_bytes()))
            calls = (self.out / self.calls.name).read_text()
            for selector in ("2100000d", "11000002"):
                self.assertEqual(1, calls.count(f"key==0x{selector}u"))
            self.assertIn("if (key>=0x300001cu && key<=0x3000020u) "
                          "driver::neutral::adjust(c.r[30], key, c.f[1].ps0);", calls)
            self.assertIn("const unsigned key=c.r[4]; " + call("200F508"), calls)
            self.assertEqual(2, calls.count("driver::neutral::query("))
            self.assertEqual(1, calls.count("driver::neutral::adjust("))
            self.assertLess(calls.index(call("200F508")), calls.index("driver::neutral::adjust("))
            commit = (self.out / self.commit.name).read_text()
            self.assertLess(commit.index("ppc::st16("), commit.index("driver::neutral::commit("))

    def test_no_in_place_outputs(self):
        with self.assertRaises(ValueError):
            overlay.prepare(self.src, self.src / ".." / "input")

    def test_mismatch_in_second_unit_does_not_publish_first(self):
        self.commit.write_bytes(self.commit.read_bytes() + b"// stale")
        with self.assertRaises(ValueError):
            overlay.prepare(self.src, self.out)
        self.assertFalse(self.out.exists())

    def test_missing_or_ambiguous_call(self):
        for count in (0, 2):
            self.calls.write_bytes(function("0200E898", [call("200EED8")] * count + [call("200EBD0")]))
            overlay.PINS[self.calls.name] = sha256(self.calls.read_bytes()).hexdigest()
            with self.assertRaisesRegex(ValueError, "unexpected code"):
                overlay.prepare(self.src, self.out)
            self.assertFalse(self.out.exists())


if __name__ == "__main__":
    unittest.main()
