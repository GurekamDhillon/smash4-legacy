// SPDX-License-Identifier: GPL-3.0-or-later
#include "save.h"
#include "../ppc/mem1_writes.h"
#include "../platform/pages.h"
#include "../sched/scheduler.h"
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <new>
#include <vector>
#ifdef S4_WATCH_PAGE_DIGESTS
#include "../platform/page_watch.h"
#endif

namespace state {
constexpr uint32_t PAGE = 1u << ppc::PAGE_SHIFT;
Stats stats;
static uint8_t* shadow;                            // guest memory as it was at the newest save
// The dirty bitmap stays authoritative until save/load consumes it. The
// portable cache only trusts clean pages. WATCH independently observes
// stores since the last hash. Undo copies bypass the guest store helpers.
enum PageState : uint8_t { Unused, Unhashed, Empty, HasDigest };
static uint8_t* used;                              // any nonzero state counts as used
#ifdef S4_WATCH_PAGE_DIGESTS
static uint8_t* watched;
// Reuse the OS write set for at most seven hash calls
// after a load. Still check every changed page on every call. Count hash
// reads rather than frames so additional validation can only shorten it.
static constexpr unsigned watch_batch = 7;
static unsigned watch_reads_left = 0;
#ifdef S4_TEST_DIGEST_COUNTS
unsigned watch_remaining() { return watch_reads_left; }
#endif
static void* written[ppc::PAGE_COUNT];
static void disable_watch() {
  watch_reads_left = 0;
  watched = nullptr;
  stats.digest_fallback = true;
  std::fputs("Guest write tracking unavailable, using full memory scans.\n", stderr);
#ifdef S4_VERIFY_PAGE_DIGESTS
  std::fflush(stderr);
  std::_Exit(87); // a full scan alone cannot verify the write-tracked path
#endif
}
#endif
#if defined(S4_CACHE_PAGE_DIGESTS) || defined(S4_VERIFY_PAGE_DIGESTS) || defined(S4_WATCH_PAGE_DIGESTS)
struct Digest { uint64_t lane[4]; };
static Digest digests[ppc::PAGE_COUNT];
#endif
struct Save {
  uint64_t frame;
  std::vector<uint8_t> threads;                    // sched::State, then each live stack
  std::vector<uint32_t> pages;                     // pages that changed after this save, before the next...
  std::vector<uint8_t> old;                        // ...and what they held at this save
};
static std::deque<Save> saves;
static std::vector<Save> spare;                    // their memory is used again
static int limit = 16;

// Skip empty cache lines without changing the dirty flags on hash-only reads.
// The final partial group holds the three small per-core memories.
template <bool hashing, typename F> static void visit_pages(F f) {
  constexpr uint32_t width = 64;
  uint32_t i = 0;
  for (; i + width <= ppc::PAGE_COUNT; i += width) {
    uint64_t any = 0;
    for (uint32_t j = 0; j < width; j += 8) {
      uint64_t bits;
      std::memcpy(&bits, ppc::g_dirty + i + j, 8);
      any |= bits;
      if constexpr (hashing) {
        std::memcpy(&bits, used + i + j, 8);
        any |= bits;
      }
    }
    if (!any) continue;
    for (uint32_t p = i; p < i + width; ++p)
      if (ppc::g_dirty[p] || (hashing && used[p])) f(p);
    if constexpr (!hashing) std::memset(ppc::g_dirty + i, 0, width);
  }
  for (; i < ppc::PAGE_COUNT; ++i) {
    if (ppc::g_dirty[i] || (hashing && used[i])) f(i);
    if constexpr (!hashing) ppc::g_dirty[i] = 0;
  }
}
template <typename F> static void each_dirty(F f) { visit_pages<false>(f); }

bool init() {
  // Keep partial allocations for a retry. Never expose the guest block
  // before its shadow and dirty-page metadata have both been allocated.
  if (!used) used = new (std::nothrow) uint8_t[ppc::PAGE_COUNT]();
  if (!used) return false;
  if (!shadow) shadow = static_cast<uint8_t*>(platform::map_pages(ppc::BACKING_SIZE));
  if (!shadow) return false;
#ifdef S4_WATCH_PAGE_DIGESTS
  if (!ppc::g_memory) {
    watched = static_cast<uint8_t*>(platform::map_watched_pages(ppc::BACKING_SIZE));
    ppc::g_memory = watched;
  }
  if (!watched || ppc::g_memory != watched) disable_watch();
#endif
  if (!ppc::g_memory) ppc::g_memory = static_cast<uint8_t*>(platform::map_pages(ppc::BACKING_SIZE));
  if (!ppc::g_memory) return false;
  each_dirty([](uint32_t p) { used[p] = Unhashed; });
  for (uint32_t p = 0; p < ppc::PAGE_COUNT; ++p)
    if (used[p]) { ppc::note_backing_write(p); std::memset(ppc::g_memory + (size_t)p * PAGE, 0, PAGE); std::memset(shadow + (size_t)p * PAGE, 0, PAGE); used[p] = Unused; }
  forget();
  ++memory_epoch;
  sched::init();
  return true;
}
void forget() {
#ifdef S4_WATCH_PAGE_DIGESTS
  // A restore may immediately follow forget(), before another hash.
  // Keep the final read pending so it drains any unmarked writes and
  // repeated short windows cannot keep the same OS write set forever.
  if (watch_reads_left) watch_reads_left = 1;
#endif
  while (!saves.empty()) { spare.push_back(std::move(saves.back())); saves.pop_back(); }
}
void keep(int n) { limit = n; }

static bool has_stack(const sched::Thread& t) { return t.status == sched::Status::Ready || t.status == sched::Status::Waiting; }

static void save_threads(std::vector<uint8_t>& out) {
  const sched::State& s = sched::state();
  const size_t head = offsetof(sched::State, threads) + s.used * sizeof(sched::Thread);
  size_t size = head;
  for (uint32_t i = 0; i < s.used; ++i) if (has_stack(s.threads[i])) size += (uintptr_t)sched::host_stack_top((int)i) - s.threads[i].host_sp;
  out.resize(size);
  std::memcpy(out.data(), &s, head);
  size_t at = head;
  for (uint32_t i = 0; i < s.used; ++i) {
    if (!has_stack(s.threads[i])) continue;
    const size_t n = (uintptr_t)sched::host_stack_top((int)i) - s.threads[i].host_sp;
    std::memcpy(out.data() + at, reinterpret_cast<void*>((uintptr_t)s.threads[i].host_sp), n);
    at += n;
  }
  stats.stack_bytes = size - head;
}

static void load_threads(const std::vector<uint8_t>& in) {
  sched::State& s = sched::state();
  const uint32_t before = s.used;
  std::memcpy(static_cast<void*>(&s), in.data(), offsetof(sched::State, threads));
  size_t at = offsetof(sched::State, threads);
  std::memcpy(static_cast<void*>(s.threads), in.data() + at, s.used * sizeof(sched::Thread));
  at += s.used * sizeof(sched::Thread);
  for (uint32_t i = s.used; i < before; ++i) std::memset(static_cast<void*>(&s.threads[i]), 0, sizeof(sched::Thread));
  for (uint32_t i = 0; i < s.used; ++i) {
    if (!has_stack(s.threads[i])) continue;
    const size_t n = (uintptr_t)sched::host_stack_top((int)i) - s.threads[i].host_sp;
    std::memcpy(reinterpret_cast<void*>((uintptr_t)s.threads[i].host_sp), in.data() + at, n);
    at += n;
  }
}

void save(uint64_t frame) {
  // Replacing the most recent frame must preserve both the history length
  // and the original undo data for its predecessor. New writes can touch
  // pages already recorded in that delta and pages first dirtied now.
  const bool replacing = !saves.empty() && saves.back().frame == frame;
  if (replacing) {
    spare.push_back(std::move(saves.back()));
    saves.pop_back();
  }
  Save* last = saves.empty() ? nullptr : &saves.back();
  // During this synchronous replacement, mark only dirty pages whose
  // predecessor already owns the original bytes. each_dirty clears the
  // temporary marker before any guest execution resumes.
  constexpr uint8_t recorded = 2;
  if (last && replacing) for (uint32_t p : last->pages)
    if (ppc::g_dirty[p]) ppc::g_dirty[p] = recorded;
  if (last && !replacing) { last->pages.clear(); last->old.clear(); }
  stats.pages_saved = 0;
  each_dirty([&](uint32_t p) {
    const size_t at = (size_t)p * PAGE;
    if (last && ppc::g_dirty[p] != recorded) {
      last->pages.push_back(p);
      last->old.insert(last->old.end(), shadow + at, shadow + at + PAGE);
    }
    std::memcpy(shadow + at, ppc::g_memory + at, PAGE);
#ifdef S4_WATCH_PAGE_DIGESTS
    // A capture only reads guest memory. Preserve its most recent digest.
    // Any intervening write invalidates it at the next consume_writes().
    if (used[p] == Unused) used[p] = Unhashed;
#else
    used[p] = Unhashed;
#endif
    ++stats.pages_saved;
  });
  Save s;
  if (!spare.empty()) { s = std::move(spare.back()); spare.pop_back(); }
  s.frame = frame; s.pages.clear(); s.old.clear();
  save_threads(s.threads);
  saves.push_back(std::move(s));
  while ((int)saves.size() > limit) { spare.push_back(std::move(saves.front())); saves.pop_front(); }
}

// Inverse of ppc::region. Adjacent backing pages can straddle a guest
// address gap, particularly between the three CPU locked caches.
static uint32_t guest_address(uint32_t at) {
  static_assert((ppc::RAM_SIZE | ppc::MEM1_SIZE | ppc::BUCKET_SIZE | ppc::LC_SIZE) % PAGE == 0);
  if (at < ppc::RAM_SIZE) return at;
  at -= ppc::RAM_SIZE;
  if (at < ppc::MEM1_SIZE) return ppc::MEM1_BASE + at;
  at -= ppc::MEM1_SIZE;
  if (at < ppc::BUCKET_SIZE) return ppc::BUCKET_BASE + at;
  at -= ppc::BUCKET_SIZE;
  return ppc::LC_BASE + (at / ppc::LC_SIZE) * ppc::LC_STEP + at % ppc::LC_SIZE;
}

bool load(uint64_t frame) { return load(frame, nullptr, nullptr); }

bool load(uint64_t frame, RestoredRange emit, void* userdata) {
  size_t first = 0;
  while (first < saves.size() && saves[first].frame != frame) ++first;
  if (first == saves.size()) return false;
  ++memory_epoch;
  stats.pages_loaded = 0;
  // A delta holds the value BEFORE the first write after its checkpoint.
  // Visit deltas oldest first. The first occurrence is exactly the wanted
  // version, even if later frames and the unsaved head touched the same page.
  // 2 is private to this synchronous restore. each_dirty clears every marker
  // before any guest work resumes. No extra page map or counter rollover.
  constexpr uint8_t restored = 2;
  for (size_t i = first; i+1 < saves.size(); ++i) {
    const Save& s = saves[i];
    for (size_t k = 0; k < s.pages.size(); ++k) {
      const uint32_t p = s.pages[k];
      if (ppc::g_dirty[p] == restored) continue;
      const size_t at = (size_t)p * PAGE;
      std::memcpy(shadow + at, s.old.data() + k * PAGE, PAGE);
      ppc::g_dirty[p] = restored;
    }
  }
  const auto copy_page = [&](uint32_t p) {
    const size_t at = (size_t)p * PAGE;
    ppc::note_backing_write(p);
    std::memcpy(ppc::g_memory + at, shadow + at, PAGE);
    used[p] = Unhashed;
    ++stats.pages_loaded;
  };
  if (!emit) {
    each_dirty(copy_page);
  } else {
    uint32_t start = 0, bytes = 0;
    each_dirty([&](uint32_t p) {
      copy_page(p);
      const uint32_t at = guest_address(p * PAGE);
      if (bytes && start + bytes != at) {
        emit(userdata, start, bytes);
        bytes = 0;
      }
      if (!bytes) start = at;
      bytes += PAGE;
    });
    if (bytes) emit(userdata, start, bytes);
  }
  while (saves.size() > first+1) {
    spare.push_back(std::move(saves.back()));
    saves.pop_back();
  }
  load_threads(saves.back().threads);
#ifdef S4_WATCH_PAGE_DIGESTS
  if (watched && !watch_reads_left) watch_reads_left = watch_batch;  // Never prolong an open interval.
#endif
  return true;
}

#if defined(S4_CACHE_PAGE_DIGESTS) || defined(S4_VERIFY_PAGE_DIGESTS) || defined(S4_WATCH_PAGE_DIGESTS)
#ifdef S4_TEST_DIGEST_COUNTS
uint64_t digest_page_reads;
#endif
static uint64_t hash_cached() {
  uint64_t h = 0;
  visit_pages<true>([&](uint32_t p) {
#ifdef S4_WATCH_PAGE_DIGESTS
    // An Unused page reaches this visitor only through its rollback dirty
    // bit. Cache it immediately without clearing that bit. WATCH invalidates
    // every later store, including those before the first capture.
    constexpr bool cacheable = true;
#else
    const bool cacheable = ppc::g_dirty[p] == 0;
#endif
    if (cacheable && used[p] == Empty) return;
    Digest value;
    if (cacheable && used[p] == HasDigest) {
      value = digests[p];
    } else {
#ifdef S4_TEST_DIGEST_COUNTS
      ++digest_page_reads;
#endif
      value = {{1, 2, 3, 4}};
      uint64_t any = 0;
      const uint8_t* at = ppc::g_memory + (size_t)p * PAGE;
      for (uint32_t i = 0; i < PAGE; i += 32)
        for (int k = 0; k < 4; ++k) { uint64_t x; std::memcpy(&x, at + i + k * 8, 8); any |= x; value.lane[k] = (value.lane[k] ^ x) * 0xFF51AFD7ED558CCDull; value.lane[k] ^= value.lane[k] >> 32; }
      if (cacheable) {
        used[p] = any ? HasDigest : Empty;
        if (any) digests[p] = value;
      }
      if (!any) return;
    }
    for (uint64_t x : value.lane) { h = (h ^ x ^ p) * 0xC4CEB9FE1A85EC53ull; h ^= h >> 29; }
  });
  return h;
}
#endif

#if !defined(S4_CACHE_PAGE_DIGESTS) || defined(S4_VERIFY_PAGE_DIGESTS)
// Independent full scan. In verification builds this checks every used
// or dirty page, including clean pages cached as all zeros.
static bool all_zero(const uint8_t* at) {
  // The digest omits zero pages. Test actual bytes every time, including
  // unmarked writes. Bound the extra scan for pages with nonzero data.
  static_assert(PAGE % 256 == 0);
  uint64_t first;
  std::memcpy(&first, at, 8);
  if (first) return false;
  for (uint32_t i = 0; i < PAGE; i += 256) {
    uint64_t any = 0;
    for (uint32_t j = 0; j < 256; j += 8) {
      uint64_t word;
      std::memcpy(&word, at + i + j, 8);
      any |= word;
    }
    if (any) return false;
  }
  return true;
}

static uint64_t hash_full() {
  uint64_t h = 0;
  visit_pages<true>([&](uint32_t p) {
    uint64_t v[4] = {1, 2, 3, 4};
    const uint8_t* at = ppc::g_memory + (size_t)p * PAGE;
    if (all_zero(at)) return;
    for (uint32_t i = 0; i < PAGE; i += 32)
      for (int k = 0; k < 4; ++k) { uint64_t x; std::memcpy(&x, at + i + k * 8, 8); v[k] = (v[k] ^ x) * 0xFF51AFD7ED558CCDull; v[k] ^= v[k] >> 32; }
    for (uint64_t x : v) { h = (h ^ x ^ p) * 0xC4CEB9FE1A85EC53ull; h ^= h >> 29; }
  });
  return h;
}
#endif

uint64_t hash_memory() {
#ifdef S4_WATCH_PAGE_DIGESTS
  // Keep the same set of used/dirty pages as FULL. The OS only
  // invalidates cached digests. It never clears rollback's dirty bitmap.
  if (watch_reads_left) --watch_reads_left;
  const bool reset = !watch_reads_left;
  if (watched && (watched != ppc::g_memory ||
      !platform::consume_writes<PAGE>(watched, written, reset, [](uint32_t p) {
        if (used[p] != Unused) used[p] = Unhashed;
      }))) disable_watch();
  if (!watched) return hash_full();
#endif
#if defined(S4_VERIFY_PAGE_DIGESTS)
  const auto full = hash_full();
  if (full != hash_cached()) {
    std::fputs("FATAL: cached guest memory digest differs from full scan\n", stderr);
    std::fflush(stderr);
    std::_Exit(86); // fail closed even with NDEBUG, without producing a crash dump
  }
  return full;
#elif defined(S4_CACHE_PAGE_DIGESTS) || defined(S4_WATCH_PAGE_DIGESTS)
  return hash_cached();
#else
  return hash_full();
#endif
}
}  // namespace state
