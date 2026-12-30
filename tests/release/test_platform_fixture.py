"""Synthetic regression tests for the desktop input-response comparison."""
# SPDX-License-Identifier: GPL-3.0-or-later
from pathlib import Path
import tempfile
import unittest

import platform_fixture as fixture
from platform_fixture import audit

REV = "d" * 40
BUILD = "clang 20.1.2 config=Release -O3 -ffp-contract=off -fno-strict-aliasing -march=x86-64-v3 -DS4_CHECK_RETURNS"


def trace(target, case, *, missing=0, start=1, first=13, frozen="", reverse=False):
    script = fixture.SCRIPT_IDS[case]
    if reverse:
        script = next(value for value in fixture.SCRIPT_IDS.values() if value != script)
    lines = ["s4 frame log 1", f"revision {REV}", f"build {BUILD}",
             f"platform {audit.LABELS[target]}", f"start_memory {start:016X}", f"script {script}",
             "start_time 0", "from 0", "frames 300", f"system_functions_missing {missing}",
             "frame pictures memory threads drawn heard"]
    for i in range(300):
        values = [i + int(case == "exchange" and name != frozen and i >= first + (name == "heard"))
                  for name in ("memory", "threads", "drawn", "heard")]
        lines.append(f"{i} {i+1} " + " ".join(f"{v:016X}" for v in values))
    return "\n".join(lines) + "\ncomplete\n"


class Response(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.write()

    def write(self, target="linux-x64", case="exchange", **options):
        folder = self.root / "traces" / target
        folder.mkdir(parents=True, exist_ok=True)
        for name in fixture.CASES:
            text = trace(target, name, **(options if name == case else {}))
            for i in (0, 1):
                (folder / f"{name}-{i}.txt").write_text(text, encoding="ascii")

    def test_delayed_audio_and_cross_platform(self):
        self.write("windows-x64")
        result = fixture.compare(self.root, REV)
        self.assertFalse(result["release_authorized"])
        self.assertEqual(result["scope"], "synthetic")
        self.assertEqual(result["paired_frames"], 1200)
        self.assertEqual(result["reference_comparisons"], 600)
        for target in ("windows-x64", "linux-x64"):
            response = result["response"][target]
            self.assertEqual(response["drawn"], {"first": 13, "changed": 287})
            self.assertEqual(response["heard"], {"first": 14, "changed": 286})

    def test_frozen_channel_even_when_repeats_match(self):
        for channel in ("memory", "threads", "drawn", "heard"):
            with self.subTest(channel=channel), self.assertRaisesRegex(ValueError, channel):
                self.write(frozen=channel)
                fixture.compare(self.root, REV)

    def test_changed_before_input(self):
        for options in (dict(first=12), dict(start=2)):
            with self.subTest(options=options), self.assertRaisesRegex(ValueError, "before first input"):
                self.write(**options)
                fixture.compare(self.root, REV)

    def test_incomplete_host(self):
        for case in fixture.CASES:
            with self.subTest(case=case), self.assertRaisesRegex(ValueError, "incomplete host"):
                self.write(case=case, missing=1)
                fixture.compare(self.root, REV)

    def test_swapped_scripts(self):
        for i in (0, 1):
            for case in fixture.CASES:
                path = self.root / "traces/linux-x64" / f"{case}-{i}.txt"
                path.write_text(trace("linux-x64", case, reverse=True), encoding="ascii")
        with self.assertRaisesRegex(ValueError, "fixture inputs"):
            fixture.compare(self.root, REV)

    def test_wrong_revision_or_second_attempt(self):
        with self.assertRaises(audit.Invalid):
            fixture.compare(self.root, "e" * 40)
        path = self.root / "traces/linux-x64/exchange-1.txt"
        path.write_text(trace("linux-x64", "exchange", first=16), encoding="ascii")
        with self.assertRaises(audit.Invalid):
            fixture.compare(self.root, REV)

    def test_platform_disagreement(self):
        self.write("windows-x64", first=14)
        with self.assertRaises(audit.Invalid):
            fixture.compare(self.root, REV)


if __name__ == "__main__":
    unittest.main()
