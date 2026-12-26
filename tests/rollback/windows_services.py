"""Run five additional synthetic OS workloads on the native Windows build.

Start in the x64 developer environment after tests/windows/run.bat os has
built its two libraries. Each case uses the existing guest compiler and the
same OS test host. No user content is opened.
SPDX-License-Identifier: GPL-3.0-or-later
"""
from pathlib import Path
import argparse
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tests/windows"))
import rollback as windows

CASES = ("network", "online", "sound", "system", "compat")


def run(case, frames):
    folder = windows.OS_BUILD / ("extra-" + case)
    folder.mkdir(exist_ok=True)
    guest = windows.SYSTEM / ("guest.c" if case == "system" else case + "_guest.c")
    imports = folder / "imports.S"
    imports.write_bytes(subprocess.check_output([sys.executable, windows.SYSTEM / "imports.py", guest]))
    if case == "sound":
        # The negative deregistration check passes a final-mix callback with
        # a different signature. It only compares the address. Make that
        # conversion explicit for Zig/Clang, keeping the original test and
        # address intact in a temporary source file.
        text = guest.read_text(encoding="utf-8")
        old = "AXDeregisterAppFrameCallback(on_final_pad)"
        if old in text:
            guest = folder / "sound_guest.c"
            guest.write_text(text.replace(old, "AXDeregisterAppFrameCallback((void (*)(void))on_final_pad)"),
                             encoding="utf-8")
    extra = [Path(__file__).with_name("guest_umod.c").resolve()] if case == "system" else []
    windows.compile_guest(folder, [guest, imports, *extra])
    gen = folder / "gen"
    program = folder / (case + "_check.exe")
    sources = [gen / line for line in (gen / "sources.txt").read_text().splitlines() if line]
    subprocess.run(["clang++", "-std=c++20", "-O3", "-DNDEBUG", "-D_DLL", "-D_MT",
                    "-Xclang", "--dependent-lib=msvcrt", "-fuse-ld=lld-link",
                    "-ffp-contract=off", "-fno-strict-aliasing", "-DS4_CHECK_RETURNS",
                    "-DS4_BLOCKS_KEPT=5", "-I", ROOT / "runtime/ppc", "-I", gen,
                    windows.SYSTEM / "host.cpp", ROOT / "runtime/os/os.cpp", *sources,
                    windows.OS_BUILD / "system_test.lib", windows.OS_BUILD / "scheduler.lib",
                    "-o", program], cwd=folder, check=True)
    symbols = windows.symbol_table(folder)
    result = subprocess.run([program, gen / "image.bin", str(frames), symbols["pads"], symbols["quit"],
                             symbols["canvas"], "check"], text=True, stdout=subprocess.PIPE, timeout=2400)
    (folder / "report.txt").write_text(result.stdout, encoding="utf-8")
    print("\n".join(result.stdout.splitlines()[-4:]), flush=True)
    if (result.returncode or "BAD" in result.stdout or f": {frames} compared, 0 different" not in result.stdout
            or not re.search(r"\b[1-9]\d* checks, 0 bad\b", result.stdout)):
        raise ValueError("failed guest checks or incomplete comparisons")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--frames", type=int, default=1000)
    parser.add_argument("--case", choices=CASES, action="append")
    args = parser.parse_args()
    if not 1 <= args.frames <= 10000:
        parser.error("frame count outside test range")
    failed = []
    for case in args.case or CASES:
        print("Checking", case, flush=True)
        try:
            run(case, args.frames)
        except (OSError, ValueError, KeyError, subprocess.SubprocessError) as exc:
            print(f"FAILED {case}: {exc}", file=sys.stderr, flush=True)
            failed.append(case)
    sys.exit(1 if failed else 0)
