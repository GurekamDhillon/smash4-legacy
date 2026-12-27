// Random surfaces, textures and state through our GX2 functions and through Cemu's: every byte they fill in
// and every register value they send must be the same.   compare <rounds>     SPDX-License-Identifier: GPL-3.0-or-later
#include "../../runtime/gfx/aperture.h"
#include "../../runtime/gfx/commands.h"
#include "../../runtime/gfx/surface.h"
#include "../../runtime/os/os.h"
#include "../../runtime/state/save.h"
#include "reference.h"
#include <cstdio>
#include <cstdlib>
#include <map>
static uint64_t seed = 1;
static uint32_t rnd() { seed = seed * 6364136223846793005ull + 1442695040888963407ull; return (uint32_t)(seed >> 33); }
static uint32_t below(uint32_t n) { return rnd() % n; }
static const uint32_t formats[] = {1, 2, 0xB, 7, 0x1A, 5, 0xF, 0x1F, 8, 0xA, 0xC, 0x11, 0x1B, 0x19, 0x31, 0x32, 0x33, 0x34, 0x35, 0x101, 0x107, 0x11A, 0x105, 0x10F, 0x11F, 0x10D, 0x11D, 0x122, 0x11B, 0x119,
  0x201, 0x207, 0x21A, 0x205, 0x20F, 0x21F, 0x219, 0x234, 0x235, 0x301, 0x307, 0x31A, 0x305, 0x30F, 0x31F, 0x30D, 0x31D, 0x322, 0x319, 0x41A, 0x431, 0x432, 0x433, 0x80E, 0x81E, 0x823, 0x806, 0x810, 0x820, 0x816, 0x811, 0x81C};
