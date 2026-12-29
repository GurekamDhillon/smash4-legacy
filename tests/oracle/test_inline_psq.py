"""Compare opt-in paired transfers with a separately compiled scalar runtime."""
# SPDX-License-Identifier: GPL-3.0-or-later
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]


class InlinePSQ(unittest.TestCase):
    @unittest.skipUnless(shutil.which("clang++"), "put clang++ on PATH for native transfers")
    def test_differential(self):
        with tempfile.TemporaryDirectory() as td:
            path = Path(td)
            opts = dict(cwd=td, timeout=90, check=True, stdin=subprocess.DEVNULL,
                        creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0) |
                        getattr(subprocess, "BELOW_NORMAL_PRIORITY_CLASS", 0),
                        env=dict(os.environ, TEMP=td, TMP=td, TMPDIR=td))
            flags = ["clang++", "-std=c++20", "-O3", "-ffp-contract=off",
                     "-fno-strict-aliasing", "-I", ROOT / "runtime/ppc"]
            # Never enable either local flag for the reference object.
            runtime = path / "scalar.obj"
            subprocess.run([*flags, "-c", ROOT / "runtime/ppc/ppc_runtime.cpp",
                            "-o", runtime], **opts)
            binary = path / "inline_psq.exe"
            subprocess.run([*flags, "-DS4_LOCAL_STEP_MATH", "-DS4_LOCAL_INLINE_PSQ",
                            Path(__file__).resolve().with_name("inline_psq.cpp"),
                            runtime, "-o", binary], **opts)
            subprocess.run([binary], **opts)


if __name__ == "__main__":
    unittest.main()
