// How long our own side of drawing takes, on a made-up scene the size of a match: 137 draws, eight characters bent by a
// vertex program, a shadow map, a second pass that reads the first, both screens. Then a chain of effects in which every
// step draws over the memory of an earlier one, the way games use the console's fast memory. Nothing here judges the picture.
// Usage: speed [frames]. "ours" is the processor time of the thread that runs the game; the rest of a frame is the card.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../runtime/gfx/draw_bridge.h"
#include "../../runtime/gfx/vulkan_draw.h"
#include "../../runtime/os/os.h"
#include "../../runtime/state/save.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <memory>
#include <tuple>
#ifdef _WIN32
#include <windows.h>
#else
#include <ctime>
#endif

namespace {
using os::wr32;
double ours() {                                          // processor time of this thread, in seconds
#ifdef _WIN32
  FILETIME a, b, kernel, user;
  GetThreadTimes(GetCurrentThread(), &a, &b, &kernel, &user);
  auto part = [](FILETIME f) { return (double)((uint64_t)f.dwHighDateTime << 32 | f.dwLowDateTime) * 1e-7; };
  return part(kernel) + part(user);
#else
  timespec t; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
  return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
#endif
}
uint32_t call(const char* name, std::initializer_list<uint32_t> args = {}, std::initializer_list<double> floats = {}) {
  const auto fn = os::function("gx2", name);
  if (!fn) { std::fprintf(stderr, "no %s\n", name); std::exit(2); }
  ppc::Context c{};
  c.r[1] = 0x10080000;
  unsigned r = 3, f = 1, extra = 0;
  for (auto a : args) { if (r <= 10) c.r[r++] = a; else wr32(c.r[1] + 8 + 4 * extra++, a); }
  for (auto v : floats) c.f[f++].ps0 = v;
  fn(c, ppc::g_memory);
  return c.r[3];
}
void set(uint32_t at, std::initializer_list<uint32_t> words) { for (auto w : words) { wr32(at, w); at += 4; } }
void floats(uint32_t at, std::initializer_list<float> v) { for (auto f : v) { wr32(at, std::bit_cast<uint32_t>(f)); at += 4; } }

constexpr uint32_t BASE = 0x10020000, PROG = BASE + 0x4000, DONE = 40u << 23, END = 1u << 21, XYZW = 0 | 1u << 3 | 2u << 6 | 3u << 9, LAST = 1u << 31;
constexpr uint32_t WIDTH = 1280, HEIGHT = 720, SHADOW = 1024, TEXTURES = 60, MESHES = 60, CORNERS = 900, BONES = 400;
constexpr uint32_t COLOR = BASE, NORMALS = BASE + 0x100, DEPTH = BASE + 0x200, SHADOWS = BASE + 0x300, SCREEN = BASE + 0x400, LIT = BASE + 0x500,
                   TEX = BASE + 0x600, VS = BASE + 0x800, WRITER = BASE + 0xA00, PS = BASE + 0xC00, PS2 = BASE + 0xE00, ATTRS = BASE + 0x1000, FETCH = BASE + 0x1100,
                   VIEW = BASE + 0x1200, SAMP = BASE + 0x1300, TABLE = BASE + 0x1400, STREAMS = BASE + 0x1600, PALETTE = BASE + 0x10000,
                   IMAGES = 0x18000000, PICTURES = 0x1C000000, VERTICES = 0x24000000, STREAM_OUTPUT = 0x28000000;
void code(uint32_t at, uint32_t a, uint32_t b) { set(PROG + at * 8, {ppc::swapped(a), ppc::swapped(b)}); }

uint32_t next_image = IMAGES;
void surface_at(uint32_t at, uint32_t width, uint32_t height, uint32_t format, uint32_t mode, uint32_t use, uint32_t mips = 1, uint32_t image = 0) {
  for (uint32_t i = 0; i < 0x100; i += 4) wr32(at + i, 0);
  set(at, {surface::D2, width, height, 1, mips, format, 0, use, 0, 0, 0, 0, mode});
  set(at + 0x74, {0, 0, 1});
  call("GX2CalcSurfaceSizeAndAlignment", {at});
  const uint32_t size = os::rd32(at + 32), more = os::rd32(at + 40);
  if (!image) { image = next_image; next_image = (next_image + size + more + 0x3FFF) & ~0x1FFFu; }
  wr32(at + 36, image); wr32(at + 44, mips > 1 ? (image + size + 0x1FFF) & ~0x1FFFu : 0);
}
void picture(uint32_t at, uint32_t slot, bool compared = false) {
  // Buffers and textures keep different things in the same place
  const std::array<uint32_t, 8> kept = [&] { std::array<uint32_t, 8> k; for (uint32_t i = 0; i < 8; ++i) k[i] = os::rd32(at + 0x74 + i * 4); return k; }();
  set(at + 0x74, {0, os::rd32(at + 16), 0, 1, 0x00010203});
  call("GX2InitTextureRegs", {at}); call("GX2SetPixelTexture", {at, slot});
  for (uint32_t i = 0; i < 8; ++i) wr32(at + 0x74 + i * 4, kept[i]);
  call("GX2InitSampler", {SAMP, 0, 1});
  if (compared) wr32(SAMP, os::rd32(SAMP) | 3u << 26);
  call("GX2SetPixelSampler", {SAMP, slot});
}
}  // namespace

