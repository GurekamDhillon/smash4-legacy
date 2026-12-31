"""Check generated in-place reverse loops with simulated locked-cache banks."""
# SPDX-License-Identifier: GPL-3.0-or-later
from pathlib import Path
import os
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


def loop(base=13, scratch=6, count=4):
    return [33 << 26 | scratch << 21 | base << 16 | 4,
            13 << 26 | count << 21 | count << 16 | 65535,
            31 << 26 | scratch << 21 | base << 11 | 662 << 1,
            16 << 26 | 4 << 21 | 2 << 16 | 0xfff4]


def emit(words, mode):
    p = SimpleNamespace(start=[0], end=[4*(len(words)+1)], entries={}, switch={},
                        longjmp=set(), setjmp=set(), is_start=set(),
                        branch_target=lambda a, w: decode(a, w).branch_target,
                        rpx=SimpleNamespace(words={0: [*words, 0x4E800020]}, import_at={},
                                            code_section=lambda _: SimpleNamespace(addr=0)))
    with tempfile.TemporaryDirectory() as temp, patch.object(recomp, "out_dir", Path(temp)), \
            patch.object(recomp, "program", p):
        name, _, bad, *_ = recomp._write_file((0, 0, 1, False, False, mode))
        assert not bad
        return Path(temp, name).read_text()


class ReverseWords(unittest.TestCase):
    def test_pattern(self):
        self.assertNotIn("reverse_lc_prefix", emit(loop(), False))
        self.assertIn("reverse_lc_prefix(c, c.r[13], c.r[4])", emit(loop(), True))
        self.assertIn("reverse_lc_prefix", emit(loop(scratch=0), True))
        self.assertIn("reverse_lc_prefix", emit(loop(count=0), True))
        for words in (loop(13, 13, 4), loop(13, 4, 4), loop(13, 6, 13), loop(0, 6, 4)):
            self.assertNotIn("reverse_lc_prefix", emit(words, True))
        for n, bit in ((0, 1), (1, 2), (1, 1 << 16), (2, 1 << 11), (2, 1 << 16),
                       (2, 1 << 21), (3, 1 << 16), (3, 1 << 21), (3, 8)):
            words = loop()
            words[n] ^= bit
            self.assertNotIn("reverse_lc_prefix", emit(words, True))

    @unittest.skipUnless(shutil.which("clang++"), "needs clang++")
    def test_native(self):
        with tempfile.TemporaryDirectory() as td:
            source = Path(td, "test.cpp")
            binary = source.with_suffix(".exe" if os.name == "nt" else ".bin")
            source.write_text(emit(loop(), False).replace("f_00000000", "original") +
                              emit(loop(), True).replace("f_00000000", "batched") + HARNESS)
            opts = dict(cwd=td, timeout=90, check=True, stdin=subprocess.DEVNULL,
                        creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0) |
                                      getattr(subprocess, "BELOW_NORMAL_PRIORITY_CLASS", 0),
                        env=dict(os.environ, TEMP=td, TMP=td, TMPDIR=td))
            subprocess.run(["clang++", "-std=c++20", "-O3", "-fno-strict-aliasing", "-ffp-contract=off",
                            "-I", ROOT / "runtime/ppc", source, "-o", binary], **opts)
            subprocess.run([binary], **opts)


HARNESS = r"""
#include <array>
#include <cassert>
#include <cstdio>
#include <vector>
using namespace ppc;
using Bank = std::array<uint8_t,LC_SIZE>;
struct Memory {
  std::array<Bank,3> banks{};
  std::array<uint8_t,24> dirty{};
  bool operator==(const Memory&) const = default;
};
static Memory ram;
static std::vector<std::pair<Context,Memory>> events;
static unsigned batches;
namespace ppc {
alignas(64) uint8_t g_dirty[PAGE_COUNT];
uint8_t* region(uint32_t ea, uint32_t len, bool write) {
  const uint32_t bank=(ea-LC_BASE)/LC_STEP, off=(ea-LC_BASE)%LC_STEP;
  if (bank>=3 || off>=LC_SIZE || len>LC_SIZE-off) return nullptr;
  if (write)
    for (uint32_t i=off/4096;i<=(off+len-1)/4096;++i) ram.dirty[bank*8+i]=1;
  return ram.banks[bank].data()+off;
}
uint8_t* span(uint32_t ea,uint32_t n,bool write) {
  assert(write && n && n<=4092);
  ++batches;
  return region(ea,n,write);
}
[[noreturn]] void fatal(Context&,const char*,uint32_t ea) { throw ea; }
void loop_poll(Context& c) {
  events.emplace_back(c,ram);
  // Resume with a changed input word. The prefix cannot span this yield.
  if (auto* p=region(c.r[13]+4,4,true)) *p^=0xa5;
}
}
static auto run(Fn fn, unsigned first, unsigned size, unsigned phase) {
  ram={}; batches=0; events.clear();
  for(unsigned i=0;i<3;++i)
    for(unsigned j=0;j<LC_SIZE;++j) ram.banks[i][j]=uint8_t(j*89+(j>>4)+i);
  Context c{};
  c.r[13]=first-4; c.r[4]=size; c.so=1; c.backedges=phase;
  std::array<uint8_t,32> main{};
  try {fn(c,main.data());} catch(uint32_t fault) { c.entry=fault; }
  events.emplace_back(c,ram);
  return events;
}
int main() {
  // Calling the helper outside locked cache must be a complete no-op.
  for (uint32_t first : {0u, RAM_SIZE-4, MEM1_BASE, BUCKET_BASE, LC_BASE-1,
                         LC_BASE+LC_SIZE, LC_BASE+3*LC_STEP, 0xfffffffcu}) {
    Context c{};
    c.r[13]=first-4; c.r[4]=12;
    const auto before=c;
    reverse_lc_prefix(c,c.r[13],c.r[4]);
    assert(!batches && !std::memcmp(&before,&c,sizeof c));
  }
  for (unsigned n : {0u,1u}) {
    Context c{};
    c.r[13]=LC_BASE-4; c.r[4]=n;
    reverse_lc_prefix(c,c.r[13],c.r[4]);
    assert(!batches && c.r[13]==LC_BASE-4 && c.r[4]==n && !c.backedges);
  }
  unsigned tested=0, hits=0;
  for (unsigned bank: {0u,1u,2u})
    for (unsigned off: {0u,1u,4093u,4096u,LC_SIZE-9,LC_SIZE-4,LC_SIZE})
      for (unsigned n: {1u,2u,4u,1023u,1024u,1025u,3073u})
        for (unsigned phase: {0u,1u,1021u,1022u,1023u,0xffffffffu}) {
          auto a=run(original,LC_BASE+LC_STEP*bank+off,n,phase);
          auto b=run(batched,LC_BASE+LC_STEP*bank+off,n,phase);
          assert(a.size()==b.size());
          for(size_t i=0;i<a.size();++i) {
            assert(!std::memcmp(&a[i].first,&b[i].first,sizeof(Context)));
            assert(a[i].second==b[i].second);
          }
          ++tested;
          hits+=batches;
        }
  assert(hits>0);
  std::printf("PASS %u reverse loops including polling, changed inputs, partial faults and dirty pages\n",tested);
}
"""

if __name__ == "__main__":
    unittest.main()
