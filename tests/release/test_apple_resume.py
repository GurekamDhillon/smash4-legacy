"""Run actual Apple ARM64 fiber objects against an isolated CPU and two stacks.

Run with Python 3.12, unicorn==2.1.4 and LLVM on PATH. No SDK, title, GUI
or host process memory. This is a scheduler fixture, never a device result.
"""
# SPDX-License-Identifier: GPL-3.0-or-later
import re
import shutil
import struct
import tempfile
import unittest
from pathlib import Path

if __package__:
    from .test_apple_fiber import SCHED, TARGETS, inspect_object, run, switch_instructions
else:
    from test_apple_fiber import SCHED, TARGETS, inspect_object, run, switch_instructions

try:
    import unicorn as uc
    from unicorn import arm64_const as arm
except ModuleNotFoundError as exc:
    if exc.name != "unicorn":
        raise
    uc = None


def first_frame(folder, target):
    source = folder / "first.cpp"
    source.write_text("""
#include "arm64_stack.h"
extern "C" unsigned long long* init(unsigned long long* top, unsigned long long entry) {
    return sched::prepare_arm64_stack(top, entry);
}
""", encoding="ascii")
    obj = folder / (target + "-first.o")
    run("clang", "-target", target, "-O1", "-std=c++20", "-ffreestanding",
        "-fno-stack-protector", "-I", SCHED, "-c", source, "-o", obj)
    info = run("llvm-readobj", "--sections", "--symbols", "--macho-version-min", obj)
    sections = re.findall(r"Section \{([^}]+)\}", info)
    code, = (s for s in sections if "Name: __text " in s)
    symbol, = (s for s in re.findall(r"Symbol \{([^}]+)\}", info) if "Name: _init " in s)
    if ("Platform: " + TARGETS[target][0] + "\n" not in info or
            "RelocationCount: 0\n" not in code or "Value: 0x0\n" not in symbol or
            "Section: __text " not in symbol):
        raise ValueError("expected standalone initializer at text start")
    offset = int(re.search(r"Offset: (\d+)", code)[1])
    size = int(re.search(r"Size: (0x[0-9A-Fa-f]+)", code)[1], 16)
    return obj.read_bytes()[offset:offset+size]


@unittest.skipUnless(uc and all(shutil.which(cmd) for cmd in ("clang", "llvm-readobj", "llvm-objdump")),
                     "requires unicorn and LLVM with Apple ARM64 support")
class TargetResume(unittest.TestCase):
    def test_both_targets(self):
        with tempfile.TemporaryDirectory() as directory:
            for target in TARGETS:
                with self.subTest(target=target):
                    folder = Path(directory)
                    obj = folder / (target + ".o")
                    run("clang", "-target", target, "-c", SCHED / "fiber_switch.S", "-o", obj)
                    offset = inspect_object(obj, target)
                    length = 4 * len(switch_instructions())
                    self.exercise(first_frame(folder, target), obj.read_bytes()[offset:offset+length])

    def exercise(self, initializer, switch):
        cpu = uc.Uc(uc.UC_ARCH_ARM64, uc.UC_MODE_ARM)
        init, code, stop, slot = 0x10000, 0x11000, 0x12000, 0x20000
        tops = [0x31000, 0x41000]
        cpu.mem_map(init, 0x3000)
        cpu.mem_write(init, initializer)
        cpu.mem_write(code, switch)
        cpu.mem_protect(init, 0x3000, uc.UC_PROT_READ | uc.UC_PROT_EXEC)
        for base in [slot, *(top-4096 for top in tops)]:
            cpu.mem_map(base, 4096, uc.UC_PROT_READ | uc.UC_PROT_WRITE)
        read, write = cpu.reg_read, cpu.reg_write
        sp, lr = arm.UC_ARM64_REG_SP, arm.UC_ARM64_REG_X30
        reserved, fpcr = arm.UC_ARM64_REG_X18, arm.UC_ARM64_REG_FPCR
        saved = [getattr(arm, "UC_ARM64_REG_X"+str(i)) for i in range(19, 30)]
        saved += [getattr(arm, "UC_ARM64_REG_D"+str(i)) for i in range(8, 16)]
        write(reserved, 0x11881188)
        write(sp, tops[0])
        cpu.mem_write(tops[1]-192, b"\xa5"*192)
        write(arm.UC_ARM64_REG_X0, tops[1])
        write(arm.UC_ARM64_REG_X1, stop)
        write(lr, stop)
        cpu.emu_start(init, stop, count=256)
        self.assertEqual(read(arm.UC_ARM64_REG_PC), stop)
        self.assertEqual(read(sp), tops[0])
        frame = read(arm.UC_ARM64_REG_X0)
        self.assertEqual(frame, tops[1]-176)
        expected = [0]*22
        expected[11] = stop
        self.assertEqual(cpu.mem_read(frame, 176), struct.pack("<22Q", *expected))
        self.assertEqual(cpu.mem_read(frame-16, 16), b"\xa5"*16)
        contexts = [[0]*len(saved) for _ in tops]
        modes = [0, 0]
        returns = [stop, stop]
        for i in range(1024):
            old, new = i % 2, 1 - i % 2
            contexts[old] = [(i+1) << 48 | k*0x110011 + 3 for k in range(len(saved))]
            modes[old] = (i % 4) << 22
            returns[old] = stop + 4*(1+i%63)
            for reg, value in zip(saved, contexts[old]):
                write(reg, value)
            write(lr, returns[old])
            write(fpcr, modes[old])
            write(arm.UC_ARM64_REG_X0, slot+old*8)
            write(arm.UC_ARM64_REG_X1, frame)
            cpu.emu_start(code, returns[new], count=40)
            self.assertEqual(read(arm.UC_ARM64_REG_PC), returns[new])
            self.assertEqual(read(sp), tops[new])
            self.assertEqual(read(reserved), 0x11881188)
            self.assertEqual(read(fpcr), modes[new])
            self.assertEqual([read(r) for r in saved], contexts[new])
            frame, = struct.unpack("<Q", cpu.mem_read(slot+old*8, 8))
            self.assertEqual(frame, tops[old]-176)


if __name__ == "__main__":
    unittest.main()