int main(int argc, char** argv) {
  const int frames = argc > 1 ? std::atoi(argv[1]) : 60;
  if (!state::init()) return 2;
  std::string why;
  std::unique_ptr<gfx::Card> card(gfx::open_vulkan(why));
  if (!card) { std::printf("SKIPPED: %s\n", why.c_str()); return 3; }
  std::printf("drawing on %s\n", card->fault());

  for (uint32_t s : {COLOR, NORMALS, LIT}) { surface_at(s, WIDTH, HEIGHT, 0x1A, 4, 3); call("GX2InitColorBufferRegs", {s}); }
  surface_at(SCREEN, 854, 480, 0x1A, 4, 3); call("GX2InitColorBufferRegs", {SCREEN});
  surface_at(DEPTH, WIDTH, HEIGHT, 0x11, 4, 4); call("GX2InitDepthBufferRegs", {DEPTH});
  surface_at(SHADOWS, SHADOW, SHADOW, 0x80E, 4, 5); call("GX2InitDepthBufferRegs", {SHADOWS});
  std::array<uint32_t, TEXTURES> images;
  next_image = PICTURES;
  for (uint32_t i = 0; i < TEXTURES; ++i) {
    surface_at(TEX, 512, 512, 0x33, 4, 1, 10);
    images[i] = os::rd32(TEX + 36);
    for (uint32_t k = 0; k < 0x58000; k += 4) wr32(images[i] + k, (k + i) * 0x9E3779B9u);
  }
  // Position, normal, color, all floats: 48 bytes a vertex
  for (uint32_t m = 0; m < MESHES; ++m) for (uint32_t v = 0; v < CORNERS; ++v) {
    const uint32_t t = v / 3;                            // small triangles, so that filling them is not what counts
    const float x = float((t * 37 + m * 11) % 200) / 100 - 1 + (v % 3 == 1) * .01f, y = float((t * 53 + m * 7) % 200) / 100 - 1 + (v % 3 == 2) * .01f;
    floats(VERTICES + (m * CORNERS + v) * 48, {x, y, .5f, 1, x, y, 1, 0, x, y, .5f, 1});
  }
  for (uint32_t i = 0; i < 4096; ++i) wr32(PALETTE + i * 4, ppc::swapped(std::bit_cast<uint32_t>(i % 5 ? 0.f : 1.f)));

  // Vertex program: position and color through
  set(VS + 0x0C, {1, 0xFFFFFF05}); set(VS + 0x40, {3, 3, 2, 1}); set(VS + 0xD0, {24, PROG, 0});
  code(0, 0, 19u << 23); code(1, 60 | 1u << 13 | 1u << 15, DONE | XYZW); code(2, 2u << 13 | 3u << 15, DONE | END | XYZW);
  // The writer: 4 fetches from a palette, 120 multiplications and additions, three registers out
  for (uint32_t i = 0; i < 0x134; i += 4) wr32(WRITER + i, os::rd32(VS + i));
  set(WRITER + 0xD0, {(336 - 200) * 8, PROG + 200 * 8, 0}); set(WRITER + 0x110, {1, 48, 0, 0, 0}); set(WRITER + 0x24 + 0xD8, {0, 0});
  code(200, 0, 19u << 23); code(201, 8, 1u << 23 | 3u << 10); code(202, 16, 8u << 26 | 119u << 18);
  code(203, 1u << 15 | 3u << 30, 32u << 23 | END | 2u << 17 | 15u << 12 | 7);
  for (uint32_t i = 0; i < 4; ++i) { code(208 + i * 2, 2u << 5 | 0x82u << 8, (5 + i) | XYZW << 9 | 1u << 21); code(209 + i * 2, i * 16, 0); }
  for (uint32_t i = 0; i < 120; ++i) { const uint32_t k = i % 4; code(216 + i, (1 + i / 4 % 3) | k << 10 | 249u << 13 | (k == 3) << 31, (5 + i / 4 % 4) | k << 10 | 16u << 13 | (1 + i / 4 % 3) << 21 | k << 29); }
  // Pixel programs: three textures and a shadow; and one that reads the finished picture and the normals
  set(PS + 0x10, {1, 5}); set(PS + 0xA4, {32 * 8, PROG + 400 * 8, 0}); set(PS + 0xD0, {4, TABLE}); set(TABLE, {0, 1, 0, 0, 1, 1, 0, 1, 2, 0, 1, 3});
  code(400, 8, 1u << 23 | 3u << 10); code(401, 20, 8u << 26 | 11u << 18); code(402, 0, DONE | END | XYZW);
  for (uint32_t i = 0; i < 4; ++i) { code(408 + i * 2, (i == 3 ? 24u : 16u) | i << 8, (1 + i) | XYZW << 9 | 3u << 28); code(409 + i * 2, 1u << 23 | i << 15 | (i == 3 ? 2u << 29 : 0), 0); }
  for (uint32_t i = 0; i < 12; ++i) { const uint32_t k = i % 4, from = i / 4; code(420 + i, (from ? 0u : 1u) | k << 10 | 252u << 13 | (k == 3) << 31, (from + 2) | (from == 2 ? 0 : k) << 10 | 16u << 13 | k << 29); }
  for (uint32_t i = 0; i < 0xE8; i += 4) wr32(PS2 + i, os::rd32(PS + i));
  set(PS2 + 0xA4, {12 * 8, PROG + 440 * 8, 0}); set(PS2 + 0xD0, {2, TABLE});
  code(440, 4, 1u << 23 | 1u << 10); code(441, 8, 8u << 26 | 3u << 18); code(442, 0, DONE | END | XYZW);
  for (uint32_t i = 0; i < 2; ++i) { code(444 + i * 2, 16 | i << 8, (1 + i) | XYZW << 9 | 3u << 28); code(445 + i * 2, 1u << 23 | i << 15, 0); }
  for (uint32_t k = 0; k < 4; ++k) code(448 + k, 1 | k << 10 | 252u << 13 | (k == 3) << 31, 2 | k << 10 | 16u << 13 | k << 29);
  set(ATTRS, {3, 0, 0, 0x813, 0, 0, 0x00010203, 3, 2, 0, 16, 0x813, 0, 0, 0x00010203, 3, 1, 0, 32, 0x813, 0, 0, 0x00010203, 3});
  call("GX2InitFetchShaderEx", {FETCH, BASE + 0x3000, 3, ATTRS, 0, 0});
  set(ATTRS + 28, {0}); set(ATTRS + 60, {0}); set(ATTRS + 92, {0});
  call("GX2InitFetchShaderEx", {FETCH + 0x40, BASE + 0x3100, 3, ATTRS, 0, 0});

  gfx::DrawBridge bridge;
  bridge.use(card.get());
  bridge.attach();
  const uint32_t swap[] = {gfx::head(gfx::SWAP, 0)};
  auto look = [&](float width, float height) { floats(VIEW, {width / 2, width / 2, -height / 2, height / 2, .5f, .5f}); call("GX2SetViewportReg", {VIEW}); call("GX2SetScissor", {0, 0, (uint32_t)width, (uint32_t)height}); };
  uint32_t draws = 0;
  auto frame = [&](int n) {
    draws = 0;
    call("GX2SetColorControl", {0xCC, 0, 0, 1}); call("GX2SetTargetChannelMasks", {15, 0, 0, 0, 0, 0, 0, 0});
    call("GX2SetFetchShader", {FETCH}); call("GX2SetPixelShader", {PS}); call("GX2SetDepthOnlyControl", {0, 0, 0});
    call("GX2SetVertexUniformBlock", {2, 16384, PALETTE});
    // Characters
    call("GX2SetVertexShader", {WRITER}); call("GX2SetStreamOutEnable", {1}); call("GX2SetRasterizerClipControl", {0, 1});
    for (uint32_t k = 0; k < 8; ++k) {
      const uint32_t info = STREAMS + k * 0x40, out = STREAM_OUTPUT + (k + 8 * (n & 1)) * 0x10000;
      set(info, {0x10000, out, 48, 0, 0, 0, 0, info + 0x20});
      call("GX2SetStreamOutBuffer", {0, info}); call("GX2SetStreamOutContext", {0, info, 1});
      call("GX2SetAttribBuffer", {0, CORNERS * 48, 48, VERTICES + k * CORNERS * 48}); call("GX2DrawEx", {1, BONES, 0, 1}); ++draws;
    }
    call("GX2SetStreamOutEnable", {0}); call("GX2SetRasterizerClipControl", {1, 1}); call("GX2SetVertexShader", {VS});
    auto mesh = [&](uint32_t m) { call("GX2SetAttribBuffer", {0, CORNERS * 48, 48, VERTICES + m % MESHES * CORNERS * 48}); call("GX2DrawEx", {4, CORNERS, 0, 1}); ++draws; };
    auto character = [&](uint32_t k) { call("GX2SetFetchShader", {FETCH + 0x40}); call("GX2SetAttribBuffer", {0, BONES * 48, 48, STREAM_OUTPUT + (k + 8 * (n & 1)) * 0x10000}); call("GX2DrawEx", {4, BONES / 3 * 3, 0, 1}); ++draws; call("GX2SetFetchShader", {FETCH}); };
    // Shadows: depth only
    call("GX2ClearDepthStencilEx", {SHADOWS, 0, 3}, {1}); call("GX2SetDepthBuffer", {SHADOWS}); call("GX2SetDepthOnlyControl", {1, 1, 1});
    call("GX2SetTargetChannelMasks", {0, 0, 0, 0, 0, 0, 0, 0}); call("GX2SetPixelShader", {PS2}); look(SHADOW, SHADOW);
    surface_at(TEX, 512, 512, 0x33, 4, 1, 10, images[0]); picture(TEX, 0); picture(TEX, 1);
    for (uint32_t m = 0; m < 20; ++m) mesh(m);
    for (uint32_t k = 0; k < 8; ++k) character(k);
    // Normals, then the scene
    call("GX2ClearDepthStencilEx", {DEPTH, 0, 3}, {1}); call("GX2SetDepthBuffer", {DEPTH}); call("GX2SetTargetChannelMasks", {15, 0, 0, 0, 0, 0, 0, 0}); look(WIDTH, HEIGHT);
    call("GX2SetColorBuffer", {NORMALS, 0});
    for (uint32_t m = 0; m < 25; ++m) mesh(m + 7);
    call("GX2SetColorBuffer", {COLOR, 0}); call("GX2SetPixelShader", {PS}); call("GX2SetDepthOnlyControl", {1, 1, 3});
    call("GX2Invalidate", {0x22, os::rd32(SHADOWS + 36), os::rd32(SHADOWS + 32)});
    picture(SHADOWS, 3, true);
    for (uint32_t m = 0; m < 66; ++m) {
      for (uint32_t t = 0; t < 3; ++t) { surface_at(TEX, 512, 512, 0x33, 4, 1, 10, images[(m + t * 20) % TEXTURES]); picture(TEX, t); }
      if (m < 8) character(m); else mesh(m);
    }
    // Two passes over the whole picture, one of them for the small screen
    call("GX2SetDepthOnlyControl", {0, 0, 0}); call("GX2SetPixelShader", {PS2});
    for (const auto& [target, w, h] : {std::tuple{LIT, WIDTH, HEIGHT}, std::tuple{SCREEN, 854u, 480u}}) {
      call("GX2SetColorBuffer", {target, 0}); look(float(w), float(h));
      picture(COLOR, 0); picture(NORMALS, 1);
      for (int k = 0; k < 5; ++k) mesh(uint32_t(k));
    }
    call("GX2CopyColorBufferToScanBuffer", {LIT, 1}); call("GX2CopyColorBufferToScanBuffer", {SCREEN, 4});
    gfx::sink(swap, 1);
  };
  for (int i = 0; i < 4; ++i) frame(i);                              // compile the shaders first
  if (bridge.render_error()) { std::printf("BAD stopped at %s\n", bridge.render_error()); return 1; }
  const auto wall = std::chrono::steady_clock::now();
  const double before = ours();
  for (int i = 0; i < frames; ++i) frame(i);
  const double mine = (ours() - before) * 1e3 / frames, all = std::chrono::duration<double>(std::chrono::steady_clock::now() - wall).count() * 1e3 / frames;
  if (bridge.render_error()) { std::printf("BAD stopped at %s\n", bridge.render_error()); return 1; }
  std::printf("%u draws and %u streamed vertices a frame. Ours: %.2f ms. Whole frame: %.1f ms on this card\n", draws, 8 * BONES, mine, all);
  // What going back seven frames costs on top: six played again without a picture, and a next one that looks at every texture
  static gfx::DrawBridge* back = &bridge;
  double followed = 0, after = 0;
  constexpr int times = 5;
  for (int i = 0; i < times; ++i) {
    const auto moment = bridge.moment();
    frame(i);
    const double start = ours();
    bridge.back_to(moment);
    const auto drawing = gfx::sink;
    gfx::sink = [](const uint32_t* w, size_t n) { back->follow(w, n); };
    for (int k = 0; k < 6; ++k) frame(i + k);
    gfx::sink = drawing;
    const double middle = ours();
    frame(i);
    followed += (middle - start) * 1e3 / times; after += (ours() - middle) * 1e3 / times;
  }
  if (bridge.render_error()) { std::printf("BAD stopped at %s\n", bridge.render_error()); return 1; }
  std::printf("Going back: %.2f ms for six frames that are not shown, the game's calls included. The next one takes %.2f ms\n", followed, after);
  // Pictures of the whole screen, half of it and a quarter, with and without signs, in two places that they share with a
  // depth buffer. Each is drawn, read by the next one, and gone when its memory gets the one after that.
  struct Step { uint32_t place, width, height, format; };
  constexpr uint32_t PLACES[] = {0xF4000000, 0xF5000000};
  constexpr Step STEPS[] = {{0, 1920, 1080, 0x219}, {1, 960, 540, 0x219}, {0, 480, 270, 0x219}, {1, 1920, 1080, 0x1A}, {0, 960, 540, 0x1A},
                            {1, 480, 270, 0x219}, {0, 1920, 1080, 0x219}, {1, 1920, 1080, 0x219}, {0, 1920, 1080, 0x1A}, {1, 1920, 1080, 0x1A}};
  auto chain = [&] {
    call("GX2SetFetchShader", {FETCH}); call("GX2SetVertexShader", {VS}); call("GX2SetPixelShader", {PS2}); call("GX2SetTargetChannelMasks", {15, 0, 0, 0, 0, 0, 0, 0});
    call("GX2SetRasterizerClipControl", {1, 1}); call("GX2SetAttribBuffer", {0, CORNERS * 48, 48, VERTICES});
    surface_at(DEPTH, 1920, 1080, 0x11, 4, 4, 1, PLACES[1]); call("GX2InitDepthBufferRegs", {DEPTH}); call("GX2ClearDepthStencilEx", {DEPTH, 0, 3}, {1}); call("GX2SetDepthBuffer", {DEPTH});
    for (size_t i = 0; i < std::size(STEPS); ++i) {
      const auto& s = STEPS[i];
      call("GX2SetDepthOnlyControl", {i == 0, i == 0, 3});
      surface_at(COLOR, s.width, s.height, s.format, 4, 3, 1, PLACES[s.place]); call("GX2InitColorBufferRegs", {COLOR}); call("GX2SetColorBuffer", {COLOR, 0});
      look(float(s.width), float(s.height));
      if (i) for (uint32_t slot = 0; slot < 2; ++slot) picture(TEX, slot);
      else { picture(LIT, 0); picture(LIT, 1); }
      // The first is a scene, the others effects: one triangle over everything
      if (i) call("GX2SetAttribBuffer", {0, 3 * 48, 48, PALETTE + 0x8000});
      call("GX2DrawEx", {4, i ? 3u : 300u, 0, 1});
      surface_at(TEX, s.width, s.height, s.format, 4, 3, 1, PLACES[s.place]);
    }
    // Composite using the same fullscreen triangle as the effects. The bound
    // buffer contains only three vertices, not the initial scene's 300.
    call("GX2SetDepthOnlyControl", {0, 0, 0}); call("GX2SetColorBuffer", {LIT, 0}); look(WIDTH, HEIGHT); picture(TEX, 0); picture(TEX, 1);
    call("GX2DrawEx", {4, 3, 0, 1});
    call("GX2CopyColorBufferToScanBuffer", {LIT, 1});
    gfx::sink(swap, 1);
  };
  surface_at(LIT, WIDTH, HEIGHT, 0x1A, 4, 3); call("GX2InitColorBufferRegs", {LIT});
  floats(PALETTE + 0x8000, {-1, 1, 0, 1, -1, 1, 1, 0, 0, 0, 0, 1, -1, -3, 0, 1, -1, -3, 1, 0, 0, 2, 0, 1, 3, 1, 0, 1, 3, 1, 1, 0, 2, 0, 0, 1});
  for (int i = 0; i < 4; ++i) chain();
  if (bridge.render_error()) { std::printf("BAD stopped at %s\n", bridge.render_error()); return 1; }
  const auto begun = std::chrono::steady_clock::now();
  const double earlier = ours();
  const auto waited = card->spent();
  const int chains = (std::max)(frames / 2, 1);
  for (int i = 0; i < chains; ++i) chain();
  const double reuse = (ours() - earlier) * 1e3 / chains, whole = std::chrono::duration<double>(std::chrono::steady_clock::now() - begun).count() * 1e3 / chains;
  if (bridge.render_error()) { std::printf("BAD stopped at %s\n", bridge.render_error()); return 1; }
  std::printf("Effects that reuse memory: %zu pictures a frame, %.1f of them drawn over as a whole. Ours: %.2f ms, %.2f ms of waiting. Whole frame: %.1f ms on this card\n", std::size(STEPS), double(bridge.scan().covered()) / (chains + 4), reuse, (card->spent().waited - waited.waited + card->spent().back - waited.back) * 1e3 / chains, whole);
#ifdef SPEED_REPORT
  std::printf("%s\n", card->report().c_str());
  for (const auto& [name, n] : bridge.scan().read_back()) std::printf("  back %s: %.2f\n", name.c_str(), double(n) / (frames + 4));
  for (const auto& [name, n] : bridge.scan().streams_here()) std::printf("  stream here, %s: %.2f\n", name.c_str(), double(n) / (frames + 4));
#endif
  bridge.detach();
  return 0;
}
