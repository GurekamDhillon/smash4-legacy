"""Builds the small made-up game and the headless program around it, on Windows or Linux. No game file is needed.

    python tests/driver/fixture.py            # into build/driver-fixture
    build/driver-fixture/out/headless --image build/driver-fixture/gen/image.bin --script ... --frames 600 --log a.txt

Your own test can link the same objects: see docs/HANDOFF-HERO.md. Needs Clang, CMake, Ninja, LLD and Zig
(or gcc-powerpc-linux-gnu instead of the last two). SPDX-License-Identifier: GPL-3.0-or-later
"""
import pathlib
import shutil
import subprocess
import sys
import tempfile

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parents[1]
OUT = ROOT / "build/driver-fixture"
SCRIPT = """s4 input script 1
0 1 gamecube none 0 0 0 0 0 0
0 2 pro none 0 0 0 0 0 0
60 1 gamecube a 80 0 0 0 0 0
90 2 pro b+zl -60 0 0 0 50 0
120 1 gamecube none -100 0 0 0 0 0
"""


def run(*args):
    subprocess.run([str(a) for a in args], check=True, cwd=ROOT)


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    guest, imports, elf, rpx = HERE / "guest.c", OUT / "imports.S", OUT / "guest.elf", OUT / "guest.rpx"
    imports.write_bytes(subprocess.check_output([sys.executable, str(ROOT / "tests/os/imports.py"), str(guest)]))
    plain = ["-O2", "-ffreestanding", "-fno-pic", "-fno-stack-protector", "-fno-jump-tables", "-ffp-contract=off", "-w"]
    gcc, lld = shutil.which("powerpc-linux-gnu-gcc"), shutil.which("ld.lld")
    link = ROOT / "tests/program/link.ld"
    if shutil.which("zig") and lld:
        for src in (guest, imports):
            run("zig", "cc", "-target", "powerpc-freestanding-none", "-mcpu=750", *plain, "-c", src, "-o", OUT / (src.stem + ".o"))
        run(lld, "-m", "elf32ppc", "--emit-relocs", "-T", link, "-e", "entry", OUT / "guest.o", OUT / "imports.o", "-o", elf)
    elif gcc:
        run(gcc, "-mcpu=750", "-mhard-float", "-fno-pie", "-fno-asynchronous-unwind-tables", *plain, "-nostdlib", "-msdata=none", "-static", "-no-pie",
            "-Wl,--emit-relocs,--build-id=none", "-T", link, "-Wl,-e,entry", guest, imports, "-o", elf)
    else:
        sys.exit("needs zig and ld.lld, or powerpc-linux-gnu-gcc")
    run(sys.executable, ROOT / "tests/program/to_rpx.py", elf, rpx)
    run(sys.executable, ROOT / "recomp/recomp.py", rpx, OUT / "gen", "--jobs", "1")
    run("cmake", "-S", ROOT, "-B", OUT / "out", "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_C_COMPILER=clang", "-DCMAKE_CXX_COMPILER=clang++",
        "-DS4_GENERATED=" + (OUT / "gen").as_posix(), "-DS4_CHECK_RETURNS=ON")
    run("cmake", "--build", OUT / "out")
    (OUT / "input.txt").write_text(SCRIPT, "ascii")
    program = OUT / "out" / ("headless.exe" if sys.platform == "win32" else "headless")
    logs = [OUT / "run1.txt", OUT / "run2.txt"]
    for log in logs:
        run(program, "--image", OUT / "gen/image.bin", "--script", OUT / "input.txt", "--frames", "600", "--log", log, "--check-restore", "7")
    if logs[0].read_bytes() != logs[1].read_bytes() or not logs[0].read_bytes().endswith(b"different 0\ncomplete\n"):
        sys.exit("BAD: the two runs differ")
    # Two pictures between regular progress reports. Exclude lead-in frames and continuous runs.
    with tempfile.TemporaryDirectory(dir=OUT) as directory:
        for sparse in (True, False):
            args = ["--sample-only"] if sparse else []
            result = subprocess.run([program, "--image", OUT / "gen/image.bin", "--script", OUT / "input.txt",
                                     "--frames", "12", "--log", "short.txt", "--draw", "cpu", "--pictures", "3,9", *args],
                                    cwd=directory, check=True, stderr=subprocess.PIPE, text=True)
            samples = [line for line in result.stderr.splitlines() if line.startswith("SAMPLE ")]
            expected = [f"SAMPLE through frame {f}: 0 drawn, 0 approximate, 0 left out, 0 scene clears" for f in (3, 9)]
            if samples != (expected if sparse else []) or "DRAWN 0 of 0 draws" not in result.stderr:
                sys.exit("BAD: missing or unexpected sample counters")
    print("PASS: built, and two runs of 600 frames are the same. Everything is in", OUT)


if __name__ == "__main__":
    main()
