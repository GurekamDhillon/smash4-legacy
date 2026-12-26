# SPDX-License-Identifier: GPL-3.0-or-later
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from compare_source import DIAGNOSTIC, compare

LOG = """s4 frame log 1
revision abc123
build clang source-slots generated-code-O0
platform windows x86-64
start_memory 123
script abc
start_time 0
from 0
frames 2
system_functions_missing 0
frame pictures memory threads drawn heard
0 0 0000000000000000 1234567812345678 1234567812345678 0000000000000000
1 1 1111111111111111 0000000000000000 0000000000000000 0000000000000000
complete
"""


class Compare(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.a = Path(temp.name) / "standard"
        self.b = Path(temp.name) / "hybrid"
        self.a.write_text(LOG.replace(" source-slots", ""))
        self.b.write_text(LOG)

    def test_complete_and_partial(self):
        self.assertEqual(compare(self.a, self.b), (2, False))
        for p in (self.a, self.b):
            p.write_text(DIAGNOSTIC + "\n" + p.read_text())
        self.assertEqual(compare(self.a, self.b), (2, True))

    def test_negative_controls(self):
        for before, after, why in [
            ("1111111111111111", "1111111111111112", "frame 1 in memory"),
            ("1 1 ", "1 2 ", "frame 1 in pictures"),
            ("source-slots", "other", "standard trace"),
            ("abc123", "changed", "revision"),
            ("script abc", "script zzz", "script"),
            ("complete", "oops", "incomplete run"),
            ("s4 frame", DIAGNOSTIC + "\ns4 frame", "title completeness"),
            ("from 0", "from 1", "frame zero"),
        ]:
            with self.subTest(reason=why), self.assertRaisesRegex(ValueError, why):
                self.b.write_text(LOG.replace(before, after))
                compare(self.a, self.b)


if __name__ == "__main__":
    unittest.main()
