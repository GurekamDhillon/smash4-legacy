// SPDX-License-Identifier: GPL-3.0-or-later
// Uses the actual OS registry, native guest memory translations and save engine.
// A synthetic descriptor and byte patterns suffice. No game or GPU is used.
#include "../../runtime/gfx/aperture.h"
#include "../../runtime/gfx/scanout.h"
#include "../../runtime/driver/graphics_probe.h"
#include "../../runtime/gfx/surface.h"
#include "../../runtime/os/os.h"
#include "../../runtime/state/save.h"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <vector>

namespace {
constexpr uint32_t DESC = 0x10010000, IMAGE = 0x11000000, MIPS = 0x12000000, HANDLE = DESC + 256, POINTER = HANDLE + 4;
using os::rd32;
using os::wr32;
int checks;
void check(bool ok, const char* message) {
  ++checks;
  if (ok) return;
  std::fprintf(stderr, "FAIL aperture check %d: %s\n", checks, message);
  std::exit(1);
}
void call(const char* name, std::initializer_list<uint32_t> args) {
  ppc::Context c{};
  auto fn = os::function("gx2", name);
  check(fn != nullptr, name);
  int i = 3;
  for (uint32_t arg : args) c.r[i++] = arg;
  fn(c, ppc::g_memory);
}
void surface_at(uint32_t format, uint32_t mode, uint32_t width, uint32_t height, uint32_t slices = 1,
                uint32_t mips = 1, uint32_t swizzle = 0, uint32_t use = 1) {
  const uint32_t desc[] = {slices == 1 ? surface::D2 : surface::D2_ARRAY, width, height, slices, mips, format, 0, use,
                           0, IMAGE, 0, MIPS, mode, swizzle};
  std::memset(ppc::span(DESC, 0x74, true), 0, 0x74);
  for (size_t i = 0; i < std::size(desc); ++i) wr32(DESC + 4 * i, desc[i]);
  call("GX2CalcSurfaceSizeAndAlignment", {DESC});
}
struct Mapping { uint32_t handle, ptr; };
Mapping open(uint32_t mip = 0, uint32_t layer = 0, uint32_t endian = 0, bool success = true) {
  wr32(HANDLE, 0xFFFFFFFF);
  wr32(POINTER, 0xFFFFFFFF);
  call("GX2AllocateTilingApertureEx", {DESC, mip, layer, endian, HANDLE, POINTER});
  Mapping m{rd32(HANDLE), rd32(POINTER)};
  check(success ? m.handle && m.ptr >= ppc::BUCKET_BASE + 0x02800000 && m.ptr < ppc::BUCKET_BASE + ppc::BUCKET_SIZE &&
                  !(m.ptr % 4096) : !m.handle && !m.ptr, "output pair");
  return m;
}
void close(Mapping m) { call("GX2FreeTilingAperture", {m.handle}); }

void layout() {
  // Known coordinates for independent microtile, pipe, bank, rotation and
  // swizzle checks. Do not derive the expected positions with Addressing.
  surface_at(0x1A, 4, 57, 31, 2);
  check(rd32(DESC + 60) == 64 && rd32(DESC + 32) == 16384, "pitch and height padding");
  wr32(IMAGE + 1328, 0x01122334);
  wr32(IMAGE + 5120, 0x42434445);
  wr32(IMAGE + 8192 + 512, 0x00112233);
  auto a = open();
  auto b = open(0, 1);
  check(a.ptr != b.ptr && a.handle != b.handle, "independent mappings");
  check(rd32(a.ptr + (9 * 64 + 20) * 4) == 0x01122334 &&
        rd32(a.ptr + 16 * 64 * 4) == 0x42434445 && rd32(b.ptr) == 0x00112233, "macro, bank and layer");
  wr32(a.ptr + 8 * 4, 0x11112222);
  wr32(a.ptr + 32 * 4, 0x33334444);
  wr32(b.ptr, 0x55667788);
  wr32(DESC + 36, IMAGE + 0x20000); // A descriptor is reusable once mapped.
  close(b);
  close(a);
  check(rd32(IMAGE + 0x300) == 0x11112222 && rd32(IMAGE + 0x800) == 0x33334444 &&
        rd32(IMAGE + 8192 + 512) == 0x55667788, "macro writeback or descriptor lifetime");
  surface_at(0x1A, 4, 64, 32, 1, 1, 0x300);
  wr32(IMAGE + 1584, 0x88776655);
  a = open();
  check(rd32(a.ptr + (9 * 64 + 20) * 4) == 0x88776655, "pipe and bank swizzle");
  close(a);
  surface_at(0x1A, 7, 64, 32, 5);
  wr32(IMAGE + 4096, 0x39393939);
  wr32(IMAGE + 32768 + 512, 0x52525252);
  a = open(0, 2);
  b = open(0, 4);
  check(rd32(a.ptr) == 0x39393939 && rd32(b.ptr) == 0x52525252, "thick group address and rotation");
  close(a);
  close(b);
  open(0, 5, 0, false); // padded slices are not layers

  surface_at(0x1A, 2, 13, 7);
  wr32(IMAGE + 48, 0x12345678);
  a = open();
  check(rd32(a.ptr + (rd32(DESC + 60) + 4) * 4) == 0x12345678, "microtile");
  close(a);
  surface_at(0x11, 2, 16, 8, 1, 1, 0, 4);
  wr32(IMAGE + 8, 0xFEDCABCD);
  a = open();
  check(rd32(a.ptr + 16 * 4) == 0xFEDCABCD, "depth XY interleave");
  close(a);
  surface_at(1, 2, 17, 8);
  *ppc::span(IMAGE, 1, true) = 95;
  a = open();
  check(*ppc::span(a.ptr + 2 * rd32(DESC + 60) + 8, 1, false) == 95, "byte tile aperture");
  close(a);
}
void packed() {
  surface_at(0x31, 16, 17, 13);
  check(rd32(DESC + 60) == 5 && rd32(DESC + 32) == 160, "partial BC blocks");
  wr32(IMAGE + 156, 0xCAFE2211);
  wr32(IMAGE + 160, 0x5E5E5E5E);
  auto a = open();
  check(rd32(a.ptr + 156) == 0xCAFE2211, "last partial block");
  wr32(a.ptr + 156, 0x72657665);
  close(a);
  check(rd32(IMAGE + 156) == 0x72657665 && rd32(IMAGE + 160) == 0x5E5E5E5E, "BC write boundary");

  surface_at(0x1A, 16, 8, 4, 1, 3);
  check(rd32(DESC + 68) == 32, "mip level two offset");
  wr32(MIPS, 0x11223344);
  wr32(MIPS + 32, 0x77665544);
  auto first = open(1);
  auto second = open(2);
  check(rd32(first.ptr) == 0x11223344 && rd32(second.ptr) == 0x77665544, "distinct mips");
  wr32(second.ptr, 0x99999999);
  close(second);
  close(first);
  check(rd32(MIPS) == 0x11223344 && rd32(MIPS + 32) == 0x99999999, "isolated mip writeback");
  for (uint32_t order = 0; order < 4; ++order) {
    constexpr uint32_t expected[] = {0x11223344, 0x22114433, 0x44332211, 0x11223344};
    constexpr uint32_t result[] = {0x55667788, 0x66558877, 0x88776655, 0x55667788};
    wr32(IMAGE, 0x11223344);
    a = open(0, 0, order);
    check(rd32(a.ptr) == expected[order], "endian read");
    wr32(a.ptr, 0x55667788);
    close(a);
    check(rd32(IMAGE) == result[order], "endian write");
  }
}
void faults() {
  surface_at(26, 4, 32, 16);
  open(1, 0, 0, false);
  open(0, 1, 0, false);
  open(0, 0, 4, false);
  for (const auto& field : std::initializer_list<std::array<uint32_t, 2>>{
       {0, 7}, {4, 0}, {8, UINT32_MAX}, {12, 0}, {16, 15}, {20, 0}, {20, 0x81}, {24, 1},
       {32, 2047}, {36, 0}, {36, ppc::RAM_SIZE - 4}, {36, UINT32_MAX}, {36, os::GX2_STATE},
       {36, ppc::BUCKET_BASE + 0x02800000}, {48, 17}, {60, 31}}) {
    const auto old = rd32(DESC + field[0]);
    wr32(DESC + field[0], field[1]);
    open(0, 0, 0, false);
    wr32(DESC + field[0], old);
  }
  surface_at(26, 16, 64, 32, 1, 3);
  wr32(DESC + 68, UINT32_MAX);
  open(2, 0, 0, false);
  wr32(DESC + 68, 128);
  wr32(DESC + 44, UINT32_MAX - 60);
  open(2, 0, 0, false);
  call("GX2AllocateTilingApertureEx", {UINT32_MAX, 0, 0, 0, HANDLE, POINTER});
  check(!rd32(HANDLE) && !rd32(POINTER), "invalid descriptor");
  wr32(POINTER, 1234);
  call("GX2AllocateTilingApertureEx", {DESC, 0, 0, 0, 0, POINTER});
  check(rd32(POINTER) == 1234, "invalid output pair");
  surface_at(26, 4, 4096, 4096);
  open(0, 0, 0, false);
  surface_at(1, 3, 131, 71, 5);
  check(rd32(DESC + 60) == 136, "R8 unpaired column profile");
  open(0, 0, 0, false); // R8 aperture XOR would address the next row.
  surface_at(26, 4, 32, 16);
  std::array<Mapping, 32> slots{};
  for (auto& m : slots) m = open();
  open(0, 0, 0, false);
  close(slots[4]);
  auto replacement = open();
  check(replacement.ptr == slots[4].ptr && replacement.handle != slots[4].handle, "stale identity");
  close(slots[4]);
  open(0, 0, 0, false);
  slots[4] = replacement;
  for (auto m : slots) close(m);
  close({});
}
void rewind() {
  surface_at(26, 4, 64, 32);
  wr32(IMAGE, 42);
  state::save(100);
  auto m = open();
  wr32(m.ptr, 84);
  state::save(101);
  const auto saved = state::hash_memory();
  wr32(m.ptr, 11);
  close(m);
  check(rd32(IMAGE) == 11, "alternate write");
  state::save(102);
  check(state::load(101) && state::hash_memory() == saved && rd32(m.ptr) == 84 && rd32(IMAGE) == 42,
        "restore open mapping");
  close(m);
  check(rd32(IMAGE) == 84, "restored handle writeback");
  check(state::load(100), "rewind allocation");
  auto replay = open();
  check(replay.ptr == m.ptr && replay.handle == m.handle && rd32(replay.ptr) == 42, "serial or scratch leak");
  close(replay);
}
void scan_buffers() {
  constexpr uint32_t base = 0x14000000;
  uint32_t words[9]{};
  check(!os::active_scan(1, words) && !os::active_scan(0, words), "unconfigured screen");
  call("GX2SetTVBuffer", {base, 16, 1, 0x1A, 2});
  check(!os::active_scan(1, words), "short scan allocation");
  call("GX2CalcTVSize", {1, 0x1A, 2, HANDLE, POINTER});
  call("GX2SetTVBuffer", {base, rd32(HANDLE), 1, 0x1A, 2});
  call("GX2GetCurrentScanBuffer", {1, DESC});
  check(os::active_scan(1, words) && words[0] == base && words[0] == rd32(DESC + 36) &&
        words[1] == 640 && words[2] == 480 && words[3] == rd32(DESC + 60) &&
        words[4] == rd32(DESC + 48) && words[5] == rd32(DESC + 52) && words[7] == 0x1A, "active scan metadata");
  driver::GraphicsProbe probe;
  probe.begin_frame();
  const uint32_t mark[9] = {0, 0, 0, 0, 0, 0, 0, 0, 1};
  probe.command(gfx::TO_SCREEN, mark, 9);
  check(probe.marks == 1 && probe.inspected == 1 && !probe.nonzero, "black direct screen");
  wr32(base + 24, 0xA0B0C0D0);
  const auto before = state::hash_memory();
  probe.command(gfx::TO_SCREEN, mark, 9);
  probe.command(gfx::TO_SCREEN, words, 9);
  check(probe.inspected == 3 && probe.nonzero == 2 && probe.varied == 2 &&
        state::hash_memory() == before, "read-only visible scan and explicit source");
  state::save(200);
  call("GX2SwapScanBuffers", {});
  call("GX2GetCurrentScanBuffer", {1, DESC});
  check(os::active_scan(1, words) && words[0] != base && words[0] == rd32(DESC + 36), "next direct scan buffer");
  check(state::load(200) && os::active_scan(1, words) && words[0] == base, "restored scan buffer");

  // A cyclic guest list and a truncated packet must not read out of bounds.
  wr32(DESC, gfx::head(gfx::CALL, 2)); wr32(DESC + 4, DESC); wr32(DESC + 8, 12);
  probe.list(DESC, 12, 1);
  probe.list(DESC, 8, 1);
  probe.list(0xFFFFFFFC, 16, 1);
  check(probe.skipped == 3, "cyclic, truncated and unmapped display lists");
  wr32(DESC, gfx::head(gfx::DRAW, 4)); wr32(DESC + 20, gfx::head(gfx::SWAP, 0));
  probe.list(DESC, 24, 1);
  check(probe.draws == 1 && probe.swaps == 1 && probe.skipped == 3, "guest byte order in display list");
}
void cpu_scanout() {
  check(state::init(), "fresh scanout stream");
  constexpr uint32_t base = 0x14000000;
  static gfx::Scanout out;
  const auto prior = gfx::sink;
  gfx::sink = [](const uint32_t* w, size_t n) { check(out.submit(w, n), "accepted scanout packet"); };
  call("GX2CalcTVSize", {1, 0x1A, 2, HANDLE, POINTER});
  call("GX2SetTVBuffer", {base, rd32(HANDLE), 1, 0x1A, 2});
  call("GX2GetCurrentScanBuffer", {1, DESC});
  check(rd32(DESC + 36) == base, "first scan slot");
  ppc::Context c{};
  c.r[3] = DESC; c.f[1].ps0 = 1.0; c.f[3].ps0 = 0.5; c.f[4].ps0 = 1.0;
  const auto clear = os::function("gx2", "GX2ClearColor");
  check(clear != nullptr, "clear binding");
  const auto before = state::hash_memory();
  clear(c, ppc::g_memory);
  call("GX2MarkScanBufferCopied", {1});
  check(!out.presented(1) && state::hash_memory() == before, "deferred clear leaves guest memory untouched");

  // Resolve an explicit, swizzled source for the other screen. Reuse both
  // the descriptor and the bytes before the swap to test the snapshot.
  surface_at(0x1A, 4, 57, 31, 1, 1, 0x300);
  wr32(DESC + 0x78, 0);
  wr32(IMAGE + 1584, 0x88776655);
  call("GX2CopyColorBufferToScanBuffer", {DESC, 4});
  wr32(IMAGE + 1584, 0);
  wr32(DESC + 36, 0);
  call("GX2SwapScanBuffers", {});
  const auto* tv = out.presented(1);
  const auto* pad = out.presented(4);
  check(tv && tv->width == 640 && tv->height == 480 && tv->rgba.size() == 640 * 480 &&
        tv->rgba.front() == 0xFF0080FF && tv->rgba.back() == 0xFF0080FF && !rd32(base), "RGBA8 direct clear");
  check(pad && pad->width == 57 && pad->height == 31 && pad->rgba.size() == 57 * 31 &&
        pad->rgba[9 * 57 + 20] == 0x88776655, "explicit scan snapshot, cropped pitch and swizzle");
  call("GX2GetCurrentScanBuffer", {1, DESC});
  const auto second = rd32(DESC + 36);
  check(second != base, "rotated scan slot");
  wr32(second + 1328, 0xABCDEF12);
  call("GX2MarkScanBufferCopied", {1});
  call("GX2SwapScanBuffers", {});
  tv = out.presented(1);
  check(tv && tv->rgba[9 * 640 + 20] == 0xABCDEF12 && !out.presented(4), "direct copy without stale GamePad output");
  gfx::sink = prior;

  const uint32_t draw[] = {gfx::head(gfx::DRAW, 4), 4, 3, 0, 1};
  const uint32_t mark[] = {gfx::head(gfx::TO_SCREEN, 9), 0, 0, 0, 0, 0, 0, 0, 0, 1};
  check(!out.submit(draw, 5) && !out.presented(1) && !out.submit(mark, 10), "unresolved draw blocks stale scanout");
  uint32_t copy[] = {gfx::head(gfx::TO_SCREEN, 9), IMAGE, 13, 7, 13, 16, 0, 0, 0x1A, 4};
  const uint32_t swap[] = {gfx::head(gfx::SWAP, 0)};
  wr32(IMAGE + 360, 0x10203040);
  gfx::Scanout linear;
  check(linear.submit(copy, 10) && linear.submit(swap, 1) && linear.presented(4) &&
        linear.presented(4)->rgba.back() == 0x10203040, "packed RGBA8 last pixel");
  check(!gfx::Scanout{}.submit(copy, 9), "truncated copy");
  for (auto [index, invalid] : std::array<std::pair<int, uint32_t>, 6>{{
           {1, UINT32_MAX - 8}, {2, 0}, {4, UINT32_MAX}, {7, 1}, {8, 0x31}, {9, 8}}}) {
    const auto saved = copy[index];
    copy[index] = invalid;
    check(!gfx::Scanout{}.submit(copy, 10), "bad scan source");
    copy[index] = saved;
  }
}
void tiled_words() {
  using namespace gfx::aperture;
  for (uint32_t mode = 2; mode <= 15; ++mode)
    for (uint32_t depth : {0u, 1u})
      for (uint32_t layer : {0u, 3u, 5u}) {
        const Slice s{256, 128, 4, mode, layer, 5, depth, 0};
        check(s.valid(), "tiled word test shape");
        const Addressing layout(s);
        for (uint32_t width : {3u, 251u, 256u}) {
          const uint32_t height = width == 256 ? 128 : 71;
          std::vector<uint8_t> seen(width * height);
          bool equal = true;
          auto compare = [&](size_t n, uint32_t at) {
            if (n >= seen.size() || seen[n]++ || at != layout.offset(n % width, n / width)) equal = false;
          };
          if (depth) layout.words<true>(width, height, compare);
          else layout.words<false>(width, height, compare);
          check(equal && std::find(seen.begin(), seen.end(), 0) == seen.end(), "tiled word offsets and coverage");
        }
      }
}
// The same for elements of every size in every layout
void tiled_blocks() {
  using namespace gfx::aperture;
  unsigned shapes = 0;
  for (uint32_t mode = 0; mode <= 16; ++mode)
    for (uint32_t bytes : {1u, 2u, 4u, 8u, 16u})
      for (uint32_t depth : {0u, 1u})
        for (uint32_t layer : {0u, 3u, 5u}) {
          const Slice s{256, 128, bytes, mode, layer, 5, depth, 0};
          if (!s.valid()) continue;
          ++shapes;
          const Addressing layout(s);
          for (uint32_t width : {3u, 251u, 256u}) {
            const uint32_t height = width == 256 ? 128 : 71;
            std::vector<uint8_t> seen(width * height);
            bool equal = true;
            layout.blocks(width, height, [&](size_t n, uint32_t at) {
              if (n >= seen.size() || seen[n]++ || at != layout.offset(n % width, n / width)) equal = false;
            });
            check(equal && std::find(seen.begin(), seen.end(), 0) == seen.end(), "tiled blocks: offsets and coverage");
          }
        }
  check(shapes > 200, "tiled blocks: enough shapes");
}
void addresses() {
  using namespace gfx::aperture;
  unsigned shapes = 0;
  for (uint32_t mode = 1; mode <= 16; ++mode)
    for (uint32_t format : {1u, 5u, 26u, 28u, 34u, 49u, 51u}) {
      surface::Shape s{surface::D2_ARRAY, 139, 71, 5, format, 0, mode, false, false};
      const auto l = surface::level(s, 0);
      Slice v{l.pitch, l.height, l.bits / 8, l.mode, 0, 5, 0, 0};
      if (!v.valid()) std::fprintf(stderr, "unsupported combination mode %u format %u level %u x %u\n",
                                   mode, format, l.pitch, l.height);
      check(v.valid(), "legal shape rejected");
      std::vector<bool> seen(v.size() * v.thickness() / v.bytes);
      std::vector<uint8_t> source(v.size() * v.thickness()), result(source.size(), 0);
      std::vector<uint8_t> plane(v.size() + 2, 0x4C);
      for (unsigned i = 0; i < source.size(); ++i) source[i] = uint8_t((i * 47) ^ (i >> 7) ^ (i >> 13));
      for (v.layer = 0; v.layer < v.thickness(); ++v.layer) {
        Addressing a(v);
        a.transfer(plane.data() + 1, source.data(), false);
        check(plane.front() == 0x4C && plane.back() == 0x4C, "linear overrun");
        a.transfer(plane.data() + 1, result.data(), true);
        for (unsigned y = 0; y < v.rows; ++y) for (unsigned x = 0; x < v.pitch; ++x) {
          const uint32_t byte = a.offset(x, y);
          check(byte % v.bytes == 0 && byte / v.bytes < seen.size() && !seen[byte / v.bytes], "bad block permutation");
          seen[byte / v.bytes] = true;
        }
      }
      check(source == result, "group transfer changed bytes");
      ++shapes;
    }
  std::printf("%u address layouts\n", shapes);
}
}  // namespace
int main() {
  tiled_words();
  tiled_blocks();
  addresses();
  check(state::init(), "guest memory");
  layout();
  packed();
  faults();
  rewind();
  scan_buffers();
  cpu_scanout();
  std::printf("PASS %d GX2 aperture checks\n", checks);
}
