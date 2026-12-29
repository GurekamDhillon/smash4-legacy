"""Do the game's threads always run in the same order? A made-up game with threads on three cores: they fight over locks,
wait for each other, for timers, events and queues. Every system call is written down with the time, the core, the thread
and all of its registers. Separate runs must give the same file, byte for byte.

    python tests/sched/order.py [frames]

Runs serially in a fresh build directory. The contention is between guest
threads. The runner never starts competing host processes.

Needs clang++, ld.lld and llvm-nm, and clang with PowerPC or Zig for guest C.
No game files. SPDX-License-Identifier: GPL-3.0-or-later
"""
import os
import mmap
import pathlib
import shutil
import struct
import subprocess
import sys
import tempfile

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parents[1]
PROGRAM, RUNTIME, B = ROOT / "tests/program", ROOT / "runtime", ROOT / "build/order"
ENTRY = struct.Struct("<IBBBBIIQQ")


def run(*args, **more):
    return subprocess.run([str(a) for a in args], check=True, **more)


def build(B):
    names = run(sys.executable, HERE / "imports.py", HERE / "game.c", capture_output=True, text=True).stdout.split()
    (B / "imports.S").write_text('.section .fimport_testlib, "ax", @progbits\n' + "".join(
        "%s\n" % "\n".join([".globl " + n, ".type %s, @function" % n, n + ": .space 8", ".size %s, 8" % n]) for n in names))
    guest = (["zig", "cc", "-target", "powerpc-freestanding-none"]
             if os.name == "nt" and shutil.which("zig") else ["clang", "--target=powerpc-unknown-none-elf"])
    guest += ["-mcpu=750", "-O2", "-ffreestanding", "-fno-pic", "-fno-stack-protector",
              "-fno-jump-tables", "-ffp-contract=off", "-w", "-c"]
    objects = []
    for source in (HERE / "game.c", HERE / "crowd.c", PROGRAM / "guest_asm.S", B / "imports.S"):
        objects.append(B / (source.stem + ".o"))
        run(*guest, source, "-o", objects[-1])
    run(shutil.which("ld.lld") or "ld.lld", "-m", "elf32ppc", "--emit-relocs", "-T", PROGRAM / "link.ld", "-e", "crowd_entry", *objects, "-o", B / "game.elf")
    run(sys.executable, PROGRAM / "to_rpx.py", B / "game.elf", B / "game.rpx")
    run(sys.executable, ROOT / "recomp/recomp.py", B / "game.rpx", B / "gen", "--jobs", "1", stdout=subprocess.DEVNULL)
    flags = ["clang++", "-std=c++20", "-O2", "-march=x86-64-v3", "-ffp-contract=off", "-fno-strict-aliasing", "-Wno-unused-label", "-Wno-unused-function",
             "-I%s" % (RUNTIME / "ppc"), "-I%s" % (B / "gen")]
    common = [RUNTIME / "ppc/ppc_runtime.cpp", RUNTIME / "ppc/dispatch.cpp", RUNTIME / "sched/scheduler.cpp", RUNTIME / "sched/sync.cpp",
              RUNTIME / "sched/fiber_switch.S", RUNTIME / "state/save.cpp", RUNTIME / "platform/pages.cpp"]
    run(*flags, *common, HERE / "rules_test.cpp", "-o", B / "rules.exe")
    run(*flags, *common, *sorted((B / "gen").glob("*.cpp")), HERE / "order_test.cpp", "-o", B / "order.exe")
    table = {}
    for line in run("llvm-nm", B / "game.elf", capture_output=True, text=True).stdout.splitlines():
        field = line.split()
        if len(field) == 3:
            table[field[2]] = field[0]
    return table["pads"], table["frame_done"]


def first_difference(a, b, context):
    """The frame of the first entry that differs, or None. Whole threads are skipped over as one piece."""
    at = 0
    while at < min(len(a), len(b)):
        head = ENTRY.unpack_from(a, at)
        size = ENTRY.size + (context if head[1] == 0xFF else 0)
        if a[at:at + size] != b[at:at + size]:
            return head[0]
        at += size
    return None if len(a) == len(b) else ENTRY.unpack_from(max(a, b, key=len), at)[0]


def compare(first, other, context):
    # Keep only a small window resident even for long traces. The negative
    # controls need the actual frame of the first differing register or event.
    with first.open('rb') as a, other.open('rb') as b:
        while True:
            chunk = a.read(1 << 20)
            if chunk != b.read(1 << 20):
                break
            if not chunk:
                return None
        with mmap.mmap(a.fileno(), 0, access=mmap.ACCESS_READ) as left, \
             mmap.mmap(b.fileno(), 0, access=mmap.ACCESS_READ) as right:
            return first_difference(left, right, context)


def main():
    frames = int(sys.argv[1]) if len(sys.argv) > 1 else 2000
    if frames < 100:
        sys.exit("at least 100 frames")
    B.mkdir(parents=True, exist_ok=True)
    work = pathlib.Path(tempfile.mkdtemp(prefix="trial-", dir=B))
    print("Working directory:", work, flush=True)
    where = build(work)
    rules = run(work / "rules.exe", capture_output=True, text=True).stdout
    print(rules.strip())
    if not rules.strip().endswith("PASS"):
        return 1
    failed = 0

    def record(how, name, **more):
        out = work / (name + ".bin")
        r = subprocess.run([str(work / "order.exe"), str(work / "gen/image.bin"), how, str(frames), *where, str(out)], capture_output=True, text=True, **more)
        if r.returncode:
            sys.exit("%s stopped with %d: %s" % (name, r.returncode, (r.stdout + r.stderr)[-300:]))
        lines = r.stdout.splitlines()
        entries, _, bad, _, context, _, _ = lines[0].split()
        size = int(context)
        full = out.stat().st_size - int(entries) * ENTRY.size
        if (int(bad) or not int(entries) or not 0 < size <= 4096 or
                full < (frames // 50) * (ENTRY.size + size) or full % (ENTRY.size + size)):
            sys.exit("Incomplete register or scheduler evidence in " + name)
        return out, lines, size

    first, report, context = record("straight", "first")
    second, _, _ = record("straight", "second", cwd=work, env={**os.environ, "S4_PADDING": "x" * 5000})
    back, _, _ = record("back", "back")
    nudged, _, _ = record("nudge", "nudged")
    flipped, _, _ = record("flip", "flipped")
    print(report[0])
    for line in report[1:]:
        print("  " + line)
        if not int(line.split()[0]):
            print("FAILED: the workload never did this")
            failed = 1
    for name, other in (("another process", second), ("going back 7 frames on every frame", back)):
        d = compare(first, other, context)
        print("%s: %s" % (name, "the same %d bytes" % first.stat().st_size if d is None else "DIFFERENT from frame %s" % d))
        failed |= d is not None
    for name, other in (("one tick more", nudged), ("another controller", flipped)):
        d = compare(first, other, context)
        print("%s at frame %d is noticed in frame %s" % (name, frames // 2, d))
        failed |= d is None or not frames // 2 <= d < frames // 2 + 50
    print("FAILED" if failed else "PASS: %d frames, the same order and the same registers" % frames)
    return failed


if __name__ == "__main__":
    sys.exit(main())
