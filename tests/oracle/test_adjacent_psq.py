"""Exercise adjacent paired loads and stores with synthetic instructions only."""
# SPDX-License-Identifier: GPL-3.0-or-later
from contextlib import redirect_stdout
from io import StringIO
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "recomp"))
import recomp
from gekko import decode


def store(offset, reg=3, base=9, w=0, index=0, opcode=60):
    return opcode << 26 | reg << 21 | base << 16 | w << 15 | index << 12 | (offset & 4095)


def load(offset, reg=3, base=9, w=0, index=0):
    return store(offset, reg, base, w, index, opcode=56)


def program(words):
    rpx = SimpleNamespace(words={0: [*words, 0x4E800020]}, import_at={},
                          code_section=lambda _: SimpleNamespace(addr=0),
                          imports=[], sections=[], exports={}, entry=0, sha1="fixture",
                          sda=0, sda2=0, stack=0)
    return SimpleNamespace(start=[0], end=[4*(len(words)+1)], entries={}, switch={},
                           longjmp=set(), setjmp=set(), is_start={0}, guessed=[False],
                           no_table=[], overlaps=[], stray=set(), absent=[],
                           branch_target=lambda a, w: decode(a, w).branch_target, rpx=rpx)


def unit(guest, *options):
    with patch.object(recomp, "program", guest), patch.object(recomp, "out_dir", ROOT), \
            patch.object(recomp, "write_if_changed", return_value=True) as save:
        result = recomp._write_file((0, 0, 1, *options))
        assert not result[2], result[2]
        return save.call_args.args[1], result


def emit(words, enabled=True, loads=False):
    return unit(program(words), False, False, False, enabled, loads)[0]


