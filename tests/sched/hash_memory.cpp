// SPDX-License-Identifier: GPL-3.0-or-later
// Run all digest modes and negative controls with python tests/sched/hash_checks.py.
// Standalone differential test. Link runtime/state/save.cpp and runtime/ppc/dispatch.cpp.
// Use -Iruntime/ppc -std=c++20. Build all translation units with the same flags.
// Default: full scan. --bench compares sparse writes against a reference scan.
// -DS4_VERIFY_PAGE_DIGESTS compares both. In that build, --missed-write and
// --missed-zero-write MUST exit 86. Run each negative control separately.
#include "../../runtime/state/save.h"
#include "../../runtime/sched/scheduler.h"
#include "../../runtime/platform/pages.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#endif

namespace {
constexpr uint32_t page = 1u << ppc::PAGE_SHIFT, pages = 4096;
constexpr uint32_t tail = ppc::PAGE_COUNT-1;
void check(bool ok) { if (!ok) { std::fputs("hash_memory check failed\n",stderr); std::exit(1); } }
int allocation, fail_at;
}

// Reserve the guest layout but commit only the test range and segment edges.
namespace platform {
void* map_pages(size_t bytes) {
  if (++allocation == fail_at) return nullptr;
#ifdef _WIN32
  auto* p = static_cast<uint8_t*>(VirtualAlloc(nullptr,bytes,MEM_RESERVE,PAGE_READWRITE));
  check(p && VirtualAlloc(p,pages*page,MEM_COMMIT,PAGE_READWRITE));
  constexpr auto bucket = ppc::RAM_SIZE + ppc::MEM1_SIZE;
  constexpr auto caches = bucket + ppc::BUCKET_SIZE;
  for (auto edge : {ppc::RAM_SIZE,bucket,caches,caches+ppc::LC_SIZE,caches+2*ppc::LC_SIZE})
    check(VirtualAlloc(p+edge-page,2*page,MEM_COMMIT,PAGE_READWRITE));
  check(VirtualAlloc(p+bytes-page,page,MEM_COMMIT,PAGE_READWRITE));
#else
  auto* p = mmap(nullptr,bytes,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
  check(p != MAP_FAILED);
#endif
  return p;
}
}
namespace sched {
State& state() { static State s{}; return s; }
void init() {}
uint8_t* host_stack_top(int) { std::abort(); }
}
namespace ppc {
alignas(64) uint8_t g_dirty[PAGE_COUNT];
[[noreturn]] void fatal(Context&,const char*,uint32_t) { std::abort(); }
}
#ifdef S4_TEST_DIGEST_COUNTS
namespace state { extern uint64_t digest_page_reads; unsigned watch_remaining(); }
#endif

namespace {
// Scan every page in the test's address range, independent of dirty flags and cache.
uint64_t reference(uint32_t count) {
  uint64_t h = 0;
  for (uint32_t n=0; n<=count; ++n) {
    const uint32_t p = n==count ? tail : n;
    uint64_t v[4] = {1,2,3,4}, any = 0;
    for (uint32_t i=0;i<page;i+=32) {
      for (int k=0;k<4;++k) {
        uint64_t x;
        std::memcpy(&x,ppc::g_memory+size_t(p)*page+i+k*8,8);
        any |= x;
        v[k]=(v[k]^x)*0xFF51AFD7ED558CCDull;
        v[k]^=v[k]>>32;
      }
    }
    if (any) for (uint64_t x:v) { h=(h^x^p)*0xC4CEB9FE1A85EC53ull; h^=h>>29; }
  }
  return h;
}
int checked;
void verify() {
  const auto expected=reference(130);
  static std::array<uint8_t,ppc::PAGE_COUNT> flags;
  static std::array<uint8_t,130*page> ram;
  static std::array<uint8_t,page> last;
  std::memcpy(flags.data(),ppc::g_dirty,flags.size());
  std::memcpy(ram.data(),ppc::g_memory,ram.size());
  std::memcpy(last.data(),ppc::g_memory+size_t(tail)*page,page);
  for (int i=0;i<2;++i) {
    check(state::hash_memory()==expected);
    check(!std::memcmp(flags.data(),ppc::g_dirty,flags.size()));
    check(!std::memcmp(ram.data(),ppc::g_memory,ram.size()));
    check(!std::memcmp(last.data(),ppc::g_memory+size_t(tail)*page,page));
  }
  ++checked;
}
int missed_write(bool empty) {
  check(state::init());
  state::keep(2);
  auto* retained=ppc::span(9*page+23,1,true);
  check(retained!=nullptr);
  *retained=empty ? 0 : 37;
  state::save(0);
  verify(); // cache a clean page, including the all-zero fast path
  *retained=91; // deliberately reuse a pointer after capture without a new mark
  check(!ppc::g_dirty[9]);
  const bool stale=state::hash_memory()!=reference(130);
#if defined(S4_WATCH_PAGE_DIGESTS)
  check(!stale);
  std::puts("PASS write watch saw unmarked write to a used page");
#elif defined(S4_VERIFY_PAGE_DIGESTS)
  std::fputs("FAIL: verifier did not stop on the missed write\n",stderr);
  return 1;
#elif defined(S4_CACHE_PAGE_DIGESTS)
  check(stale); // prove the cached path actually ran
  std::puts("PASS negative control: unmarked write reproduced stale cache");
#else
  check(!stale);
  std::puts("PASS full scan saw unmarked write to a used page");
#endif
  return 0;
}
#if defined(S4_WATCH_PAGE_DIGESTS) && defined(S4_TEST_DIGEST_COUNTS)
void reset_window() {
  check(state::init());
  state::keep(2);
  auto* retained=ppc::span(3*page+19,1,true);
  check(retained!=nullptr);
  *retained=7;
  state::save(0);
  verify();
  check(!state::load(1) && state::watch_remaining()==0);
  ppc::Context c{};
  ppc::st8(c,ppc::g_memory,3*page+19,13);
  state::save(1);
  check(state::load(0) && *retained==7 && state::watch_remaining()==7);
  const auto start=state::digest_page_reads;
  for (unsigned i=1; i<=7; ++i) {
    if (i==2) *retained=0;
    if (i==3) check(state::load(0) && state::watch_remaining()==5);
    if (i==4) check(!state::load(1) && state::watch_remaining()==4);
    if (i==6) *retained=91;
    check(state::hash_memory()==reference(130));
    check(state::watch_remaining()==7-i && !ppc::g_dirty[3]);
    // The same touched page remains observable, including reads with no store.
    check(state::digest_page_reads==start+i);
  }
  check(state::hash_memory()==reference(130) && state::digest_page_reads==start+7);
  *retained=41;
  check(state::hash_memory()==reference(130) && state::digest_page_reads==start+8);
  check(state::load(0) && state::watch_remaining()==7);
  *retained=19;
  check(state::hash_memory()==reference(130));
  *retained=23;
  state::forget();
  check(state::watch_remaining()==1);
  verify();
  // A fresh capture can forget its predecessor and restore before the
  // next digest. A new window must never extend the pending OS write set.
  for (unsigned i=0; i<12; ++i) {
    state::forget();
    state::save(0);
    check(state::load(0));
    check(state::watch_remaining()==(i%2 ? 1u : 7u));
    *retained=uint8_t(24+i);
    check(state::hash_memory()==reference(130));
    if (i%2) {
      check(!state::watch_remaining());
      const auto reads=state::digest_page_reads;
      check(state::hash_memory()==reference(130) && state::digest_page_reads==reads);
    }
  }
  check(state::init() && state::watch_remaining()==0 && state::hash_memory()==0);
  std::puts("PASS bounded seven-read write tracking, reentry, failed restore and reset");
}
#endif
void differential() {
  ppc::Context c{};
  check(state::init());
  verify();
  state::keep(8);
  for (unsigned i=0;i<24;++i) {
    const auto f=8*i;
    state::save(f);
    verify();
    for (uint32_t k=1;k<8;++k) {
      ppc::st32(c,ppc::g_memory,64*page-2,k*0x1020304+i);
      ppc::st8(c,ppc::g_memory,ppc::LC_BASE+2*ppc::LC_STEP+ppc::LC_SIZE-1,k);
      std::memset(ppc::span((k*17)*page, page,true),k%2 ? i+1 : 0,page);
      verify();
      ppc::st8(c,ppc::g_memory,64*page-1,37+k);
      verify();
      state::save(f+k);
      verify();
      std::memset(ppc::span(k*page,page,true),0,page);
      state::save(f+k); // replace same-frame capture
      verify();
    }
    ppc::st32(c,ppc::g_memory,17*page,i+3);
    verify();
    check(!state::load(f+8));
    verify();
    check(state::load(f+7)); // dirty undo
    verify();
    check(state::load(f));   // cached clean pages revert through multiple deltas
    verify();
    check(state::hash_memory()==0);
  }
  ppc::st32(c,ppc::g_memory,0,5);
  state::save(200);
  verify();
  state::forget();
  verify();
  ppc::st8(c,ppc::g_memory,100*page,6);
  verify();
  check(state::init());
  verify();
  check(state::hash_memory()==0);
  std::printf("PASS %d differential states, repeated hash and dirty bitmap\n",checked);
}
#if defined(S4_WATCH_PAGE_DIGESTS) || (!defined(S4_CACHE_PAGE_DIGESTS) && !defined(S4_VERIFY_PAGE_DIGESTS))
void first_mark_before_capture() {
  check(state::init());
  state::keep(2);
  state::save(0);
  // OS tracking alone cannot enroll a never-marked page in the hash.
  ppc::g_memory[65*page]=39;
  check(state::hash_memory()==0);
  ppc::g_memory[65*page]=0;
  auto* bytes=ppc::span(64*page,page,true);
  check(bytes!=nullptr);
#ifdef S4_TEST_DIGEST_COUNTS
  const auto before=state::digest_page_reads;
#endif
  for (uint8_t value : {0,19,0,37}) {
    bytes[page-1]=value; // same retained pointer, no new dirty mark
    verify();             // two consecutive hashes, only one fresh page read
    check(ppc::g_dirty[64]==1);
  }
  state::save(1);
  check(!ppc::g_dirty[64] && state::stats.pages_saved==1);
  verify();
#ifdef S4_TEST_DIGEST_COUNTS
  check(state::digest_page_reads-before==4);
#endif
  check(state::load(0) && !bytes[page-1]);
  verify();
  std::puts("PASS first marked page before capture, repeated hashes and undo");
}

void dirty_capture_roundtrip() {
  check(state::init());
  state::keep(3);
  ppc::Context c{};
  constexpr uint32_t addr = 31*page;
  ppc::st8(c,ppc::g_memory,addr,0);
  state::save(0);
  verify();
  ppc::st8(c,ppc::g_memory,addr,19);
  verify(); // hash before the next capture, as on a correction tick
  check(ppc::g_dirty[31]);
  ppc::g_memory[addr]=0; // another write before capture, already marked
  state::save(1);
  check(!ppc::g_dirty[31] && state::hash_memory()==0);
  ppc::st8(c,ppc::g_memory,addr+page-1,71);
  verify();
  state::save(2);
  verify();
  check(state::load(1) && state::hash_memory()==0);
  verify();
}

void unmarked_roundtrip() {
  check(state::init());
  state::keep(2);
  auto* bytes=ppc::span(64*page,page,true);
  check(bytes!=nullptr);
  for (uint8_t original : {0,51}) {
    std::memset(bytes,original,page);
    ppc::g_dirty[64]=1;
    state::save(1);
    // The first unmarked change precedes any hash of the clean snapshot.
    // Returning to that snapshot must not reuse the temporary digest.
    for (uint32_t offset : {page-1,0u,page/2}) {
      bytes[offset]^=0xff;
      verify();
      bytes[offset]^=0xff;
      verify();
      check(!ppc::g_dirty[64]);
    }
  }
  std::puts("PASS unmarked changes before and after the first hash");
}
#endif
// Compare against the pre-rewind snapshots as well as the current memory.
// A cache and an undo chain that agree on the wrong state must still fail.
void distinct_restore() {
  constexpr uint32_t last_word=ppc::LC_BASE+2*ppc::LC_STEP+ppc::LC_SIZE-4;
  check(state::init());
  ppc::Context c{};
  state::keep(8);
  state::save(70);
  for (unsigned i=1;i<=7;++i) {
    ppc::st32(c,ppc::g_memory,page,i);
    ppc::st32(c,ppc::g_memory,(i+1)*page,100+i);
    ppc::st32(c,ppc::g_memory,last_word,1000+i);
    state::save(70+i);
  }
  // A later save and the unsaved head overlap the same two hot pages.
  // Only the head touched page 10. All ten original pages must be recovered.
  ppc::st32(c,ppc::g_memory,page,91);
  ppc::st32(c,ppc::g_memory,last_word,92);
  ppc::st32(c,ppc::g_memory,10*page,93);
  check(state::load(70) && state::stats.pages_loaded==10);
  check(!state::load(71) && !state::load(77));
  check(reference(130)==0 && state::hash_memory()==0);
  for (uint8_t dirty : ppc::g_dirty) check(!dirty);
  check(state::load(70) && !state::stats.pages_loaded);
  ppc::st32(c,ppc::g_memory,page,42);
  state::save(71);
  check(state::load(70) && state::stats.pages_loaded==1);
  check(reference(130)==0 && state::hash_memory()==0);
  std::puts("PASS single copy per restored page, including a dirty tail and unsaved head");
}
void restored_ranges() {
  struct Range {
    uint32_t at, bytes;
    bool operator==(const Range&) const = default;
  };
  struct Log {
    std::array<Range,16> runs{};
    size_t count = 0;
  } log;
  const auto collect = [](void* ctx, uint32_t at, uint32_t bytes) noexcept {
    auto& out = *static_cast<Log*>(ctx);
    check(out.count < out.runs.size());
    out.runs[out.count++] = {at,bytes};
  };
  constexpr auto mem = ppc::MEM1_BASE, bucket = ppc::BUCKET_BASE;
  constexpr auto lc = ppc::LC_BASE, step = ppc::LC_STEP;
  constexpr Range expected[] = {
    {3*page,3*page},{8*page,page},{ppc::RAM_SIZE-page,page},
    {mem,page},{mem+ppc::MEM1_SIZE-page,page},
    {bucket,page},{bucket+ppc::BUCKET_SIZE-page,page},
    {lc,page},{lc+ppc::LC_SIZE-page,page},
    {lc+step,page},{lc+step+ppc::LC_SIZE-page,page},
    {lc+2*step,page},{lc+2*step+ppc::LC_SIZE-page,page}
  };
  check(state::init());
  ppc::Context c{};
  state::keep(8);
  state::save(0);
  for (unsigned i=0;i<7;++i) {
    for (const auto& run : expected) {
      if (run.at==8*page) continue;
      // Write a different member of the contiguous run each frame.
      const auto at=run.at+(i*page)%run.bytes;
      ppc::st8(c,ppc::g_memory,at+page-1,20+i);
    }
    state::save(i+1);
  }
  ppc::st8(c,ppc::g_memory,8*page,0); // dirty head, unchanged bytes
  ppc::st8(c,ppc::g_memory,lc+step,1); // overlaps earlier deltas
  const auto dirty_hash=state::hash_memory();
  check(dirty_hash!=0 && !state::load(8,collect,&log) && !log.count);
  check(state::hash_memory()==dirty_hash);
  check(state::load(0,collect,&log) && log.count==std::size(expected));
  check(std::equal(std::begin(expected),std::end(expected),log.runs.begin()));
  check(state::stats.pages_loaded==std::size(expected)+2 && !state::hash_memory());
  for (const auto& r : expected) {
    auto* data=ppc::span(r.at,r.bytes,false);
    check(data && std::all_of(data,data+r.bytes,[](uint8_t x){ return !x; }));
  }
  log.count=0;
  check(!state::load(1,collect,&log) && !log.count);
  check(state::load(0,collect,&log) && !log.count && !state::stats.pages_loaded);
  ppc::st8(c,ppc::g_memory,mem,33);
  check(state::load(0,nullptr,nullptr) && state::stats.pages_loaded==1 && !state::hash_memory());
  std::puts("PASS coalesced guest restore ranges, six mappings, seven deltas, dirty head and failed restores");
  // Two dirty runs cross scan boundaries. Keep a clean page between
  // them and vary the source delta of each page, including an unsaved head.
  check(state::init());
  for (uint32_t p=62;p<=260;++p)
    ppc::st32(c,ppc::g_memory,p*page,p);
  state::save(0);
  const auto original=state::hash_memory();
  for (uint32_t n=1;n<=8;++n) {
    for (uint32_t p=61+n;p<=260;p+=8) {
      if (p==130) continue;
      ppc::st32(c,ppc::g_memory,p*page,p+n);
      ppc::st32(c,ppc::g_memory,(p+1)*page-4,0x80000000u+n);
    }
    if (n<8) state::save(n);
  }
  check(state::hash_memory()!=original);
  log.count=0;
  check(state::load(0,collect,&log) && log.count==2);
  check(log.runs[0]==Range{62*page,68*page} && log.runs[1]==Range{131*page,130*page});
  check(state::stats.pages_loaded==198 && state::hash_memory()==original);
  for (uint32_t p=62;p<=260;++p) {
    check(!ppc::g_dirty[p] && ppc::ld32(c,ppc::g_memory,p*page)==p);
    check(!ppc::ld32(c,ppc::g_memory,(p+1)*page-4));
  }
  std::puts("PASS long restore runs across bitmap boundaries and a clean gap");
}

void rollback_chain() {
  ppc::Context c{};
  for (unsigned game=1;game<=2;++game) {
    check(state::init());
    state::keep(8);
    check(!state::load(0) && reference(pages)==0 && !state::hash_memory());
    std::array<uint64_t,8> before{};
    std::memset(ppc::span(0,pages*page,true),game,pages*page);
    for (unsigned f=0;f<8;++f) {
      // Overlapping deltas, one page per cache-line group plus a shared
      // cross-page write, with a different value at every checkpoint.
      for (unsigned i=0;i<64;++i)
        ppc::st32(c,ppc::g_memory,(64*i+(i+f)%64)*page,game*1000+f*64+i);
      ppc::st32(c,ppc::g_memory,64*page-1,game*100+f);
      before[f]=reference(pages);
      check(state::hash_memory()==before[f]);
      state::save(f);
      check(state::hash_memory()==before[f]);
    }
    // The first branch undoes seven complete deltas. Rebuild it, then
    // unwind the new branch one checkpoint at a time, loading each twice.
    auto rewind_twice = [&](unsigned f) {
      for (int repeat=0;repeat<2;++repeat) {
        ppc::st32(c,ppc::g_memory,64*page-1,0xdead0000u+repeat);
        check(state::load(f) && !state::load(f+1));
        check(reference(pages)==before[f] && state::hash_memory()==before[f]);
      }
    };
    rewind_twice(0);
    for (unsigned n=1;n<8;++n) {
      ppc::st32(c,ppc::g_memory,n*page,game*17+n);
      state::save(n);
      before[n]=reference(pages);
      check(state::hash_memory()==before[n]);
    }
    for (int f=7;f>=0;--f) rewind_twice(f);
    ppc::st8(c,ppc::g_memory,1,0xff); // rematch with a dirty page
  }
  check(state::init() && reference(pages)==0 && state::hash_memory()==0);
  std::puts("PASS sparse depth-7 rollback, branch, repeated loads and rematch");
}
#if !defined(S4_VERIFY_PAGE_DIGESTS)
void bench(bool dense, unsigned touched = 64) {
  using Clock=std::chrono::steady_clock;
  check(state::init());
  std::memset(ppc::span(0,pages*page,true),dense ? 0x5a : 0,pages*page);
  state::keep(1);
  state::save(0);
  check(reference(pages)==state::hash_memory());
  ppc::Context c{};
  double old[21],actual[21];
  for (unsigned n=0;n<21;++n) {
    for (unsigned i=0;i<touched;++i) ppc::st32(c,ppc::g_memory,((i*61+n)%pages)*page,n+i);
    uint64_t a=0,b=0;
    for (int pass=0;pass<2;++pass) {
      bool full=(n+pass)%2;
      auto begin=Clock::now();
      if (full) a=reference(pages); else b=state::hash_memory();
      (full?old:actual)[n]=std::chrono::duration<double,std::milli>(Clock::now()-begin).count();
    }
    check(a==b);
    state::save(n+1);
  }
  std::sort(old,old+21);
  std::sort(actual,actual+21);
  std::printf("21 pairs, 16 MiB initially %s, %u touched pages per frame: median reference %.4f ms, state %.4f ms\n",
              dense ? "dense" : "zero",touched,old[10],actual[10]);
}
#endif
}
int main(int argc,char** argv) {
  uint8_t* volatile dirty = ppc::g_dirty;  // Check the linked address.
  check(reinterpret_cast<uintptr_t>(dirty) % 64 == 0);
#ifdef S4_WATCH_PAGE_DIGESTS
  if (argc==2 && !std::strcmp(argv[1],"--unwatched")) {
    // A pre-existing allocation cannot acquire tracking after reservation.
    ppc::g_memory = static_cast<uint8_t*>(platform::map_pages(ppc::BACKING_SIZE));
    check(state::init() && state::stats.digest_fallback);
    ppc::Context c{};
    ppc::st8(c,ppc::g_memory,page,17);
    state::save(1);
    verify();
    ppc::g_memory[page] = 38;
    verify();
    std::puts("PASS untracked mapping forced a full scan");
    return 0;
  }
#endif
  if (argc==2 && !std::strcmp(argv[1],"--missed-write")) return missed_write(false);
  if (argc==2 && !std::strcmp(argv[1],"--missed-zero-write")) return missed_write(true);
  fail_at=1;
  check(!state::init() && !ppc::g_memory);
#ifndef S4_WATCH_PAGE_DIGESTS
  fail_at=3;
  check(!state::init() && !ppc::g_memory);
#endif
  fail_at=0;
#ifdef S4_WATCH_PAGE_DIGESTS
  // The watched guest has a separate allocation. Only shadow is mocked.
  check(state::init() && allocation==2);
#else
  check(state::init() && allocation==4);
#endif
#if defined(S4_WATCH_PAGE_DIGESTS) && defined(S4_TEST_DIGEST_COUNTS)
  reset_window();
#endif
  differential();
  distinct_restore();
  restored_ranges();
#if defined(S4_WATCH_PAGE_DIGESTS) || (!defined(S4_CACHE_PAGE_DIGESTS) && !defined(S4_VERIFY_PAGE_DIGESTS))
  first_mark_before_capture();
  unmarked_roundtrip();
  dirty_capture_roundtrip();
#endif
  rollback_chain();
  if (argc==1) return 0;
#if !defined(S4_VERIFY_PAGE_DIGESTS)
  if (argc==2 && !std::strcmp(argv[1],"--bench")) { bench(true); bench(false); return 0; }
  // Larger rotating sets expose rehashing of the preceding capture's pages.
  if (argc==2 && !std::strcmp(argv[1],"--bench-churn")) { bench(true,1536); bench(false,1536); return 0; }
#endif
  std::fputs("Unknown option or --bench in verification mode\n",stderr);
  return 2;
}
