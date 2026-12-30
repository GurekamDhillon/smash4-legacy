"""Build and run the menu tests. No game file, window or controller is needed.

    python tests/presentation/run.py

Every .cpp in this folder is a program of its own. Needs Clang with C++20. On Windows use the x64
developer shell. Nothing is written to the repository. Exit 1 means a failure, 2 that Clang is missing.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
EXT = ".exe" if os.name == "nt" else ""


def main():
    compiler = shutil.which("clang++")
    if not compiler:
        print("clang++ is not on PATH", file=sys.stderr)
        return 2
    passed, failed = [], []
    with tempfile.TemporaryDirectory() as folder:
        for source in sorted(HERE.glob("*.cpp")):
            program = Path(folder) / (source.stem + EXT)
            print(f"== {source.name}", flush=True)
            build = [compiler, "-std=c++20", "-O2", "-ffp-contract=off", "-Wall", "-Wextra", "-Werror",
                     "-I", ROOT / "runtime/ppc", source, "-o", program]
            ok = subprocess.run(build).returncode == 0 and subprocess.run([program], timeout=120).returncode == 0
            if ok and source.stem == "host":
                profile = Path(folder) / "restart-profile"
                for step in ("save", "discard", "verify"):
                    if subprocess.run([program, step, profile], timeout=120).returncode:
                        ok = False
                        break
            (passed if ok else failed).append(source.name)
    print(f"== {len(passed)} programs passed, {len(failed)} failed" + (": " + ", ".join(failed) if failed else ""))
    return 1 if failed or not passed else 0


if __name__ == "__main__":
    sys.exit(main())
