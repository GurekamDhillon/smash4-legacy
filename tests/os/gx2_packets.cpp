// Standalone packet regression, no GPU or game files.
// clang++ -std=c++20 -O2 -Iruntime/ppc tests/os/gx2_packets.cpp -o gx2check.exe
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../runtime/os/gx2.cpp"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "failed line %d\n", __LINE__); std::exit(1); } } while (0)
namespace os {
static std::array<uint32_t, 32768> ram;
static size_t index_of(uint32_t a) {
  CHECK(a >= LISTS && (a - LISTS) / 4 < ram.size() && !(a & 3));
  return (a - LISTS) / 4;
}
uint32_t rd32(uint32_t a) { return ram[index_of(a)]; }
void wr32(uint32_t a, uint32_t v) { ram[index_of(a)] = v; }
[[noreturn]] void stop(Context&, const char* what) { throw what; }
// Unrelated OS and surface services must never run in a packet test.
uint64_t rd64(uint32_t) { std::abort(); }
void wr64(uint32_t, uint64_t) { std::abort(); }
void fill(Context&, uint32_t, uint8_t, uint32_t) { std::abort(); }
uint32_t call_guest(Context&, uint32_t, uint32_t, uint32_t, uint32_t) { std::abort(); }
uint32_t native(ppc::Fn) { std::abort(); }
uint64_t time_now() { std::abort(); }
uint32_t heap_alloc(Context&, uint32_t, uint32_t, int32_t) { std::abort(); }
void heap_free(Context&, uint32_t, uint32_t) { std::abort(); }
bool make_thread(Context&, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, int, uint32_t) { std::abort(); }
}
namespace sched {
uint32_t resume(uint32_t) { std::abort(); }
int wake(uint32_t, int) { std::abort(); }
uint64_t now() { std::abort(); }
bool wait(uint32_t, uint64_t, uint32_t) { std::abort(); }
}
namespace ppc {
uint8_t* span(uint32_t, uint32_t, bool) { std::abort(); }
}
namespace surface {
Level level(const Shape&, uint32_t) { std::abort(); }
uint32_t bits(uint32_t) { std::abort(); }
Layout layout(Shape, uint32_t, uint32_t, uint32_t) { std::abort(); }
}

int main() {
  using namespace os;
  using namespace gfx;
  Context c{};
  c.core = 2;
  constexpr uint32_t l = LISTS + 32, at = LISTS + 4096;
  using Packet = std::vector<uint32_t>;
  static std::vector<Packet> seen;
  sink = [](const uint32_t* w, size_t n) { seen.emplace_back(w, w + n); };
  put(c, PAD);
  c.r[3] = 123;
  GX2SetPixelShader(c, nullptr);
  c.r[3] = 1;
  c.r[4] = 6;
  c.f[1].ps0 = 0.5;
  GX2SetAlphaTest(c, nullptr);
  wr32(at, 14);
  wr32(at + 4, 0x3f000000);
  c.r[3] = at;
  GX2SetAlphaTestReg(c, nullptr);
  const Packet alpha{head(ALPHA_TEST, 2), 14, 0x3f000000};
  CHECK(seen == std::vector<Packet>({{head(PAD, 0)}, {head(SHADER, 2), 1, 123}, alpha, alpha}));
  seen.clear();
  for (uint32_t stage : {0u, 1u}) {
    const auto set = stage ? GX2SetPixelUniformReg : GX2SetVertexUniformReg;
    for (uint32_t n = 0; n <= 1024; ++n) {
      c.r[3] = 1024 - n;
      c.r[4] = n;
      c.r[5] = at;
      Packet want{head(UNIFORMS, n + 1), (stage << 16) | (1024 - n)};
      for (uint32_t i = 0; i < n; ++i) {
        want.push_back(i * 0xdeadbeefu);
        wr32(at + i * 4, want.back());
      }
      set(c, nullptr);
      CHECK(seen.size() == 1 && seen.front() == want);
      seen.clear();
      // Append over the source itself, first one byte short, then exact.
      wr32(l, at - 4);
      wr32(l + 4, (n + 3) * 4 - 1);
      wr32(l + 8, 1);
      wr32(at - 4, 555);
      wr32(at + (n + 2) * 4, 666);
      try { set(c, nullptr); CHECK(false); }
      catch (const char* why) { CHECK(!std::strcmp(why, "a display list is too small")); }
      CHECK(rd32(l + 8) == 1);
      wr32(l + 4, (n + 3) * 4);
      set(c, nullptr);
      CHECK(seen.empty() && rd32(l + 8) == n + 3);
      CHECK(rd32(at - 4) == 555 && rd32(at + (n + 2) * 4) == 666);
      for (uint32_t i = 0; i < want.size(); ++i) CHECK(rd32(at + 4 * i) == want[i]);
      wr32(l, 0);
    }
    c.r[3] = c.r[4] = c.r[5] = UINT32_MAX;
    set(c, nullptr);
    CHECK(seen.empty());
    c.r[3] = 1;
    for (uint32_t n : {1024u, UINT32_MAX}) {
      c.r[4] = n;
      try { set(c, nullptr); CHECK(false); }
      catch (const char* why) { CHECK(!std::strcmp(why, "uniform registers out of range")); }
    }
  }
  sink = nullptr;
  put(c, PAD);
  CHECK(seen.empty());
  std::puts("GX2 packets OK, both stages, 0..1024 words, sink and overlapping lists");
}
