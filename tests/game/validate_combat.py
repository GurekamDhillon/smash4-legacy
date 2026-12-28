"""Repeatable offline checks. Supply the optional private inputs together.
No roster files, title or network needed for the default run.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sources", nargs=3, metavar=("ROSTER", "MOVES", "STATS"), type=Path)
    args = parser.parse_args()
    if args.sources:
        args.sources = [p.resolve() for p in args.sources]
        if not all(p.is_relative_to(ROOT / "private") and p.is_file() for p in args.sources):
            parser.error("Expected three local source reports under private/")
    targets = ["runtime_adapter", "hitstun", "fall", "jump_squat", "ground_motion", "defense_cases", "peer_controls"]
    if args.sources:
        targets.extend(["roster_pairs", "roster_motion"])
    build = ROOT / "build"
    build.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=build, prefix="combat-") as directory:
        def run(*cmd):
            result = subprocess.run(cmd, cwd=ROOT, timeout=120, stdout=subprocess.PIPE,
                           stderr=subprocess.STDOUT, text=True,
                           creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0) |
                           getattr(subprocess, "BELOW_NORMAL_PRIORITY_CLASS", 0))

            print(result.stdout, end="", flush=True)
            result.check_returncode()

        for name in targets:
            binary = Path(directory) / (name + (".exe" if os.name == "nt" else ""))
            src = ["tests/game/" + name + ".cpp"]
            if name == "peer_controls":
                src = ["tests/host/peer_controls.cpp", "net/input_transport.cpp"]
            run("clang++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-O2",
                "-ffp-contract=off", "-I", "runtime/ppc", *src, "-o", binary)
            if name == "roster_pairs":
                run(sys.executable, "-B", "tests/game/roster_landings.py", "--pairs",
                    binary, *args.sources[:2])
            elif name in ("fall", "jump_squat", "ground_motion") and args.sources:
                # Keep the deliberately different fixture in the matrix too.
                run(binary)
                with tempfile.TemporaryDirectory(dir=ROOT / "private", prefix=name + "-") as tmp:
                    params = Path(tmp) / "params.txt"
                    run(sys.executable, "-B", "game/prepare.py", args.sources[2], params)
                    run(binary, params)
            elif name == "roster_motion":
                run(sys.executable, "-B", "tests/game/roster_motion.py", binary, args.sources[2])
            else:
                run(binary)


if __name__ == "__main__":
    main()
