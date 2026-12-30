"""Cross-assemble the scheduler switch. No Apple SDK, game, device or executable."""
# SPDX-License-Identifier: GPL-3.0-or-later
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest

SCHED = Path(__file__).resolve().parents[2] / "runtime/sched"
TARGETS = {"arm64-apple-macos11": ("macos", "11.0"), "arm64-apple-ios15": ("ios", "15.0")}


def run(*args):
    return subprocess.run(args, check=True, stdin=subprocess.DEVNULL, capture_output=True,
                          text=True, timeout=30, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0)
                          | getattr(subprocess, "IDLE_PRIORITY_CLASS", 0)).stdout


def switch_instructions():
    # The paired loads must use the same registers and offsets as the stores.
    # The high half of each vector is volatile. x18 is reserved on these targets.
    slots = [(f"x{r}", f"x{r+1}") for r in range(19, 31, 2)]
    slots += [(f"d{r}", f"d{r+1}") for r in range(8, 16, 2)]
    pairs = [f"{a},{b}," + (f"[sp,#{16*i}]" if i else "[sp]") for i, (a, b) in enumerate(slots)]
    return ["subsp,sp,#176", *("stp"+args for args in pairs),
            "mrsx9,fpcr", "strx9,[sp,#160]", "movx9,sp", "strx9,[x0]", "movsp,x1",
            *("ldp"+args for args in pairs),
            "ldrx9,[sp,#160]", "msrfpcr,x9", "addsp,sp,#176", "ret"]


def inspect_object(path, target):
    info = run("llvm-readobj", "--file-headers", "--sections", "--symbols", "--macho-version-min", path)
    platform, version = TARGETS[target]
    fields = dict(re.findall(r"^\s*(\w+): (.+)$", info, re.M))
    expected = {"Format": "Mach-O arm64", "Arch": "aarch64", "FileType": "Relocatable (0x1)",
                "Cmd": "LC_BUILD_VERSION", "Platform": platform, "Version": version,
                "RelocationCount": "0", "Alignment": "4"}
    if any(fields.get(k) != value for k, value in expected.items()):
        raise ValueError("wrong platform or object type")
    symbols = re.findall(r"Symbol \{([^}]+)\}", info)
    exported = [s for s in symbols if "Extern" in s]
    if len(exported) != 1 or not all(part in exported[0] for part in
            ("Name: _s4_fiber_switch (", "Type: Section ", "Section: __text (0x1)", "Value: 0x0\n")):
        raise ValueError("wrong switch symbol or entry offset")
    expected_code = switch_instructions()
    text = re.findall(r"Section \{([^}]+)\}", info)
    if len(text) != 1 or "Name: __text " not in text[0] or "Segment: __TEXT " not in text[0] or \
            f"Size: {hex(4 * len(expected_code))}\n" not in text[0]:
        raise ValueError("wrong code section")
    dump = run("llvm-objdump", "-d", "--no-show-raw-insn", path)
    rows = re.findall(r"^[ \t]*([0-9a-f]+):[ \t]+(.+)$", dump, re.M)
    instructions = [(int(pc, 16), re.sub(r"0x[0-9a-f]+", lambda m: str(int(m[0], 16)),
                                         "".join(line.lower().split()))) for pc, line in rows]
    if instructions != [(i * 4, line) for i, line in enumerate(expected_code)]:
        raise ValueError("wrong registers or stack layout")
    return int(fields["Offset"])


@unittest.skipUnless(all(shutil.which(cmd) for cmd in ("clang", "llvm-readobj", "llvm-objdump")),
                     "put LLVM with the ARM64 backend on PATH")
class AppleFiber(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        folder = tempfile.TemporaryDirectory()
        cls.addClassCleanup(folder.cleanup)
        cls.objects = {}
        for target in TARGETS:
            out = Path(folder.name) / (target + ".o")
            run("clang", "-target", target, "-c", SCHED / "fiber_switch.S", "-o", out)
            cls.objects[target] = out

    def test_real_objects(self):
        for target, path in self.objects.items():
            with self.subTest(target=target):
                inspect_object(path, target)

    def test_wrong_platform(self):
        mac, ios = TARGETS
        for actual, expected in ((mac, ios), (ios, mac)):
            with self.assertRaisesRegex(ValueError, "platform"):
                inspect_object(self.objects[actual], expected)

    def test_bad_code_or_symbol(self):
        for target, path in self.objects.items():
            offset = inspect_object(path, target)
            original = path.read_bytes()
            bad = path.with_suffix(".bad.o")
            for reason, data in (
                ("registers", original[:offset] + bytes(120) + original[offset+120:]),
                ("registers", original[:offset+4] + original[offset+8:offset+12] + original[offset+8:]),
                ("symbol", original.replace(b"_s4_fiber_switch", b"_s4_fiber_broken")),
            ):
                with self.subTest(target=target, reason=reason), self.assertRaisesRegex(ValueError, reason):
                    bad.write_bytes(data)
                    inspect_object(bad, target)


class SchedulerLayout(unittest.TestCase):
    def test_first_resume(self):
        source = (SCHED / "scheduler.cpp").read_text(encoding="utf-8")
        prepare = source.split("static void prepare_stack(int index) {")[1].split("\n}")[0]
        self.assertIn("host_stack_top(index) - 128", prepare)
        self.assertIn("reinterpret_cast<uint64_t*>(top)", prepare)
        arm = prepare.split("#elif defined(__aarch64__)")[1].split("#endif")[0]
        # 176 bytes (22 words), x30 at +88 (word 11), zero-initialized FPCR at +160.
        self.assertEqual("".join(arm.split()),
                         "s-=22;std::memset(s,0,22*8);s[11]=(uint64_t)(uintptr_t)&thread_main;")
        self.assertIn("host_sp = (uint64_t)(uintptr_t)s;", prepare)


if __name__ == "__main__":
    unittest.main()
