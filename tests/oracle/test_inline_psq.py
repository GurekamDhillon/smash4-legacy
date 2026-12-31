"""Compare paired transfers with the generic lanes and independent scalar words."""
# SPDX-License-Identifier: GPL-3.0-or-later
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]


@unittest.skipUnless(shutil.which("clang++"), "put clang++ on PATH for native transfers")
class InlinePSQ(unittest.TestCase):
    def test_default_vs_words(self):
        self.check_candidate("paired_memory", [])

    def test_load_exponents_and_rounding(self):
        self.check_candidate("paired_loads", [])
        self.check_candidate("paired_loads", [], paired_load=True)

    def test_shared_finite_check_vs_words(self):
        self.check_candidate("paired_memory", [], paired_load=True)

    def test_store_exponents_and_pages(self):
        self.check_candidate("paired_stores", [])

    def test_four_argument_store_exponents_and_pages(self):
        self.check_candidate("paired_stores", ["-DS4_LOCAL_PSQ_ZERO"], "diagnostics/psq_zero.cpp")

    def test_default_vs_lanes(self):
        self.check_candidate("psq_zero", ["-DS4_TEST_GENERIC_LANES"])

    def test_differential(self):
        self.check_candidate("inline_psq", ["-DS4_LOCAL_STEP_MATH", "-DS4_LOCAL_INLINE_PSQ"])

    def test_four_argument_dispatch(self):
        self.check_candidate("psq_zero", ["-DS4_LOCAL_PSQ_ZERO"], "diagnostics/psq_zero.cpp")

    def check_candidate(self, name, definitions, helper=None, *, paired_load=False):
        with tempfile.TemporaryDirectory() as td:
            path = Path(td)
            opts = dict(cwd=td, timeout=90, check=True, stdin=subprocess.DEVNULL,
                        creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0) |
                        getattr(subprocess, "BELOW_NORMAL_PRIORITY_CLASS", 0),
                        env=dict(os.environ, TEMP=td, TMP=td, TMPDIR=td))
            flags = ["clang++", "-std=c++20", "-O3", "-ffp-contract=off",
                     "-fno-strict-aliasing", "-I", ROOT / "runtime/ppc"]
            # Only the opt-in runtime object changes. Keep the scalar oracle
            # and generic lane reference independent of its feature switch.
            runtime = path / "scalar.obj"
            source = ROOT / "runtime/ppc/ppc_runtime.cpp"
            if "-DS4_TEST_GENERIC_LANES" in definitions:
                source = Path(__file__).with_name("psq_reference.cpp").resolve()
            runtime_flags = ["-DS4_LOCAL_PAIRED_LOAD"] if paired_load else []
            subprocess.run([*flags, *runtime_flags, "-c", source,
                            "-o", runtime], **opts)
            objects = [runtime]
            if helper:
                objects.append(path / "specialized.obj")
                subprocess.run([*flags, "-c", ROOT / "runtime/ppc" / helper,
                                "-o", objects[-1]], **opts)
            binary = path / (name + ".exe")
            subprocess.run([*flags, *definitions, Path(__file__).resolve().with_name(name + ".cpp"),
                            *objects, "-o", binary], **opts)
            subprocess.run([binary], **opts)


if __name__ == "__main__":
    unittest.main()
