"""Configure a synthetic target and check effective CPU flags, no title or game launch.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import json
import os
from pathlib import Path
import platform
import shlex
import shutil
import subprocess
import sysconfig
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
TOOLS = ("cmake", "clang", "clang++", "ninja")


@unittest.skipUnless((platform.machine().lower() in {"amd64", "x86_64", "x64"}
                      or sysconfig.get_platform() == "win-amd64")
                     and all(shutil.which(t) for t in TOOLS), "requires native x64, Clang, CMake and Ninja")
class LegacyCPU(unittest.TestCase):
    def test_configuration(self):
        with tempfile.TemporaryDirectory(prefix="cpu fixture ") as tmp:
            source = Path(tmp) / "unit.cpp"
            source.write_text("// No game code\n", encoding="ascii")
            source.with_name("sources.txt").write_text("unit.cpp\n", encoding="ascii")
            build = Path(tmp) / "out"
            revision = "f" * 40

            def configure(enabled, *options, reject=None):
                command = ["cmake", "-G", "Ninja", "-S", str(ROOT), "-B", str(build),
                           "-DCMAKE_C_COMPILER=clang", "-DCMAKE_CXX_COMPILER=clang++",
                           "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON",
                           "-DS4_GENERATED=" + tmp, "-DS4_REVISION=" + revision,
                           "-DS4_LEGACY_CPU=" + enabled, "-DS4_LOCAL_HOT_UNITS=OFF",
                           "-DCMAKE_CXX_FLAGS=", "-DCMAKE_C_FLAGS=", *options]
                # Exercise a Windows build shell with no host CPU hint. Clang
                # still identifies the target even when the OS field is blank.
                env = os.environ.copy()
                env.pop("PROCESSOR_ARCHITECTURE", None)
                run = subprocess.run(command, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                     env=env)
                if reject:
                    self.assertNotEqual(run.returncode, 0, run.stdout)
                    self.assertIn(reject, run.stdout)
                    return
                self.assertEqual(run.returncode, 0, run.stdout)
                return json.loads((build / "compile_commands.json").read_text(encoding="utf-8"))

            before = configure("OFF")
            targets = {"unit.cpp", "driver.cpp", "headless.cpp", "play.cpp",
                       "peer_trial.cpp", "correction_cost.cpp"}
            for row in before:
                if Path(row["file"]).name in targets:
                    argv = shlex.split(row["command"])
                    self.assertEqual([x for x in argv if x.startswith("-march=")], ["-march=x86-64-v3"])
                    self.assertIn("-ffp-contract=off", argv)
            baseline = configure("ON")
            self.assertEqual([r["file"] for r in before], [r["file"] for r in baseline])
            for row in baseline:
                # A quoted build ID contains a copy of the flags. Verify the actual
                # arguments, never just a substring of the command.
                argv = shlex.split(row["command"])
                self.assertEqual([x for x in argv if x.startswith("-march=")], ["-march=x86-64"], row)
                self.assertIn("-ffp-contract=off", argv, row)
                self.assertIn("-fno-fast-math", argv, row)
                self.assertFalse(any(x.startswith(("-mavx", "-msse", "-mfma", "-mbmi",
                                                   "-mpopcnt", "-march=native")) for x in argv), row)
                if Path(row["file"]).name in {"headless.cpp", "peer_trial.cpp", "correction_cost.cpp"}:
                    self.assertTrue(any(x.startswith("-DS4_BUILD=") and " legacy-cpu" in x for x in argv))
                    self.assertTrue(any(x.startswith("-DS4_REVISION=") and revision in x for x in argv))
            expected = {"unit.cpp", "headless.cpp", "driver.cpp", "peer_trial.cpp", "correction_cost.cpp",
                        "play.cpp", "content.cpp", "zstddeclib.c"}
            self.assertTrue(expected <= {Path(r["file"]).name for r in before})
            configure("ON", "-DS4_LOCAL_HOT_UNITS=ON", reject="cannot use local CPU experiments")
            configure("ON", "-DCMAKE_CXX_FLAGS=-mavx2", reject="Remove external CPU")
            configure("ON", "-DCMAKE_C_FLAGS=-march=native", reject="Remove external CPU")
            self.assertEqual(before, configure("OFF"))


if __name__ == "__main__":
    unittest.main()
