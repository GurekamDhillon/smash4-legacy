"""Build the roster option checks and exercise the real read-only save disk offline."""
# SPDX-License-Identifier: GPL-3.0-or-later
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[2]


class Snapshot(unittest.TestCase):
    def test_guest_snapshot(self):
        compiler = (os.environ.get("CXX") or shutil.which("clang++")
                    or (os.name == "nt" and shutil.which(r"C:\Program Files\LLVM\bin\clang++.exe")))
        if not compiler:
            self.skipTest("set CXX to a C++20 compiler for the save disk test")
        with tempfile.TemporaryDirectory() as folder:
            work = Path(folder)
            exe = work / ("disk.exe" if os.name == "nt" else "disk")
            opts = dict(cwd=work, env=dict(os.environ, TEMP=folder, TMP=folder, TMPDIR=folder),
                        check=True, stdin=subprocess.DEVNULL, timeout=90,
                        creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
            flags = [compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror", "-I", ROOT / "runtime/ppc"]
            subprocess.run([*flags, "-fsyntax-only", ROOT / "tests/driver/roster_timing_test.cpp",
                            ROOT / "tests/rollback/roster_match.cpp"], **opts)
            subprocess.run([*flags, "-DNDEBUG", ROOT / "tests/driver/save_snapshot.cpp",
                            ROOT / "runtime/files/disk.cpp", "-o", exe], **opts)
            for _ in range(2):
                result = subprocess.run([exe], stdout=subprocess.PIPE, **opts)
                self.assertIn(b"PASS save snapshots", result.stdout)


if __name__ == "__main__":
    unittest.main()
