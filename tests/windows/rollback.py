"""Build and exercise only the synthetic test programs. No game input."""
from pathlib import Path
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
BUILD = ROOT / "build/windows-rollback"
SCHED = ROOT / "tests/sched"
PROGRAM = ROOT / "tests/program"
SYSTEM = ROOT / "tests/os"
OS_BUILD = ROOT / "build/windows-os"
CORE_BUILD = ROOT / "build/windows-core"


def prepare_scheduler():
    BUILD.mkdir(parents=True, exist_ok=True)
    calls = subprocess.check_output(
        [sys.executable, SCHED / "imports.py", SCHED / "game.c"], text=True
    ).split()
    imports = ['.section .fimport_testlib, "ax", @progbits']
    for name in calls:
        imports += [f".globl {name}", f".type {name}, @function",
                    f"{name}: .space 8", f".size {name}, 8"]
    (BUILD / "imports.S").write_text("\n".join(imports) + "\n", encoding="ascii")
    compile_guest(BUILD, [SCHED / "game.c", PROGRAM / "guest_asm.S", BUILD / "imports.S"])


def prepare_system():
    for case in ["screen", "files"]:
        folder = OS_BUILD / case
        folder.mkdir(parents=True, exist_ok=True)
        guest = SYSTEM / (case + "_guest.c")
        imports = folder / "imports.S"
        imports.write_bytes(subprocess.check_output([sys.executable, SYSTEM / "imports.py", guest]))
        compile_guest(folder, [guest, imports])


def prepare_core():
    CORE_BUILD.mkdir(parents=True, exist_ok=True)
    guest = SYSTEM / "guest.c"
    imports = CORE_BUILD / "imports.S"
    imports.write_bytes(subprocess.check_output([sys.executable, SYSTEM / "imports.py", guest]))
    compile_guest(CORE_BUILD / "core", [guest, Path(__file__).with_name("fixture_remainder.c"), imports])


def compile_guest(folder, sources):
    folder.mkdir(parents=True, exist_ok=True)
    objects = []
    for src in sources:
        obj = folder / (src.stem + ".o")
        subprocess.run(["zig", "cc", "-target", "powerpc-freestanding-none", "-mcpu=750",
                        "-O2", "-ffreestanding", "-fno-pic", "-fno-stack-protector",
                        "-fno-jump-tables", "-ffp-contract=off", "-c", src, "-o", obj],
                       check=True)
        objects.append(obj)
    elf = folder / "fixture.elf"
    subprocess.run(["ld.lld.exe", "-m", "elf32ppc", "--emit-relocs", "-T", PROGRAM / "link.ld",
                    "-e", "entry", *objects, "-o", elf], check=True)
    rpx = folder / "fixture.rpx"
    subprocess.run([sys.executable, PROGRAM / "to_rpx.py", elf, rpx], check=True)
    subprocess.run([sys.executable, ROOT / "recomp/recomp.py", rpx, folder / "gen",
                    "--jobs", "1"], check=True)


def symbol_table(folder):
    symbols = {}
    for line in subprocess.check_output(["llvm-nm", folder / "fixture.elf"], text=True).splitlines():
        fields = line.split()
        if len(fields) == 3:
            symbols[fields[2]] = fields[0]
    return symbols


