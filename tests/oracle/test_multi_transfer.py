"""Compare opt-in lmw/stmw with scalar transfers using only synthetic inputs."""
# SPDX-License-Identifier: GPL-3.0-or-later
import os
from pathlib import Path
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
from emit import Emitter


def program(*words):
    return SimpleNamespace(start=[0], end=[4*(len(words)+1)], entries={}, switch={},
                           longjmp=set(), setjmp=set(), is_start=set(),
                           rpx=SimpleNamespace(words={0: [*words, 0x4E800020]}, import_at={},
                                               code_section=lambda _: SimpleNamespace(addr=0)))


def op(code, first, base, offset):
    return code << 26 | first << 21 | base << 16 | (offset & 65535)


class MultiTransfer(unittest.TestCase):
    def test_worker_modes(self):
        guest = program(op(46, 23, 1, -36), op(47, 31, 0, 12))
        with tempfile.TemporaryDirectory() as td, patch.object(recomp, "out_dir", Path(td)), \
                patch.object(recomp, "program", guest):
            for job, batched in [((0, 0, 1, False), False), ((0, 0, 1, False, True), True),
                                 ((0, 0, 1, False, False), False)]:
                name, changed, bad, *_ = recomp._write_file(job)
                self.assertTrue(changed)
                self.assertFalse(bad)
                text = Path(td, name).read_text()
                self.assertEqual("ppc::lmw<23>(c, m, (c.r[1] - 36u));" in text, batched)
                self.assertEqual("ppc::stmw<31>(c, m, 0xCu);" in text, batched)
                self.assertEqual("for (int i = " in text, not batched)
                if not batched:
                    self.assertIn(Emitter(guest).function(0)[0], text)

    def test_proof_and_loop_boundaries(self):
        # lfs f3 then a transfer followed by fmuls f4,f1,f3 and a backedge.
        for code in (46, 47):
            guest = program(48 << 26 | 3 << 21, op(code, 6, 1, 4),
                            59 << 26 | 4 << 21 | 1 << 16 | 3 << 6 | 25 << 1, 0x4BFFFFF4)
            guest.branch_target = lambda addr, word: 0
            for flag in (False, True):
                text, bad = Emitter(guest, widened_single=True, multi_transfer=flag).function(0)
                self.assertFalse(bad)
                self.assertIn("ppc::f25(", text)
                self.assertEqual(text.count("ppc::backedge(c)"), 1)

    @unittest.skipUnless(shutil.which("clang++"), "put clang++ on PATH for native transfers")
    def test_differential(self):
        source = r"""
#include "ppc.h"
#include <array>
#include <cstdlib>

namespace ppc {
alignas(64) uint8_t g_dirty[PAGE_COUNT];
static std::array<uint8_t, 160> extra;
static unsigned limit;
// A short auxiliary mapping also lets the test induce a precise fault
// after some but not all words without allocating the guest address space.
uint8_t* region(uint32_t ea, uint32_t bytes, bool write) {
  const uint32_t at = ea - MEM1_BASE;
  if (at >= limit || bytes > limit - at) return nullptr;
  if (write) g_dirty[RAM_SIZE >> PAGE_SHIFT] = 1;
  return extra.data() + at;
}
[[noreturn]] void fatal(Context&, const char*, uint32_t ea) { throw ea; }
}

using namespace ppc;
using Memory = std::array<uint8_t, 2 << PAGE_SHIFT>;
struct Result {
  Memory ram{};
  decltype(extra) aux{};
  std::array<uint32_t, 32> regs{};
  std::array<uint8_t, 4> marks{};
  uint32_t fault = 0;
  bool operator==(const Result&) const = default;
};

template<unsigned First> Result run(bool batch, bool store_words, uint32_t ea, unsigned mapped) {
  Result result;
  Context c{};
  limit = mapped;
  for (unsigned i = 0; i < result.ram.size(); ++i) result.ram[i] = uint8_t(i*131 + 13);
  for (unsigned i = 0; i < extra.size(); ++i) extra[i] = uint8_t(i*31 + 17);
  for (unsigned i = 0; i < 32; ++i) c.r[i] = (i + 1) * 0x89131Du;
  c.r[First] = ea;  // base register is overwritten on the first load
  c.reserve = 1;
  c.backedges = 1023;
  g_dirty[0] = g_dirty[1] = g_dirty[RAM_SIZE >> PAGE_SHIFT] = 0;
  g_dirty[2] = 2;
  auto* m = result.ram.data();
  try {
    if (batch) {
      if (store_words) stmw<First>(c, m, c.r[First]);
      else lmw<First>(c, m, c.r[First]);
    } else {
      for (unsigned i = First; i < 32; ++i, ea += 4) {
        if (store_words) st32(c, m, ea, c.r[i]);
        else c.r[i] = ld32(c, m, ea);
      }
    }
  } catch (uint32_t fault) { result.fault = fault; }
  if (c.reserve != 1 || c.backedges != 1023) std::abort();
  result.aux = extra;
  std::memcpy(result.regs.data(), c.r, sizeof c.r);
  result.marks = {g_dirty[0], g_dirty[1], g_dirty[2], g_dirty[RAM_SIZE >> PAGE_SHIFT]};
  return result;
}

template<unsigned First> void test() {
  constexpr unsigned bytes = 4*(32-First);
  static_assert(multi_in_ram<First>(RAM_SIZE-bytes));
  static_assert(!multi_in_ram<First>(RAM_SIZE-bytes+1));
  static_assert(!multi_in_ram<First>(0xFFFFFFFDu));
  for (bool store_words : {false, true}) {
    for (unsigned ea : {0u, 1u, 3u, 4096-bytes, 4097-bytes, 4095u, 4096u, 4099u,
                        8192-bytes, MEM1_BASE+3, RAM_SIZE, 0xFFFFFFFDu}) {
      for (unsigned mapped : {160u, 11u, 0u}) {
        const auto a = run<First>(false, store_words, ea, mapped);
        const auto b = run<First>(true, store_words, ea, mapped);
        if (a != b) std::abort();
        if (ea == MEM1_BASE+3 && mapped == 11 && bytes > 8 && b.fault != ea+8)
          std::abort();
      }
    }
  }
}
int main() {
"""
        source += "".join(f"  test<{i}>();\n" for i in range(32)) + "}\n"
        with tempfile.TemporaryDirectory() as td:
            unit = Path(td, "test.cpp")
            unit.write_text(source)
            binary = Path(td, "test.exe")
            opts = dict(cwd=td, timeout=90, check=True, stdin=subprocess.DEVNULL,
                        creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0) |
                        getattr(subprocess, "BELOW_NORMAL_PRIORITY_CLASS", 0),
                        env=dict(os.environ, TEMP=td, TMP=td, TMPDIR=td))
            subprocess.run(["clang++", "-std=c++20", "-O2", "-fno-strict-aliasing", "-ffp-contract=off",
                            "-I", ROOT / "runtime/ppc", unit, "-o", binary], **opts)
            subprocess.run([binary], **opts)


if __name__ == "__main__":
    unittest.main()