class GeneratorTests(unittest.TestCase):
    def test_default_and_old_workers_emit_original_calls(self):
        p = program([store(0), store(8, 31)])
        text, result = unit(p, False)
        self.assertEqual(len(result), 5)
        self.assertEqual(text.count("ppc::psq_store("), 2)
        self.assertNotIn("adjacent_psq", text)
        for length in (2, 3, 4, 5):
            self.assertEqual(unit(p, *([False]*length)), (text, result))
        fused, report = unit(p, True, True, True, True)
        self.assertEqual(report[5], {"psq_st": 1, "psq_l": 0})
        self.assertIn('#include "adjacent_psq.h"', fused)
        self.assertIn("adjacent_psq_stores<false>(c, m, (c.r[9] + 0u), 3, 31);", fused)
        self.assertNotIn("ppc::psq_store(", fused)

    def test_signed_offsets_order_and_r0(self):
        for offset in (-2048, -9, -8, -4, 0, 1, 2039):
            for base in (0, 1, 31):
                low = f"0x{offset & 0xffffffff:X}u" if not base else (
                    f"(c.r[{base}] {'-' if offset < 0 else '+'} {abs(offset)}u)")
                for descending in (False, True):
                    a, b = (8, 0) if descending else (0, 8)
                    text = emit([store(offset+a, 31, base), store(offset+b, 0, base)])
                    self.assertIn(f"adjacent_psq_stores<{str(descending).lower()}>(c, m, {low}, 31, 0);", text)

    def test_pairs_do_not_overlap_or_cross_other_instructions(self):
        p = program([store(i*8) for i in range(5)])
        text, result = unit(p, False, False, False, True)
        self.assertEqual(result[5], {"psq_st": 2, "psq_l": 0})
        self.assertEqual(text.count("adjacent_psq_stores<"), 2)
        self.assertEqual(text.count("ppc::psq_store("), 1)
        self.assertIn("ppc::psq_store(c, m, (c.r[9] + 32u), 3, 0, 0);", text)
        for words in ([store(0)], [store(0), 0x60000000, store(8)],
                      [store(-2048), store(2040)], [store(2047), store(-2041)]):
            self.assertEqual(emit(words), emit(words, False))

    def test_refuse_incompatible_forms_in_either_position(self):
        for i in (0, 1):
            offset = i*8
            invalid = [store(offset, w=1), store(offset, base=8),
                       store(offset, opcode=61), store(offset, opcode=56),
                       4 << 26 | 3 << 21 | 9 << 16 | 5 << 11 | 7 << 1,
                       4 << 26 | 3 << 21 | 9 << 16 | 5 << 11 | 39 << 1]
            invalid.extend(store(offset, index=j) for j in range(1, 8))
            invalid.extend(store(offset+delta) for delta in (1, -1, 4, -4, 8, -8))
            for bad in invalid:
                words = [store(0), store(8)]
                words[i] = bad
                self.assertEqual(emit(words), emit(words, False))

    def test_control_flow_and_entries(self):
        # A forward branch to the second store or a backedge to it can
        # bypass the first instruction. Keep both scalar instructions.
        for words in ([0x48000008, store(0), store(8)], [store(0), store(8), 0x4082fffc]):
            self.assertEqual(emit(words), emit(words, False))
        for field in ("entries", "switch"):
            p = program([store(0), store(8)])
            setattr(p, field, {0: {4}})
            self.assertEqual(unit(p, False, False, False, True)[0], unit(p, False)[0])
        # Entering at the first store and preserving the original poll is safe.
        text = emit([store(0), store(8), 0x4082fff8])
        self.assertIn("L_00000000:;", text)
        self.assertEqual(text.count("ppc::backedge(c)"), 1)
        self.assertEqual(text.count("adjacent_psq_stores<"), 1)

    def test_load_operands_and_refusals(self):
        for offset in (-2048, -4, 0, 2039):
            for base in (0, 1, 31):
                for reverse in (False, True):
                    a, b = (8, 0) if reverse else (0, 8)
                    words = [load(offset+a, 31, base), load(offset+b, 0, base)]
                    scalar = emit(words, False)
                    self.assertEqual(emit(words), scalar)
                    self.assertEqual(scalar.count("ppc::psq_load("), 2)
                    optimized = emit(words, False, True)
                    self.assertIn(f"adjacent_psq_loads<{str(reverse).lower()}>", optimized)
                    self.assertNotIn("ppc::psq_load(", optimized)
        for i in (0, 1):
            for bad in (store(8*i), load(8*i, base=8), load(8*i, w=1),
                        load(8*i, index=4), load(8*i+1), store(8*i, opcode=57),
                        4 << 26 | 3 << 21 | 9 << 16 | 5 << 11 | 6 << 1,
                        4 << 26 | 3 << 21 | 9 << 16 | 5 << 11 | 38 << 1):
                words = [load(0), load(8)]
                words[i] = bad
                self.assertEqual(emit(words, True, True), emit(words, False))
        for words in ([0x48000008, load(0), load(8)], [load(0), load(8), 0x4082fffc]):
            self.assertEqual(emit(words, True, True), emit(words, False))
        for field in ("entries", "switch"):
            p = program([load(0), load(8)])
            setattr(p, field, {0: {4}})
            self.assertEqual(unit(p, False, False, False, True, True)[0], unit(p, False)[0])

    def test_loads_preserve_widened_single_proof(self):
        def mul(reg):
            return 59 << 26 | 4 << 21 | 1 << 16 | reg << 6 | 25 << 1
        guest = program([load(0, 3), load(8, 31), mul(3), mul(31), mul(5)])
        scalar, _ = unit(guest, True)
        combined, report = unit(guest, True, False, False, False, True)
        self.assertEqual(report[5], {"psq_l": 1, "psq_st": 0})
        self.assertEqual(combined.count("ppc::f25("), 1)
        self.assertEqual(combined.splitlines()[-5:], scalar.splitlines()[-5:])

    def test_cli_reports_only_opted_in_pairs(self):
        p = program([store(0), store(8), store(16), load(0), load(8), load(16), load(24)])
        with tempfile.TemporaryDirectory(dir=ROOT) as td, patch.object(recomp, "Rpx", return_value=p.rpx), \
                patch.object(recomp, "Program", return_value=p), patch.object(recomp, "program", None), \
                patch.object(recomp, "out_dir", None), redirect_stdout(StringIO()):
            fixture = Path(td, "fixture")
            fixture.write_bytes(b"synthetic")
            for enabled, loads in ((False, False), (True, False), (False, True), (True, True), (False, False)):
                args = ["recomp.py", str(fixture), td, "--jobs", "1"]
                if enabled:
                    args.append("--adjacent-psq-stores")
                if loads:
                    args.append("--adjacent-psq-loads")
                with patch.object(sys, "argv", args):
                    self.assertEqual(recomp.main(), 0)
                report = json.loads(Path(td, "report.json").read_text())
                self.assertEqual(report.get("adjacent_psq_stores", False), enabled)
                self.assertEqual(report.get("adjacent_psq_store_sites", 0), int(enabled))
                self.assertEqual(report.get("adjacent_psq_loads", False), loads)
                self.assertEqual(report.get("adjacent_psq_load_sites", 0), 2*int(loads))
                self.assertEqual(Path(td, "code_0000.cpp").read_bytes(),
                                 unit(p, False, False, False, enabled, loads)[0].encode())


