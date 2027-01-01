r"""Exercise the Legacy boot adapter across four isolated offline processes.

Only this test uses synthetic content. For a private full-title comparison,
build headless with a known S4_REVISION. Use fresh private directories and logs.

  headless --image IMAGE --game GAME --profile legacy --frames 3300 --check-restore 15 \
      --script INPUT --legacy-record replays --log capture.txt
  headless --image IMAGE --game GAME --profile legacy --frames 3300 --check-restore 15 \
      --script INPUT --legacy-record replays --legacy-save-mode previous --log previous.txt

Create empty replays/.writing-0 through .writing-63 directories in the fixture
to make publication fail. Never occupy slots in a player's actual folder.

  headless --image IMAGE --game GAME --profile legacy --frames 3300 --check-restore 15 \
      --script INPUT --legacy-record replays --legacy-retry recovered --log retry.txt
  headless --image IMAGE --game GAME --profile legacy --frames 3300 --check-restore 15 \
      --legacy-replay recovered/replay-000001 --log playback.txt

Require successful exits, byte-identical complete frame logs and zero different
restores. Check stderr for auto (default), previous (explicit), previous
(persisted), recovery, then 'Legacy playback matched'. Apply the same optional
rules each run. The three replay files must be byte-identical. Never publish them.
"""
# SPDX-License-Identifier: GPL-3.0-or-later
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]


class TitleReplay(unittest.TestCase):
    def test_movement_files(self):
        compiler = (os.environ.get("CXX") or shutil.which("clang++")
                    or (os.name == "nt" and shutil.which(r"C:\Program Files\LLVM\bin\clang++.exe")))
        if not compiler:
            self.skipTest("set CXX to a C++20 compiler for the movement file test")
        with tempfile.TemporaryDirectory() as folder:
            work = Path(folder)
            exe = work / ("movement.exe" if os.name == "nt" else "movement")
            opts = dict(cwd=work, env=dict(os.environ, TEMP=folder, TMP=folder, TMPDIR=folder),
                        check=True, stdin=subprocess.DEVNULL, timeout=90,
                        creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
            subprocess.run([compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror",
                            ROOT / "tests/host/movement_files.cpp", "-o", exe], **opts)
            subprocess.run([exe], **opts)

    def test_restart(self):
        compiler = (os.environ.get("CXX") or shutil.which("clang++")
                    or (os.name == "nt" and shutil.which(r"C:\Program Files\LLVM\bin\clang++.exe")))
        if not compiler:
            self.skipTest("set CXX to a C++20 compiler for the replay adapter test")
        with tempfile.TemporaryDirectory() as folder:
            work = Path(folder)
            exe = work / ("test.exe" if os.name == "nt" else "test")
            env = dict(os.environ, TEMP=folder, TMP=folder, TMPDIR=folder)
            opts = dict(cwd=work, env=env, check=True, stdin=subprocess.DEVNULL,
                        creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
            subprocess.run([compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror",
                            "-I", ROOT / "runtime/ppc", ROOT / "tests/host/title_replay.cpp",
                            ROOT / "runtime/driver/script.cpp", "-o", exe],
                           timeout=90, **opts)
            script = work / "input.txt"
            script.write_text("s4 input script 1\n"
                              "0 1 gamepad a -87 0 0 0 0 0\n"
                              "0 2 gamecube none 0 0 0 0 0 0\n"
                              "21 1 gamepad none 0 0 0 0 0 0\n"
                              "97 2 gamecube zr 0 0 0 91 76 0\n", encoding="ascii")
            subprocess.run([exe, "record"], timeout=30, **opts)
            primary = work / "replays"
            first = (primary / "replay-000001").read_bytes()
            self.assertFalse((primary / ".legacy-save-mode").exists())
            subprocess.run([exe, "previous"], timeout=30, **opts)
            self.assertEqual((primary / "replay-000002").read_bytes(), first)
            self.assertFalse((work / "must-not-exist").exists())
            for i in range(64):
                (primary / f".writing-{i}").mkdir()
            subprocess.run([exe, "recover"], timeout=30, **opts)
            self.assertEqual((work / "recovered/replay-000001").read_bytes(), first)
            self.assertFalse((primary / "replay-000003").exists())
            self.assertTrue(all((primary / f".writing-{i}").is_dir() for i in range(64)))
            script.unlink()
            subprocess.run([exe, "play"], timeout=30, **opts)


if __name__ == "__main__":
    unittest.main()
