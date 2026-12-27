"""What tools/card_check.py says about the screens of a run, with made-up numbers. Run: python tests/driver/test_card_check.py
SPDX-License-Identifier: GPL-3.0-or-later"""
import contextlib
import io
from pathlib import Path
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import card_check


class Judge(unittest.TestCase):
    def judge(self, change=lambda frame: 700, last=3530, timed=False, samples=False, keep=lambda frame: True, requested=None, changed=lambda frame: 1):
        with tempfile.TemporaryDirectory() as folder:
            lines = [f"{f} {change(f)} {changed(f)}" for f in range(1, last) if keep(f)]
            (Path(folder) / "screens.txt").write_text("\n".join(["frame lit_per_1000 changed", *lines]) + "\n")
            said = io.StringIO()
            with contextlib.redirect_stdout(said):
                good = card_check.judge(Path(folder), timed, samples, last, requested)
            return good, said.getvalue()

    def test_a_good_run(self):
        good, said = self.judge()
        self.assertTrue(good)
        self.assertIn("PAUSED 3210-3399: 190 screens, 0 black", said)

    def test_the_two_paused_frames(self):
        for frame in (3230, 3520):
            good, said = self.judge(lambda f: 0 if f == frame else 700)
            self.assertFalse(good)
            self.assertIn(f"1 black at [{frame}]", said)

    def test_a_swap_without_a_picture_counts_as_black(self):
        self.assertFalse(self.judge(lambda f: -1 if f == 3300 else 700)[0])

    def test_black_loading_screens_are_fine(self):
        self.assertTrue(self.judge(lambda f: 0 if f < 1400 or 2800 < f < 2900 else 700)[0])

    def test_a_picture_that_stops_coming(self):
        good, said = self.judge(keep=lambda f: not 3250 <= f < 3350)
        self.assertFalse(good)
        self.assertIn("100 frames in a row without a new one", said)

    def test_the_whole_timed_match(self):
        self.assertTrue(self.judge(lambda f: 0 if 10640 < f < 10660 else 700, 12101, timed=True)[0])
        self.assertFalse(self.judge(lambda f: 0 if f == 9000 else 700, 12101, timed=True)[0])

    def test_samples_have_gaps(self):
        wanted = {f - k for f in (3230, 3520) for k in range(3)}
        self.assertTrue(self.judge(samples=True, requested=[3230, 3520], keep=lambda f: f in wanted)[0])

    def test_clipped_and_frozen(self):
        self.assertFalse(self.judge(keep=lambda f: False)[0])
        self.assertFalse(self.judge(keep=lambda f: f < 3500)[0])
        self.assertFalse(self.judge(keep=lambda f: f < 3420 or f > 3459)[0])
        self.assertFalse(self.judge(keep=lambda f: f < 9999, timed=True, last=12101)[0])
        self.assertFalse(self.judge(changed=lambda f: int(f == 2940))[0])
        self.assertTrue(self.judge(changed=lambda f: int(f < 3200 or 3420 <= f <= 3459))[0])
        self.assertFalse(self.judge(samples=True, requested=[3230,3520], keep=lambda f: f == 3230)[0])
        self.assertFalse(self.judge(samples=True, requested=[1500])[0])

    def test_bad_screen_records(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "screens.txt"
            for rows in ("", "3230 700 1\n3230 700 1", "3230 1001 1", "3230 999 2", "3230 7"):
                path.write_text("frame lit_per_1000 changed\n" + rows)
                self.assertFalse(card_check.judge(path.parent, False, True, 3530, [3230]))

    def test_nothing_known(self):
        with tempfile.TemporaryDirectory() as folder, contextlib.redirect_stdout(io.StringIO()):
            self.assertFalse(card_check.judge(Path(folder), False, False))


class Evidence(unittest.TestCase):
    def test_reference_identity(self):
        with tempfile.TemporaryDirectory() as name, contextlib.redirect_stdout(io.StringIO()):
            current, before = Path(name) / "now", Path(name) / "before"
            identity = ["s4 frame log 1", "revision r1", "build O0", "platform test",
                        "start_memory " + "B"*16, "script " + "D"*16, "start_time 0", "from 0",
                        "frames 2", "system_functions_missing 0", "frame pictures memory threads drawn heard"]
            rows = [f"{i} 0" + (" " + "A"*16)*4 for i in range(2)]
            lines = identity + rows + ["complete"]
            current.write_text("\n".join(lines))
            before.write_text("\n".join(lines).replace("build O0", "build O3"))
            self.assertTrue(card_check.compare_runs(current, before, 2))
            for changed in (lines[:-1], lines[:-2] + ["complete"], lines[:-2] + [rows[0], "complete"],
                            lines[:-2] + [rows[1][:-1]+"C", "complete"]):
                before.write_text("\n".join(changed))
                self.assertFalse(card_check.compare_runs(current, before, 2))
            for i in (3, 4, 5, 6, 7, 8, 9):
                changed = lines.copy()
                changed[i] = changed[i][:-1] + "1"
                before.write_text("\n".join(changed))
                self.assertFalse(card_check.compare_runs(current, before, 2))

    @mock.patch.object(card_check.subprocess, "run")
    def test_fast_cache(self, run):
        with tempfile.TemporaryDirectory() as name:
            parent = Path(name).resolve()
            source, fast = parent / "original/build/game", parent / "fast"
            dest = fast / "build/game"
            gen = parent / "original/generated"
            gen.mkdir(parents=True)
            (gen / "image.bin").touch()
            cfg = dict(CMAKE_BUILD_TYPE="Release", CMAKE_GENERATOR="Ninja", CMAKE_HOME_DIRECTORY=str(card_check.ROOT),
                       CMAKE_C_COMPILER="clang", CMAKE_CXX_COMPILER="clang++", CMAKE_MAKE_PROGRAM="ninja",
                       S4_SOURCE_SLOTS="ON", S4_BOOT_BUILD="ON", S4_CHECK_RETURNS="ON",
                       S4_GENERATED=str(gen), S4_REVISION="r1")
            for kind in ("C", "CXX", "EXE_LINKER"):
                cfg[f"CMAKE_{kind}_FLAGS"] = ""
                cfg[f"CMAKE_{kind}_FLAGS_RELEASE"] = "-O3"

            def write(folder, settings):
                folder.mkdir(exist_ok=True, parents=True)
                (folder / "build.ninja").touch()
                (folder / "CMakeCache.txt").write_text("".join(
                    f"{k}:STRING={v}\n" for k,v in dict(settings, CMAKE_CACHEFILE_DIR=str(folder)).items()))

            write(source, cfg)
            expected = dict(cfg, S4_BOOT_BUILD="OFF", S4_CHECK_RETURNS="OFF")
            write(dest, expected)
            self.assertEqual(card_check.optimized(source, fast), dest)
            for key in expected:
                with self.subTest(key):
                    write(dest, dict(expected, **{key: "different"}))
                    with self.assertRaises(SystemExit):
                        card_check.optimized(source, fast)
            (dest / "CMakeCache.txt").unlink()
            with self.assertRaises(SystemExit):
                card_check.optimized(source, fast)
            run.assert_not_called()

            def configure(command, **kwargs):
                self.assertIn("-DS4_CHECK_RETURNS=OFF", command)
                self.assertIn("-DS4_BOOT_BUILD=OFF", command)
                write(Path(command[command.index("-B")+1]), expected)
            run.side_effect = configure
            fresh = parent / "fresh"
            self.assertEqual(card_check.optimized(source, fresh), fresh / "build/game")
            run.assert_called_once()


if __name__ == "__main__":
    unittest.main()