class AccessTests(unittest.TestCase):
    """Offline check of generated operands against a sparse byte-access model.

    This checks address, source and page semantics. Actual numeric conversions
    and the compiled helper are exercised separately by NativeTests.
    """
    RAM = 0x50000000
    MEM1 = 0xf4000000
    MASK = 0xffffffff

    @staticmethod
    def plan(words, loads=False):
        # Decode only the operand syntax the emitter uses for a register base.
        text = emit([*words, 0x4200fff8], not loads, loads)  # bdnz to the first instruction
        kind = "loads" if loads else "stores"
        match = re.search(rf"ppc::adjacent_psq_{kind}<(true|false)>\(c, m, "
                          r"\(c\.r\[(\d+)\] ([-+]) (\d+)u\), (\d+), (\d+)\);", text)
        if not match:
            raise AssertionError("missing paired transfer")
        desc, base, sign, offset, first, second = match.groups()
        return text, (desc == "true", int(base), int(sign+offset), int(first), int(second))

    def trace(self, stores, q, limit):
        # Each lane writes a distinct token. Record mapping order separately
        # because a second-lane fault need not roll back the first write.
        width = {0: 4, 4: 1, 5: 2, 6: 1, 7: 2}.get(q & 7)
        mapped, dirty, writes = [], {0: 4, 1: 4}, {}
        if width is None:
            return mapped, dirty, writes, ("invalid", q)
        for ea, reg in stores:
            for lane in range(2):
                at = (ea + lane*width) & self.MASK
                if at + width > self.RAM:
                    mapped.append((at, width))
                    if at < self.MEM1 or at+width > self.MEM1+limit:
                        return mapped, dirty, writes, ("fault", at)
                    at = self.RAM + at-self.MEM1
                for i in range(width):
                    writes[at+i] = (reg, lane, i)
                    dirty[(at+i)//4096] = 1
        return mapped, dirty, writes, None

    def test_load_destinations_on_partial_mappings_and_wrap(self):
        # Tokens represent byte ranges of each lane. On a lane-two fault the
        # first lane must remain uncommitted, even when reusing a destination.
        def outcomes(pairs, width, limit):
            registers, calls = {}, []
            for ea, reg in pairs:
                lanes = []
                for i in range(2):
                    at = (ea+i*width) & self.MASK
                    if at+width > self.RAM:
                        calls.append((at, width))
                        if at < self.MEM1 or at+width > self.MEM1+limit:
                            return registers, calls, at
                    lanes.append((at, width))
                registers[reg] = lanes
            return registers, calls, None
        for d in (-2048, -4, 0, 2039):
            for desc in (False, True):
                for dest in (3, 31):
                    offsets = (d+8, d) if desc else (d, d+8)
                    text, (reverse, base, offset, a, b) = self.plan(
                        [load(offsets[0]), load(offsets[1], dest)], True)
                    self.assertEqual((base, reverse), (9, desc))
                    self.assertEqual(text.count("ppc::backedge(c);"), 1)
                    self.assertLess(text.index("adjacent_psq_loads<"), text.index("--c.ctr"))
                    for target in (4093, self.RAM-16, self.RAM-12, self.MEM1, 0xfffffff8, 0xfffffffc):
                        ra = (target-d) & self.MASK
                        low = (ra+offset) & self.MASK
                        addresses = (low, (low+8) & self.MASK)
                        for width in (1, 2, 4):
                            for limit in (0, 4, 8, 10, 12, 15, 16):
                                expected = outcomes([((ra+x) & self.MASK, reg)
                                                     for x,reg in zip(offsets, (3,dest))], width, limit)
                                actual = outcomes([(addresses[reverse], a), (addresses[not reverse], b)],
                                                  width, limit)
                                self.assertEqual(actual, expected)

    def test_generated_addresses_pages_fallback_and_poll_order(self):
        # Compare guest operands with the call emitted by the optimizer.
        # Include a second-store page split, end of RAM, partial mappings
        # and wrapping where only the descending order can commit a word.
        cases = [(ea, 0, 0) for ea in range(4080, 4098)]
        cases += [(self.RAM-n, 0, 0) for n in range(17)]
        cases += [(self.MEM1, 0, n) for n in range(17)]
        cases += [(ea, q, 16) for ea in (4093, self.MEM1, 0xfffffff8, 0xfffffffc)
                  for q in (*range(8), 0xfffffff8)]
        for d in (-2048, -4, 0, 2039):
            for reverse in (False, True):
                for reg in (3, 31):
                    offsets = (d+8, d) if reverse else (d, d+8)
                    words = [store(offsets[0]), store(offsets[1], reg)]
                    text, (desc, base, offset, r1, r2) = self.plan(words)
                    self.assertEqual(base, 9)
                    self.assertEqual(text.count("ppc::backedge(c);"), 1)
                    self.assertEqual(text.count("--c.ctr"), 1)
                    self.assertLess(text.index("adjacent_psq_stores<"), text.index("--c.ctr"))
                    self.assertNotIn("ppc::psq_store(", text)
                    for ea, q, limit in cases:
                        ra = (ea-d) & self.MASK
                        expected = self.trace([((ra+x) & self.MASK, f)
                                               for x, f in zip(offsets, (3, reg))], q, limit)
                        low = (ra+offset) & self.MASK
                        high = (low+8) & self.MASK
                        if q & 7 or low > self.RAM-16:
                            actual = self.trace([(high if desc else low, r1),
                                                 (low if desc else high, r2)], q, limit)
                        else:
                            regs = (r2, r1) if desc else (r1, r2)
                            writes = {low+i: (regs[i//8], i//4 % 2, i % 4) for i in range(16)}
                            dirty = {0: 4, 1: 4, low >> 12: 1, (low+15) >> 12: 1}
                            actual = [], dirty, writes, None
                        self.assertEqual(actual, expected, (ea, q, limit, d, reverse, reg))


class NativeTests(unittest.TestCase):
    @unittest.skipUnless(shutil.which("clang++"), "put clang++ on PATH for the native differential")
    def test_differential(self):
        self.differential(store, "adjacent_psq.cpp")

    @unittest.skipUnless(shutil.which("clang++"), "put clang++ on PATH for the native differential")
    def test_loads(self):
        self.differential(load, "adjacent_psq_load.cpp")

    def differential(self, op, harness):
        with tempfile.TemporaryDirectory() as td:
            source = Path(td, "adjacent.cpp")
            binary = source.with_suffix(".exe" if os.name == "nt" else ".bin")
            variants = {
                "up": [op(-4), op(4, 31)],
                "down": [op(4), op(-4, 31)],
                "same": [op(-4), op(4)],
                "zero": [op(9, 3, 0), op(1, 31, 0)],
                "loop": [op(-4), op(4, 31), 0x4200fff8],
            }
            generated = []
            for name, words in variants.items():
                for enabled, prefix in ((False, "scalar_"), (True, "fused_")):
                    generated.append(emit(words, enabled and op is store,
                                          enabled and op is load).replace("f_00000000", prefix+name))
            source.write_text("\n".join(generated) + Path(__file__).with_name(harness).read_text())
            opts = dict(cwd=td, timeout=90, check=True, stdin=subprocess.DEVNULL,
                        creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0) |
                                      getattr(subprocess, "IDLE_PRIORITY_CLASS", 0),
                        env=dict(os.environ, TEMP=td, TMP=td, TMPDIR=td))
            subprocess.run(["clang++", "-std=c++20", "-O3", "-fno-strict-aliasing", "-ffp-contract=off",
                            "-DS4_COUNT_ADJACENT_PSQ", "-I", ROOT / "runtime/ppc", source,
                            ROOT / "runtime/ppc/ppc_runtime.cpp", "-o", binary], **opts)
            subprocess.run([binary], **opts)


if __name__ == "__main__":
    unittest.main()