def check_scheduler():
    symbols = symbol_table(BUILD)
    addresses = [symbols["pads"], symbols["frame_done"]]
    runner = [BUILD / "scheduler_replay.exe", BUILD / "gen/image.bin"]
    # The old test could pass with no comparisons during warmup.
    for frames in (1, 6, 7, 8, 15):
        result = subprocess.check_output([*runner, "rollback", str(frames), *addresses],
                                         text=True, timeout=60)
        if f": {frames} compared, 0 different" not in result:
            raise SystemExit(f"Incorrect comparison count at {frames} frames")
    for count in ("0", "-1", "4294967295", "8x"):
        result = subprocess.run([*runner, "rollback", count, *addresses],
                                capture_output=True, timeout=10)
        if result.returncode != 2:
            raise SystemExit("Invalid frame count accepted or runner crashed")
    bad_counter = subprocess.run([*runner, "hashes", "1", addresses[0], addresses[0]],
                                 capture_output=True, timeout=10)
    if bad_counter.returncode != 1 or b"expected completed frame" not in bad_counter.stderr:
        raise SystemExit("Wrong guest frame counter went unnoticed")
    print("PASS: short replays, invalid counts and frame progress check", flush=True)
    hashes = [*runner, "hashes", "2000", *addresses]
    first = subprocess.check_output(hashes, timeout=180).splitlines()
    second = subprocess.check_output(hashes, timeout=180).splitlines()
    if len(first) != 2000 or len(second) != 2000:
        raise SystemExit("Incomplete frame logs")
    for frame, (a, b) in enumerate(zip(first, second)):
        if a != b or len(a.split()) != 3 or a.split()[0] != str(frame).encode():
            raise SystemExit(f"Invalid or different hashes at frame {frame}")
    print("PASS: two independent processes agreed on all 2000 frames", flush=True)
    report = subprocess.check_output([*runner, "rollback", "10000", *addresses],
                                     text=True, timeout=900)
    print(report, flush=True)
    if ": 10000 compared, 0 different" not in report:
        raise SystemExit("Incomplete 10000-frame comparison")


def run_system(case, canvas, *extra, build=OS_BUILD):
    folder = build / case
    symbols = symbol_table(folder)
    args = [build / (case + "_check.exe"), folder / "gen/image.bin", "1000",
            symbols["pads"], symbols["quit"], symbols[canvas], "check", *extra]
    # The storage replay can take over five minutes on a busy Windows host.
    timeout = 1200 if case == "files" else 300
    result = subprocess.run(args, stdout=subprocess.PIPE, text=True, timeout=timeout)
    output = result.stdout
    complete = (re.search(r"\b[1-9]\d* checks, 0 bad\b", output)
                and "1000 compared, 0 different" in output and "BAD" not in output)
    if case == "core":
        lines = {line.strip() for line in output.splitlines()}
        # The original 671 checks plus 512 mutexes, heap stability and slot reuse.
        complete = complete and {"1185 checks, 0 bad", "cleanup 7", "ok ended with code 7"} <= lines
    if result.returncode or not complete:
        print(output, flush=True)
        result.check_returncode()
        raise SystemExit("Incomplete or failed " + case + " checks")
    print(output.split("== console only")[-1], flush=True)


def check_system():
    run_system("screen", "list2")
    # A long synthetic filename exercises the archive reader. Use an extended
    # Windows path for staging so older path limits do not truncate it.
    with tempfile.TemporaryDirectory(dir="\\\\?\\" + str(OS_BUILD)) as tmp:
        data = Path(tmp)
        archive, saves = data / "fixture.wua", data / "saves"
        subprocess.run([sys.executable, SYSTEM / "make_files.py", data / "tree"], check=True)
        subprocess.run([sys.executable, SYSTEM / "make_wua.py", data / "tree", archive], check=True)
        expected = {"80000001", "80000001/empty", "80000001/folder", "common",
                    "common/system", "common/system/data.bin", "smash4-legacy-saves.txt"}
        for _ in range(2):
            run_system("files", "loader.own", archive, saves)
            if {f.relative_to(saves).as_posix() for f in saves.rglob("*")} != expected:
                raise SystemExit("Unexpected save tree")
        print("PASS: save tree verified on both runs")


if __name__ == "__main__":
    actions = {"prepare": prepare_scheduler, "check": check_scheduler,
               "prepare-core": prepare_core, "check-core": lambda: run_system("core", "canvas", build=CORE_BUILD),
               "prepare-os": prepare_system, "check-os": check_system}
    if len(sys.argv) != 2 or sys.argv[1] not in actions:
        raise SystemExit("Expected one of " + ", ".join(actions))
    actions[sys.argv[1]]()
