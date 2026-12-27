"""Do the game's threads always run in the same order? A made-up game with threads on three cores: they fight over locks,
wait for each other, for timers, events and queues. Every system call is written down with the time, the core, the thread
and all of its registers. Separate runs must give the same file, byte for byte.

    python tests/sched/order.py [frames]

Needs clang, ld.lld and llvm-nm. No game files. SPDX-License-Identifier: GPL-3.0-or-later
"""
import os
import pathlib
import shutil
import struct
import subprocess
import sys

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parents[1]
PROGRAM, RUNTIME, B = ROOT / "tests/program", ROOT / "runtime", ROOT / "build/order"
ENTRY = struct.Struct("<IBBBBIIQQ")
CONTEXT = None                                           # bytes of a whole thread in the file, found below


def run(*args, **more):
    return subprocess.run([str(a) for a in args], check=True, **more)


def build():
    shutil.rmtree(B, ignore_errors=True)
    B.mkdir(parents=True)
    names = run(sys.executable, HERE / "imports.py", HERE / "game.c", capture_output=True, text=True).stdout.split()
    (B / "imports.S").write_text('.section .fimport_testlib, "ax", @progbits\n' + "".join(
        "%s\n" % "\n".join([".globl " + n, ".type %s, @function" % n, n + ": .space 8", ".size %s, 8" % n]) for n in names))
    guest = ["clang", "--target=powerpc-unknown-none-elf", "-mcpu=750", "-O2", "-ffreestanding", "-fno-pic", "-fno-stack-protector",
             "-fno-jump-tables", "-ffp-contract=off", "-w", "-c"]
    objects = []
    for source in (HERE / "game.c", HERE / "crowd.c", PROGRAM / "guest_asm.S", B / "imports.S"):
        objects.append(B / (source.stem + ".o"))
        run(*guest, source, "-o", objects[-1])
    run(shutil.which("ld.lld") or "ld.lld", "-m", "elf32ppc", "--emit-relocs", "-T", PROGRAM / "link.ld", "-e", "crowd_entry", *objects, "-o", B / "game.elf")
    run(sys.executable, PROGRAM / "to_rpx.py", B / "game.elf", B / "game.rpx")
    run(sys.executable, ROOT / "recomp/recomp.py", B / "game.rpx", B / "gen", stdout=subprocess.DEVNULL)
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


def first_difference(a, b):
    """The frame of the first entry that differs, or None. Whole threads are skipped over as one piece."""
    at = 0
    while at < min(len(a), len(b)):
        head = ENTRY.unpack_from(a, at)
        size = ENTRY.size + (CONTEXT if head[1] == 0xFF else 0)
        if a[at:at + size] != b[at:at + size]:
            return head[0]
        at += size
    return None if len(a) == len(b) else ENTRY.unpack_from(max(a, b, key=len), at)[0]


def main():
    global CONTEXT
    frames = int(sys.argv[1]) if len(sys.argv) > 1 else 2000
    if frames < 100:
        sys.exit("at least 100 frames")
    where = build()
    rules = run(B / "rules.exe", capture_output=True, text=True).stdout
    print(rules.strip())
    if not rules.strip().endswith("PASS"):
        return 1
    failed = 0

    def record(how, name, **more):
        out = B / (name + ".bin")
        r = subprocess.run([str(B / "order.exe"), str(B / "gen/image.bin"), how, str(frames), *where, str(out)], capture_output=True, text=True, **more)
        if r.returncode:
            sys.exit("%s stopped with %d: %s" % (name, r.returncode, (r.stdout + r.stderr)[-300:]))
        return out.read_bytes(), r.stdout.splitlines()

    first, report = record("straight", "first")
    # Another process, with other addresses, another environment and folder, and a machine that is busy
    busy = [subprocess.Popen([sys.executable, "-c", "while True: pass"]) for _ in range(os.cpu_count() or 1)]
    try:
        second, _ = record("straight", "second", cwd=B, env={**os.environ, "S4_PADDING": "x" * 5000})
    finally:
        for p in busy:
            p.kill()
    back, _ = record("back", "back")
    nudged, _ = record("nudge", "nudged")
    flipped, _ = record("flip", "flipped")
    print(report[0])
    for line in report[1:]:
        print("  " + line)
        if not int(line.split()[0]):
            print("FAILED: the workload never did this")
            failed = 1
    # What comes after the first head of a whole thread, up to the next head
    at = 0
    while ENTRY.unpack_from(first, at)[1] != 0xFF:
        at += ENTRY.size
    frame = ENTRY.unpack_from(first, at)[0]
    CONTEXT = next(n for n in range(4, 4096, 4) if ENTRY.unpack_from(first, at + ENTRY.size + n)[:2] == (frame, 0xFF))
    for name, other in (("another process on a busy machine", second), ("going back 7 frames on every frame", back)):
        d = first_difference(first, other)
        print("%s: %s" % (name, "the same %d bytes" % len(first) if d is None and first == other else "DIFFERENT from frame %s" % d))
        failed |= first != other
    for name, other in (("one tick more", nudged), ("another controller", flipped)):
        d = first_difference(first, other)
        print("%s at frame %d is noticed in frame %s" % (name, frames // 2, d))
        failed |= d is None or not frames // 2 <= d < frames // 2 + 50
    print("FAILED" if failed else "PASS: %d frames, the same order and the same registers" % frames)
    return failed


if __name__ == "__main__":
    sys.exit(main())