constexpr uint32_t OURS = 0x10000000, THEIRS = 0x20000000, STACK = 0x30000000;
static ppc::Context c;
static std::vector<uint32_t> sent;
static void take(const uint32_t* w, size_t n) { sent.insert(sent.end(), w + 1, w + n); }
static uint32_t call(const char* name, std::vector<uint32_t> a, const float* f = nullptr) {
  for (size_t i = 0; i < a.size(); ++i) if (i < 8) c.r[3 + i] = a[i]; else os::wr32(STACK + 8 + (uint32_t)(i - 8) * 4, a[i]);
  if (f) for (int i = 0; i < 8; ++i) c.f[i + 1].ps0 = f[i];
  c.r[1] = STACK;
  const ppc::Fn fn = os::function("gx2", name);
  if (!fn) { printf("not written: %s\n", name); exit(1); }
  fn(c, ppc::g_memory);
  return c.r[3];
}
static uint8_t* host(uint32_t a) { return ppc::g_memory + a; }
static uint64_t done, wrong; static std::map<std::string, uint64_t> where, bad;
static void check(const std::string& what, bool same, const std::string& more = "") { ++done; ++where[what]; if (!same) { ++wrong; if (++bad[what] <= 2) printf("DIFFERENT %s %s\n", what.c_str(), more.c_str()); } }
static std::string words(uint32_t a, int n) { std::string s; char t[16]; for (int i = 0; i < n; ++i) { snprintf(t, sizeof t, " %X", os::rd32(a + i * 4)); s += t; } return s; }
static uint32_t size() { switch (below(4)) { case 0: return 1 + below(20); case 1: return 1u << below(12); case 2: return 1 + below(2000); default: return 8 * (1 + below(256)); } }
static void surface_at(uint32_t at, bool any_aa) {
  const uint32_t dim = below(8), aa = any_aa && dim >= 6 ? below(4) : 0, format = formats[below(sizeof formats / 4)], mode = below(3) ? below(16) : below(8) || dim >= 6 ? 0 : 16;   // Cemu gives multisampled "packed lines" no size at all
  const uint32_t v[29] = {dim, size(), size(), dim == 3 ? 6 * (1 + below(3)) : 1 + below(70), below(14), format, aa, below(16), 0, rnd() & ~255u, 0, below(3) ? rnd() & ~255u : 0, mode, below(2) ? below(8) << 8 : 0};
  for (int i = 0; i < 29; ++i) os::wr32(at + i * 4, v[i]);
  if (v[1] * v[2] > 200000) os::wr32(at + 12, dim == 3 ? 6 : 1 + below(6));   // more than the console's memory overflows in Cemu
}
static uint64_t placed, unplaced; static bool tiles[16];
struct State { int which; const char* init; const char* set_reg; const char* set; int args, floats, bytes; };
int main(int argc, char** argv) {
  const uint32_t rounds = argc > 1 ? (uint32_t)atoi(argv[1]) : 100000;
  if (!state::init()) return 2;
  gfx::sink = take; ref_memory_at(ppc::g_memory);
  auto both = [](uint32_t bytes) { memcpy(host(THEIRS), host(OURS), bytes); };
  auto same = [](uint32_t bytes) { return !memcmp(host(OURS), host(THEIRS), bytes); };
  static const State states[] = {
    {10, "GX2InitAlphaTestReg", "GX2SetAlphaTestReg", "GX2SetAlphaTest", 2, 1, 8}, {11, "GX2InitBlendConstantColorReg", "GX2SetBlendConstantColorReg", "GX2SetBlendConstantColor", 0, 4, 16},
    {12, "GX2InitBlendControlReg", nullptr, nullptr, 8, 0, 8}, {13, "GX2InitColorControlReg", "GX2SetColorControlReg", "GX2SetColorControl", 4, 0, 4},
    {14, "GX2InitDepthStencilControlReg", "GX2SetDepthStencilControlReg", "GX2SetDepthStencilControl", 13, 0, 4}, {15, "GX2InitStencilMaskReg", "GX2SetStencilMaskReg", nullptr, 6, 0, 8},
    {16, "GX2InitPointSizeReg", "GX2SetPointSizeReg", "GX2SetPointSize", 0, 2, 4}, {17, "GX2InitPointLimitsReg", "GX2SetPointLimitsReg", "GX2SetPointLimits", 0, 2, 4},
    {18, "GX2InitPolygonControlReg", "GX2SetPolygonControlReg", "GX2SetPolygonControl", 9, 0, 4}, {19, "GX2InitPolygonOffsetReg", "GX2SetPolygonOffsetReg", "GX2SetPolygonOffset", 0, 5, 20},
    {20, "GX2InitScissorReg", "GX2SetScissorReg", "GX2SetScissor", 4, 0, 8}, {21, "GX2InitViewportReg", "GX2SetViewportReg", "GX2SetViewport", 0, 6, 24},
    {22, nullptr, nullptr, "GX2SetDepthOnlyControl", 3, 0, 0}, {23, nullptr, nullptr, "GX2SetCullOnlyControl", 3, 0, 0}, {24, nullptr, nullptr, "GX2SetTargetChannelMasks", 8, 0, 0},
    {25, nullptr, nullptr, "GX2SetRasterizerClipControlEx", 3, 0, 0}, {26, nullptr, nullptr, "GX2SetPrimitiveRestartIndex", 1, 0, 0}};
  auto sent_same = [](const char* what, uint32_t skip = 0) { const auto r = ref_values(); check(what, std::vector<uint32_t>(sent.begin() + skip, sent.end()) == r); };
  for (uint32_t k = 0; k < rounds; ++k) {
    // one level, asked for directly
    surface_at(OURS, true);
    uint32_t s[9]; for (int i = 0; i < 9; ++i) s[i] = os::rd32(OURS + (const int[]){0, 4, 8, 12, 20, 24, 48, 0, 0}[i]);
    s[7] = below(4) == 0; s[8] = below(4) == 0;
    const uint32_t mip = below(3) ? below(12) : 0;
    const surface::Level l = surface::level({s[0], s[1], s[2], s[3], s[4], s[5], s[6], s[7] != 0, s[8] != 0}, mip);
    uint64_t r[8]; ref_level(s, mip, r);
    const uint64_t m[8] = {l.pitch, l.height, l.depth, l.size, l.mode, l.base_align, l.pitch_align, l.height_align};
    char t[300]; snprintf(t, sizeof t, "dim %u %ux%ux%u format %X aa %u mode %u depth %u screen %u mip %u: ours %llu %llu %llu %llu %llu %llu %llu, theirs %llu %llu %llu %llu %llu %llu %llu", s[0], s[1], s[2], s[3], s[4], s[5], s[6], s[7], s[8], mip,
      (unsigned long long)m[0], (unsigned long long)m[1], (unsigned long long)m[2], (unsigned long long)m[3], (unsigned long long)m[4], (unsigned long long)m[5], (unsigned long long)m[6],
      (unsigned long long)r[0], (unsigned long long)r[1], (unsigned long long)r[2], (unsigned long long)r[3], (unsigned long long)r[4], (unsigned long long)r[5], (unsigned long long)r[6]);
    check("surface level", !memcmp(m, r, sizeof m), t);
    // where its pixels lie. With 2 or 4 bytes also in the order of depth buffers
    if (!s[6 - 1] && s[4] != 0x81 && l.mode < 16) {
      const uint32_t bytes = l.bits / 8;
      const gfx::aperture::Slice at{l.pitch, l.height, bytes, l.mode, below(std::max(1u, l.depth)), below(8), (bytes == 2 || bytes == 4) && below(2), 0};
      if (at.valid(false)) {
        ++placed; tiles[at.mode] = true;
        const gfx::aperture::Addressing where(at);
        const uint64_t before = at.layer / at.thickness() * at.size() * at.thickness();
        for (uint32_t i = 0; i < 40; ++i) {
          const uint32_t x = i < 2 ? i * (at.pitch - 1) : below(at.pitch), y = i < 2 ? i * (at.rows - 1) : below(at.rows);
          const uint32_t a = (uint32_t)before + where.offset(x, y), b = ref_texel({at.mode, l.bits, at.pitch, at.rows, l.depth, at.layer, x, y, at.swizzle, at.depth != 0});
          snprintf(t, sizeof t, "mode %u, %u bits, %ux%u, slice %u of %u, swizzle %u, depth %u, at %u %u: ours %X, theirs %X", at.mode, l.bits, at.pitch, at.rows, at.layer, l.depth, at.swizzle, at.depth, x, y, a, b);
          check(at.depth ? "place of a depth value" : "place of a pixel", a == b, t);
        }
      } else ++unplaced;
    }
    // a whole surface, then the texture made of it
    surface_at(OURS, true); if (below(20) == 0) os::wr32(OURS + 48, 32); if (below(40) == 0) os::wr32(OURS + 20, 0x81);
    const std::string in = words(OURS, 14);
    const uint32_t mip2 = below(4), v[10] = {mip2, below(5), below(3), below(4), rnd() & 0x05050505};
    for (int i = 0; i < 10; ++i) os::wr32(OURS + 0x74 + i * 4, v[i]);
    both(0x9C);
    call("GX2CalcSurfaceSizeAndAlignment", {OURS}); ref_call(0, host(THEIRS), nullptr, nullptr);
    check("GX2CalcSurfaceSizeAndAlignment", same(0x74), in + "\n  ours  " + words(OURS, 29) + "\n  theirs" + words(THEIRS, 29));
    both(0x9C);
    for (uint32_t w = 0; w < 6; ++w) { static const char* const n[] = {"GX2GetSurfaceFormatBits", "GX2SurfaceIsCompressed", "GX2GetSurfaceMipPitch", "GX2GetSurfaceMipSliceSize", "GX2GetSurfaceSwizzleOffset", "GX2GetSurfaceSwizzle"};
      const uint32_t f = os::rd32(OURS + 20), a = w < 2 ? f : below(6); check(n[w], call(n[w], w < 2 ? std::vector<uint32_t>{a} : std::vector<uint32_t>{OURS, a}) == ref_number((int)w, host(THEIRS), a)); }
    { const uint32_t unit = below(18), stage = below(2); call("GX2InitTextureRegs", {OURS}); ref_call(1, host(THEIRS), nullptr, nullptr); check("GX2InitTextureRegs", same(0x9C), words(OURS, 39) + "\n  theirs" + words(THEIRS, 39)); both(0x9C);
      sent.clear(); const char* const name = stage ? "GX2SetPixelTexture" : "GX2SetVertexTexture"; call(name, {OURS, unit}); ref_start(); ref_call(stage ? 27 : 31, host(THEIRS), &unit, nullptr); auto q = ref_values(); std::vector<uint32_t> o(sent.begin() + 1, sent.end()); o[2] >>= 8; o[3] >>= 8; check(name, o == q && sent[0] == (stage << 16 | unit)); }
    // color and depth buffers
    for (int kind = 0; kind < 2; ++kind) {
      do surface_at(OURS, true); while (os::rd32(OURS + 48) == 16);
      call("GX2CalcSurfaceSizeAndAlignment", {OURS});
      os::wr32(OURS + 0x74, kind ? 0 : below(3)); os::wr32(OURS + 0x78, below(4)); os::wr32(OURS + 0x7C, 1 + below(3)); for (uint32_t i = 0x80; i < 0xAC; i += 4) os::wr32(OURS + i, 0);
      both(0xAC);
      call(kind ? "GX2InitDepthBufferRegs" : "GX2InitColorBufferRegs", {OURS}); ref_call(2 + kind, host(THEIRS), nullptr, nullptr);
      check(kind ? "GX2InitDepthBufferRegs" : "GX2InitColorBufferRegs", same(0xAC), words(OURS, 40) + "\n  theirs" + words(THEIRS, 40)); both(0xAC);
      const uint32_t n = below(8); sent.clear(); ref_start(); call(kind ? "GX2SetDepthBuffer" : "GX2SetColorBuffer", {OURS, n}); ref_call(kind ? 30 : 29, host(THEIRS), &n, nullptr);
      sent_same(kind ? "GX2SetDepthBuffer" : "GX2SetColorBuffer", kind ? 0 : 1);
    }
    // samplers
    { uint32_t a[4] = {below(8), below(2)}; call("GX2InitSampler", {OURS, a[0], a[1]}); ref_call(4, host(THEIRS), a, nullptr); check("GX2InitSampler", same(12));
      uint32_t b[4] = {below(2), below(2), below(5)}; call("GX2InitSamplerXYFilter", {OURS, b[0], b[1], b[2]}); ref_call(5, host(THEIRS), b, nullptr); check("GX2InitSamplerXYFilter", same(12));
      uint32_t d[4] = {below(3), below(3)}; call("GX2InitSamplerZMFilter", {OURS, d[0], d[1]}); ref_call(6, host(THEIRS), d, nullptr); check("GX2InitSamplerZMFilter", same(12));
      uint32_t e[4] = {below(8), below(8), below(8)}; call("GX2InitSamplerClamping", {OURS, e[0], e[1], e[2]}); ref_call(8, host(THEIRS), e, nullptr); check("GX2InitSamplerClamping", same(12));
      uint32_t g[4] = {below(4)}; call("GX2InitSamplerBorderType", {OURS, g[0]}); ref_call(9, host(THEIRS), g, nullptr); check("GX2InitSamplerBorderType", same(12));
      const float f[8] = {(float)below(4000) / 200 - 2, (float)below(4000) / 200, (float)below(20000) / 200 - 50}; call("GX2InitSamplerLOD", {OURS}, f); ref_call(7, host(THEIRS), nullptr, f); check("GX2InitSamplerLOD", same(12), words(OURS, 3) + " theirs" + words(THEIRS, 3) + " " + std::to_string(f[0]) + " " + std::to_string(f[1]) + " " + std::to_string(f[2]));
      const uint32_t n = below(18); sent.clear(); ref_start(); call("GX2SetPixelSampler", {OURS, n}); ref_call(28, host(THEIRS), &n, nullptr); sent_same("GX2SetPixelSampler", 1);
      sent.clear(); ref_start(); call("GX2SetVertexSampler", {OURS, n}); ref_call(32, host(THEIRS), &n, nullptr); sent_same("GX2SetVertexSampler", 1);
      static const char* const borders[] = {"GX2SetVertexSamplerBorderColor", "GX2SetPixelSamplerBorderColor", "GX2SetGeometrySamplerBorderColor"};
      const float color[8] = {(float)below(256) / 255, (float)below(256) / 255, (float)below(1000) / 10, -(float)below(1000) / 10};
      for (int i = 0; i < 3; ++i) { sent.clear(); ref_start(); call(borders[i], {n}, color); ref_call(35 + i, host(THEIRS), &n, color); sent_same(borders[i], 1); } }
    { const uint32_t a[2] = {below(3) ? below(256) : rnd(), below(2)}; surface_at(OURS, true); os::wr32(OURS + 0x34, rnd()); both(0x74);
      call("GX2SetSurfaceSwizzle", {OURS, a[0]}); ref_call(33, host(THEIRS), a, nullptr); check("GX2SetSurfaceSwizzle", same(0x74));
      const uint32_t on[2] = {below(2), below(2)}; sent.clear(); ref_start(); call("GX2SetRasterizerClipControl", {on[0], on[1]}); ref_call(34, host(THEIRS), on, nullptr); sent_same("GX2SetRasterizerClipControl"); }
    for (const State& st : states) {
      uint32_t a[13]; float f[8]; std::vector<uint32_t> v;
      for (auto& x : a) x = below(2) ? below(2) : below(8);
      if (st.which == 13) { a[0] = below(256); a[1] = below(256); } if (st.which == 15) for (auto& x : a) x = below(256); if (st.which == 20) for (auto& x : a) x = below(9000); if (st.which == 24) for (auto& x : a) x = below(16); if (st.which == 26) a[0] = rnd();
      if (st.which == 12) for (const int i : {1, 2, 5, 6}) a[i] = below(21);
      if (st.which == 14 || st.which == 22 || st.which == 25) for (const int i : {0, 1, 3, 4}) if (i < st.args) a[i] &= 1;
      if (st.which == 18) a[3] &= 1;
      if (st.which == 18 || st.which == 23) a[0] &= 1;
      for (auto& x : f) x = st.which == 16 || st.which == 17 ? (float)below(100000) / 9 : (float)(int)(below(200000) - 100000) / 77;
      v.push_back(OURS); v.insert(v.end(), a, a + st.args);
      ref_start(); ref_call(st.which, host(THEIRS), a, f);
      if (st.init) { call(st.init, v, f); check(st.init, same(st.bytes), words(OURS, st.bytes / 4) + " theirs" + words(THEIRS, st.bytes / 4)); }
      if (st.set_reg) { sent.clear(); call(st.set_reg, {OURS}); sent_same(st.set_reg); }
      if (st.set) { sent.clear(); v.erase(v.begin()); call(st.set, v, f); sent_same(st.set); }
    }
  }
  std::string modes; for (int i = 0; i < 16; ++i) if (tiles[i]) modes += " " + std::to_string(i);
  printf("pixels of %llu slices looked up, in tile modes%s. %llu slices that we refuse\n", (unsigned long long)placed, modes.c_str(), (unsigned long long)unplaced);
  for (auto& [n, k] : where) if (bad.contains(n)) printf("  %s: %llu of %llu different\n", n.c_str(), (unsigned long long)bad[n], (unsigned long long)k);
  printf("%zu functions, %llu comparisons, %llu different\n%s\n", where.size(), (unsigned long long)done, (unsigned long long)wrong, wrong ? "FAILED" : "PASS: identical to Cemu's results");
  return wrong != 0;
}
