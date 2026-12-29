# SPDX-License-Identifier: GPL-3.0-or-later
"""Build and check each guest memory hash mode without a game or CMake.

Run python tests/sched/hash_checks.py [--cxx PATH] [--bench].
The optional synthetic benchmark has no acceptance threshold.
"""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "build" / "hash-checks"
VERIFY_FAILURE = "FATAL: cached guest memory digest differs from full scan"
MODES = {
    "FULL": ([], "PASS full scan saw unmarked write"),
    "VERIFY": (["-DS4_VERIFY_PAGE_DIGESTS"], VERIFY_FAILURE),
    "CACHED": (["-DS4_CACHE_PAGE_DIGESTS"], "PASS negative control: unmarked write reproduced stale cache"),
}
if sys.platform == "win32":
    for mode in ("WATCH_VERIFY", "WATCH"):
        flags = ["-DS4_WATCH_PAGE_DIGESTS", "-DS4_TEST_DIGEST_COUNTS"]
        if mode == "WATCH_VERIFY":
            flags.append("-DS4_VERIFY_PAGE_DIGESTS")
        MODES[mode] = (flags, "PASS write watch saw unmarked write")


def run(command, expected, *markers):
    result = subprocess.run(command, cwd=command[0].parent, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            timeout=180, text=True)
    print(result.stdout, end="", flush=True)
    unexpected = "write tracking unavailable" in result.stdout and "--unwatched" not in command
    if result.returncode != expected or unexpected or any(m not in result.stdout for m in markers):
        raise SystemExit(f"FAIL {command} returned {result.returncode}, expected {expected} and {markers}")


def main():
    compiler = os.environ.get("CXX") or shutil.which("clang++") or shutil.which("g++")
    if not compiler and sys.platform == "win32":
        compiler = r"C:\Program Files\LLVM\bin\clang++.exe"
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cxx", default=compiler, help="C++20 compiler using GCC-style options")
    parser.add_argument("--bench", action="store_true")
    parser.add_argument("--out", type=Path, default=OUT, help="isolated build directory")
    args = parser.parse_args()
    if not args.cxx:
        parser.error("provide --cxx")
    cxx = shutil.which(args.cxx)
    if not cxx:
        parser.error(f"compiler not found: {args.cxx}")
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    for mode, (flags, marker) in MODES.items():
        print(f"Checking {mode}", flush=True)
        exe = out / ("hash_" + mode.lower() + (".exe" if sys.platform == "win32" else ""))
        subprocess.run([str(Path(cxx).absolute()), "-std=c++20", "-O3", "-DNDEBUG", "-fno-strict-aliasing",
                        "-ffp-contract=off", *flags, "-I", ROOT / "runtime/ppc",
                        ROOT / "tests/sched/hash_memory.cpp", ROOT / "runtime/state/save.cpp",
                        ROOT / "runtime/ppc/dispatch.cpp", "-o", exe], cwd=out, check=True, timeout=180)
        bench = ["--bench"] if args.bench and not mode.endswith("VERIFY") else []
        required = ["PASS bounded seven-read"] if mode.startswith("WATCH") else []
        run([exe, *bench], 0, "differential states", "PASS sparse depth-7 rollback", *required)
        for fault in ("--missed-write", "--missed-zero-write"):
            print(f"{mode} {fault} (intentional)", flush=True)
            run([exe, fault], 86 if mode == "VERIFY" else 0, marker)
        if mode == "WATCH":
            run([exe, "--unwatched"], 0, "PASS untracked mapping forced a full scan")
        if mode == "WATCH_VERIFY":
            run([exe, "--unwatched"], 87, "write tracking unavailable")
    print(f"PASS {len(MODES)} hash modes and {len(MODES)*2} missed-write controls")


if __name__ == "__main__":
    main()
