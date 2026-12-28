// How long our own side of drawing takes, on a made-up match with the weight of a real one. speed.cpp has few and small
// textures, so it does not show what grows with them. Here: about 170 draws, 300 textures in 400 MB of which a frame uses
// some 200, 60 programs, twelve characters bent by a vertex program, vertex buffers of 1 to 4 MB of which each draw uses a
// small part, constants that are written again for every draw and announced with GX2Invalidate, a shadow map, a scene in
// 1920x1080 with signs in ten bits, a mirror that is read in another form than it was drawn in, smaller pictures for a glow
// that share fast memory, textures that the game writes itself, and both screens.
// All of it is invented. The numbers of a match's log (draws, bytes looked at, bytes of data) were the model, nothing else.
//
// Usage: match_speed [frames]. "Ours" is the time inside of DrawBridge::submit, part by part (phases.h). At the end there
// is a sum of both pictures: two versions of the renderer have to agree on it. Nothing else judges them.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../runtime/gfx/draw_bridge.h"
#include "../../runtime/gfx/vulkan_draw.h"
#include "../../runtime/os/os.h"
#include "../../runtime/state/save.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <memory>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#else
#include <ctime>
#endif
#ifdef SPEED_PROFILE
extern "C" void prof_start(); extern "C" void prof_stop();
#else
static void prof_start() {} static void prof_stop() {}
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
void constants(uint32_t at, std::initializer_list<float> v) { for (auto f : v) { wr32(at, ppc::swapped(std::bit_cast<uint32_t>(f))); at += 4; } }   // the chip's byte order
uint32_t rolls = 1;
uint32_t roll(uint32_t below) { rolls = rolls * 1664525u + 1013904223u; return (rolls >> 8) % below; }

constexpr uint32_t BASE = 0x10100000, FETCH = BASE, ATTRS = BASE + 0x400, VIEW = BASE + 0x500, TABLE = BASE + 0x600, SAMP = BASE + 0x700, QUADS = BASE + 0x800, STREAMS = BASE + 0x1000,
                   TARGETS = BASE + 0x2000, SHADERS = BASE + 0x4000, TEXTURES = BASE + 0x20000, PROGRAMS = 0x10200000;
constexpr uint32_t CONSTS = 0x11000000, CAMERA = 0x11F00000, VERTICES = 0x12000000, INDICES = 0x15800000, DYNAMIC = 0x16000000, STREAM_OUTPUT = 0x17000000, PICTURES = 0x18000000, IMAGES = 0x1C000000;
constexpr uint32_t PLACE[] = {0xF4000000, 0xF5000000};                 // the chip's fast memory, used again and again
constexpr uint32_t WIDTH = 1920, HEIGHT = 1080, SHADOW = 1024, IMAGE_COUNT = 300, BUFFERS = 20, MESHES = 160, CHARACTERS = 12, BONES = 1800, WINDOW = 700, CORNERS = 1500, STRIDE = 48, MOVING = 3;
constexpr uint32_t XYZW = 0 | 1u << 3 | 2u << 6 | 3u << 9, DONE = 40u << 23, END = 1u << 21, PLAIN = 0x00010203;

// ---- programs ----
uint32_t next_program = PROGRAMS, next_shader = SHADERS;
struct Code {
  std::vector<std::pair<uint32_t, uint32_t>> words;
  void at(size_t i, uint32_t a, uint32_t b) { if (words.size() <= i) words.resize(i + 1); words[i] = {a, b}; }
  uint32_t bytes() const { return uint32_t(words.size() * 8); }
  uint32_t place() const {
    const uint32_t start = next_program;
    for (size_t i = 0; i < words.size(); ++i) set(start + uint32_t(i) * 8, {ppc::swapped(words[i].first), ppc::swapped(words[i].second)});
    next_program = (next_program + bytes() + 255) & ~255u;
    return start;
  }
  // MULADD: to = a * b + c for the four channels
  void mad(size_t i, uint32_t to, uint32_t a, uint32_t b, uint32_t c) { for (uint32_t k = 0; k < 4; ++k) at(i + k, a | k << 10 | b << 13 | k << 23 | (k == 3) << 31, c | k << 10 | 16u << 13 | to << 21 | k << 29); }
  // The same with one of the chip's fixed numbers for b: 252 is a half, 249 one
  void fixed(size_t i, uint32_t to, uint32_t a, uint32_t b, uint32_t c) { for (uint32_t k = 0; k < 4; ++k) at(i + k, a | k << 10 | b << 13 | (k == 3) << 31, c | k << 10 | 16u << 13 | to << 21 | k << 29); }
};
uint32_t vertex_shader(uint32_t extra, uint32_t streams = 0, bool plain = false) {
  const uint32_t at = next_shader; next_shader += 0x140;
  for (uint32_t i = 0; i < 0x134; i += 4) wr32(at + i, 0);
  Code c;
  c.at(0, 0, 19u << 23);                                               // the fetch program: position, normal, color in registers 1 to 3
  if (streams) {                                                       // four rows from a palette, then arithmetic, and three registers out
    c.at(1, 8, 1u << 23 | 3u << 10); c.at(2, 16, 8u << 26 | (extra * 4 - 1) << 18); c.at(3, 1u << 15 | 3u << 30, 32u << 23 | END | 2u << 17 | 15u << 12 | 7);
    for (uint32_t i = 0; i < 4; ++i) { c.at(8 + i * 2, 2u << 5 | 0x82u << 8, (5 + i) | XYZW << 9 | 1u << 21); c.at(9 + i * 2, i * 16, 0); }
    for (uint32_t i = 0; i < extra; ++i) c.fixed(16 + i * 4, 1 + i % 3, 1 + i % 3, 249, 5 + i % 4);
  } else if (plain) {
    c.at(1, 60 | 1u << 13 | 1u << 15, DONE | XYZW); c.at(2, 2u << 13 | 3u << 15, DONE | END | XYZW);
  } else {                                                             // block 1: where the thing is. Block 0: the camera
    c.at(1, 8 | 1u << 22 | 1u << 30, 8u << 26 | (extra * 4 + 7) << 18); c.at(2, 60 | 1u << 13 | 1u << 15, DONE | XYZW); c.at(3, 2u << 13 | 3u << 15, DONE | END | XYZW);
    c.mad(8, 1, 1, 128, 129);
    c.mad(12, 3, 3, 130, 131);
    for (uint32_t i = 0; i < extra; ++i) c.mad(16 + i * 4, 3, 3, 132 + i % 8, 131);
  }
  const uint32_t program = c.place();
  set(at + 0x0C, {1, 0xFFFFFF05}); set(at + 0x40, {3, 3, 2, 1}); set(at + 0xD0, {c.bytes(), program, 0});
  if (streams) set(at + 0x110, {1, STRIDE, 0, 0, 0});
  return at;
}
// Textures one after another, then a comparison with the shadow map, then constants of block 1. mirror: the last texture is
// a picture that this frame drew, in another form than it was drawn in.
uint32_t pixel_shader(uint32_t textures, bool shadow, uint32_t extra, bool mirror = false) {
  const uint32_t at = next_shader; next_shader += 0x140;
  for (uint32_t i = 0; i < 0xE8; i += 4) wr32(at + i, 0);
  Code c;
  const uint32_t all = textures + shadow, sums = all + extra;
  auto slot = [&](uint32_t i) { return i == textures ? 7u : mirror && i + 1 == textures ? 6u : i; };
  if (all) c.at(0, 8, 1u << 23 | (all - 1) << 10);
  c.at(all ? 1 : 0, 32 | 1u << 22 | 1u << 30, 8u << 26 | (sums * 4 - 1) << 18);
  c.at(all ? 2 : 1, 0, DONE | END | XYZW);
  for (uint32_t i = 0; i < all; ++i) { const bool z = i == textures; c.at(8 + i * 2, (z ? 24u : 16u) | slot(i) << 8, (1 + i) | XYZW << 9 | 3u << 28); c.at(9 + i * 2, 1u << 23 | slot(i) << 15 | (z ? 2u << 29 : 0), 0); }
  for (uint32_t i = 0; i < all; ++i) c.fixed(32 + i * 4, 0, 0, 252, 1 + i);
  for (uint32_t i = 0; i < extra; ++i) c.mad(32 + (all + i) * 4, 0, 0, 128 + i % 12, 129 + i % 12);
  const uint32_t program = c.place(), table = next_program;
  for (uint32_t i = 0; i < all; ++i) set(table + i * 12, {0, 1, slot(i)});
  next_program += 256;
  set(at + 0x10, {1, 5}); set(at + 0xA4, {c.bytes(), program, 0}); set(at + 0xD0, {all, table});
  return at;
}

// ---- pictures ----
uint32_t next_picture = PICTURES;
uint32_t surface_at(uint32_t at, uint32_t width, uint32_t height, uint32_t format, uint32_t use, uint32_t mips, uint32_t image, uint32_t& next) {
  for (uint32_t i = 0; i < 0x100; i += 4) wr32(at + i, 0);
  set(at, {surface::D2, width, height, 1, mips, format, 0, use, 0, 0, 0, 0, 4});
  set(at + 0x74, {0, 0, 1});
  call("GX2CalcSurfaceSizeAndAlignment", {at});
  const uint32_t size = os::rd32(at + 32), more = os::rd32(at + 40);
  if (!image) { image = next; next = (next + size + more + 0x3FFF) & ~0x1FFFu; }
  wr32(at + 36, image); wr32(at + 44, mips > 1 ? (image + size + 0x1FFF) & ~0x1FFFu : 0);
  return ((mips > 1 ? os::rd32(at + 44) - image : size) + more);
}
// Its registers as a texture, in the second half of its place
void as_texture(uint32_t at) {
  for (uint32_t i = 0; i < 0x74; i += 4) wr32(at + 0x100 + i, os::rd32(at + i));
  set(at + 0x100 + 0x74, {0, os::rd32(at + 16), 0, 1, PLAIN});
  call("GX2InitTextureRegs", {at + 0x100});
}
enum Target : uint32_t { SCENE = TARGETS, GLOW1 = TARGETS + 0x200, GLOW2 = TARGETS + 0x400, GLOW3 = TARGETS + 0x600, DEPTH = TARGETS + 0x800, SHADOWS = TARGETS + 0xA00, TV = TARGETS + 0xC00, PAD = TARGETS + 0xE00, NORMALS = TARGETS + 0x1000, MIRROR = TARGETS + 0x1200, MIRROR_AS = TARGETS + 0x1400, GLOW1_AS = TARGETS + 0x1600 };
void color_target(uint32_t at, uint32_t w, uint32_t h, uint32_t format, uint32_t image = 0) { surface_at(at, w, h, format, 3, 1, image, next_picture); call("GX2InitColorBufferRegs", {at}); as_texture(at); }
void depth_target(uint32_t at, uint32_t w, uint32_t h, uint32_t format) { surface_at(at, w, h, format, 5, 1, 0, next_picture); call("GX2InitDepthBufferRegs", {at}); as_texture(at); }
void use(uint32_t at, uint32_t slot, uint32_t sampler = 0) { call("GX2SetPixelTexture", {at, slot}); call("GX2SetPixelSampler", {SAMP + sampler * 12, slot}); }

gfx::DrawBridge* bridge;
double submitting = 0;
void timed(const uint32_t* words, size_t count) {
  const auto start = std::chrono::steady_clock::now();
  bridge->submit(words, count);
  submitting += std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}
struct Mesh { uint32_t buffer, first, indices, corners, vertex, pixel, textures[5], count; };
}  // namespace

int main(int argc, char** argv) {
  const int frames = argc > 1 ? std::atoi(argv[1]) : 40;
  if (!state::init()) return 2;
  std::string why;
  std::unique_ptr<gfx::Card> card(gfx::open_vulkan(why));
  if (!card) { std::printf("SKIPPED: %s\n", why.c_str()); return 3; }
  std::printf("drawing on %s\n", card->fault());

  // Targets. The scene and the glow take turns in fast memory.
  color_target(SCENE, WIDTH, HEIGHT, 0x219, PLACE[0]); color_target(GLOW1, WIDTH / 2, HEIGHT / 2, 0x219, PLACE[1]); color_target(GLOW2, WIDTH / 4, HEIGHT / 4, 0x219, PLACE[0]); color_target(GLOW3, WIDTH / 2, HEIGHT / 2, 0x820, PLACE[1]);
  color_target(TV, WIDTH, HEIGHT, 0x1A); color_target(PAD, 854, 480, 0x1A); color_target(NORMALS, WIDTH, HEIGHT, 0x1A);
  depth_target(DEPTH, WIDTH, HEIGHT, 0x11); depth_target(SHADOWS, SHADOW, SHADOW, 0x80E);

  color_target(MIRROR, WIDTH / 2, HEIGHT / 2, 0x1A);
  surface_at(MIRROR_AS, WIDTH / 2, HEIGHT / 2, 0x19, 3, 1, os::rd32(MIRROR + 36), next_picture); as_texture(MIRROR_AS);
  surface_at(GLOW1_AS, WIDTH / 2, HEIGHT / 2, 0x1A, 3, 1, os::rd32(GLOW1 + 36), next_picture); as_texture(GLOW1_AS);

  // Textures: 34 large ones, and more of every smaller size. A quarter of them is never seen in these frames.
  struct Kind { uint32_t upto, side, format, mips; };
  constexpr Kind KINDS[] = {{34, 2048, 0x33, 12}, {70, 2048, 0x31, 12}, {120, 1024, 0x33, 11}, {190, 512, 0x31, 10}, {250, 512, 0x33, 10}, {280, 256, 0x1A, 9}, {IMAGE_COUNT, 256, 0x1A, 1}};
  uint32_t next_image = IMAGES;
  uint64_t image_bytes = 0;
  for (uint32_t i = 0; i < IMAGE_COUNT; ++i) {
    const auto& k = *std::find_if(std::begin(KINDS), std::end(KINDS), [&](auto& k) { return i < k.upto; });
    const uint32_t at = TEXTURES + i * 0x200, bytes = surface_at(at, k.side, k.side, k.format, 1, k.mips, 0, next_image);
    as_texture(at);
    auto* p = ppc::span(os::rd32(at + 36), bytes & ~7u, true);
    if (!p) { std::printf("BAD no memory for textures\n"); return 2; }
    uint64_t v = i + 1;
    for (uint32_t b = 0; b + 8 <= bytes; b += 8) { v = v * 0x5851F42D4C957F2Dull + 0x14057B7EF767814Full; std::memcpy(p + b, &v, 8); }
    image_bytes += bytes;
  }
  for (uint32_t i = 0; i < 4; ++i) { call("GX2InitSampler", {SAMP + i * 12, i & 1 ? 2u : 0u, i & 2 ? 0u : 1u}); if (i == 3) wr32(SAMP + i * 12, os::rd32(SAMP + i * 12) | 3u << 26); }
  wr32(SAMP, (os::rd32(SAMP) & ~(3u << 17)) | 2u << 17); wr32(SAMP + 4, 13u << 16);    // the first one mixes mipmaps

  // Vertices: position, normal, color, 48 bytes each, in 20 buffers. Small triangles: filling them is not what counts.
  std::array<uint32_t, BUFFERS> buffer_at, buffer_bytes;
  for (uint32_t b = 0, at = VERTICES; b < BUFFERS; ++b) {
    buffer_at[b] = at; buffer_bytes[b] = (1 + b % 4) << 20;
    for (uint32_t v = 0; v < buffer_bytes[b] / STRIDE; ++v) {
      const uint32_t t = v / 3;
      const float x = float((t * 37 + b * 11) % 200) / 100 - 1 + (v % 3 == 1) * .01f, y = float((t * 53 + b * 7) % 200) / 100 - 1 + (v % 3 == 2) * .01f;
      floats(at + v * STRIDE, {x, y, .5f, 1, x, y, 1, 0, x, y, .5f, 1});
    }
    at += buffer_bytes[b];
  }
  floats(QUADS, {-1, 1, 0, 1, -1, 1, 1, 0, 0, 0, 0, 1, -1, -3, 0, 1, -1, -3, 1, 0, 0, 2, 0, 1, 3, 1, 0, 1, 3, 1, 1, 0, 2, 0, 0, 1});

  // 30 programs for vertices, 30 for pixels, and those of the effects
  std::array<uint32_t, 30> vs, ps;
  for (uint32_t i = 0; i < 30; ++i) { vs[i] = vertex_shader(1 + i % 10 + i / 10); ps[i] = pixel_shader(2 + i % 4, i % 3 != 0, 1 + i / 4, i % 2); }
  const uint32_t writer = vertex_shader(30, 1), plain = vertex_shader(0, 0, true), nothing = pixel_shader(0, false, 1), one = pixel_shader(1, false, 1), two = pixel_shader(2, false, 2);
  std::array<Mesh, MESHES> meshes;
  uint32_t index = INDICES;
  for (uint32_t m = 0; m < MESHES; ++m) {
    auto& o = meshes[m];
    const uint32_t b = roll(BUFFERS), room = buffer_bytes[b] / STRIDE - WINDOW;
    o = {b, roll(room / 3) * 3, index, CORNERS, vs[m % 30], ps[roll(30)], {}, 5};
    for (uint32_t i = 0; i < CORNERS; i += 3) { const uint32_t t = roll(WINDOW / 3) * 3; for (uint32_t k = 0; k < 3; ++k) { auto* p = ppc::span(index + (i + k) * 2, 2, true); p[0] = uint8_t((t + k) >> 8); p[1] = uint8_t(t + k); } }
    index += CORNERS * 2;
    for (auto& t : o.textures) t = roll(IMAGE_COUNT * 3 / 4) * 4 / 3;
  }
  set(ATTRS, {3, 0, 0, 0x813, 0, 0, PLAIN, 3, 2, 0, 16, 0x813, 0, 0, PLAIN, 3, 1, 0, 32, 0x813, 0, 0, PLAIN, 3});
  call("GX2InitFetchShaderEx", {FETCH, BASE + 0x100, 3, ATTRS, 0, 0});
  set(ATTRS + 28, {0}); set(ATTRS + 60, {0}); set(ATTRS + 92, {0});    // streamed vertices are in the chip's byte order
  call("GX2InitFetchShaderEx", {FETCH + 0x40, BASE + 0x200, 3, ATTRS, 0, 0});

  gfx::DrawBridge drawer;
  bridge = &drawer;
  drawer.use(card.get());
  gfx::sink = timed;
  const uint32_t swap[] = {gfx::head(gfx::SWAP, 0)};
  auto look = [&](float width, float height) { floats(VIEW, {width / 2, width / 2, -height / 2, height / 2, .5f, .5f}); call("GX2SetViewportReg", {VIEW}); call("GX2SetScissor", {0, 0, (uint32_t)width, (uint32_t)height}); };
  uint32_t draws = 0, told = 0;
  auto frame = [&](uint32_t n) {
    draws = told = 0;
    uint32_t constant = CONSTS + (n % 2) * 0x400000, stream = STREAM_OUTPUT + (n % 2) * 0x400000;
    auto changed = [&](uint32_t what, uint32_t at, uint32_t bytes) { call("GX2Invalidate", {what, at, bytes}); ++told; };
    // Constants of one draw, written again in every frame
    auto place = [&](uint32_t id, bool pixels) {
      const float turn = float(n % 64) / 6400;
      constants(constant, {.98f, .98f, 1, 1, turn, float(id % 16) / 800, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, .9f, .9f, .9f, 1, .8f, .8f, 1, 1});
      changed(0x44, constant, 512); call("GX2SetVertexUniformBlock", {1, 512, constant}); constant += 512;
      if (!pixels) return;
      for (uint32_t block = 1; block < 3; ++block) {
        constants(constant, {.9f, .8f, .7f, 1, .05f, .05f, .05f, 0, float(id % 8) / 8, .5f, .5f, 1});
        changed(0x44, constant, 256); call("GX2SetPixelUniformBlock", {block, 256, constant}); constant += 256;
      }
    };
    auto mesh = [&](uint32_t id, bool pixels) {
      const auto& o = meshes[id % MESHES];
      call("GX2SetVertexShader", {o.vertex}); place(id, pixels);
      if (pixels) {
        call("GX2SetPixelShader", {o.pixel});
        // Every fourth draw shows another picture now and then, as moving textures do
        for (uint32_t t = 0; t < 5; ++t) use(TEXTURES + (id % 4 || t ? o.textures[t] : (o.textures[t] + n % 3 * 4) % IMAGE_COUNT) * 0x200 + 0x100, t);
      }
      call("GX2SetAttribBuffer", {0, buffer_bytes[o.buffer], STRIDE, buffer_at[o.buffer]});
      call("GX2DrawIndexedEx", {4, o.corners, 4, o.indices, o.first, 1}); ++draws;
    };
    auto character = [&](uint32_t k, bool pixels) {
      call("GX2SetFetchShader", {FETCH + 0x40}); call("GX2SetVertexShader", {vs[k]}); place(k, pixels);
      if (pixels) { call("GX2SetPixelShader", {ps[29 - k]}); for (uint32_t t = 0; t < 5; ++t) use(TEXTURES + (k * 5 + t) * 0x200 + 0x100, t); }
      call("GX2SetAttribBuffer", {0, BONES * STRIDE, STRIDE, stream + k * 0x20000}); call("GX2DrawEx", {4, BONES, 0, 1}); ++draws; call("GX2SetFetchShader", {FETCH});
    };
    auto cover = [&](uint32_t target, uint32_t w, uint32_t h, uint32_t shader, std::initializer_list<uint32_t> from) {
      for (const uint32_t f : from) changed(0x2 | 0x10, os::rd32(f + 36), os::rd32(f + 32));
      call("GX2SetColorBuffer", {target, 0}); look(float(w), float(h)); call("GX2SetVertexShader", {plain}); call("GX2SetPixelShader", {shader});
      uint32_t slot = 0;
      for (const uint32_t f : from) use(f + 0x100, slot++, 1);
      if (slot == 1) use(*from.begin() + 0x100, 1, 1);
      call("GX2SetAttribBuffer", {0, 3 * STRIDE, STRIDE, QUADS}); call("GX2DrawEx", {4, 3, 0, 1}); ++draws;
    };
    // The camera, seen by all
    constants(CAMERA + n % 2 * 0x1000, {1, 0, 0, 0, 0, 1, 0, 0}); changed(0x44, CAMERA + n % 2 * 0x1000, 1024);
    call("GX2SetVertexUniformBlock", {0, 1024, CAMERA + n % 2 * 0x1000}); call("GX2SetPixelUniformBlock", {1, 256, CAMERA});
    call("GX2SetColorControl", {0xCC, 0, 0, 1}); call("GX2SetFetchShader", {FETCH}); call("GX2SetTargetChannelMasks", {15, 0, 0, 0, 0, 0, 0, 0});
    // Characters
    call("GX2SetVertexShader", {writer}); call("GX2SetPixelShader", {nothing}); call("GX2SetStreamOutEnable", {1}); call("GX2SetRasterizerClipControl", {0, 1}); call("GX2SetDepthOnlyControl", {0, 0, 0}); call("GX2SetColorBuffer", {TV, 0});
    for (uint32_t k = 0; k < CHARACTERS; ++k) {
      const uint32_t palette = CONSTS + 0x800000 + (n % 2 * CHARACTERS + k) * 0x4000, info = STREAMS + k * 0x40;
      for (uint32_t i = 0; i < 0x3000; i += 4) wr32(palette + i, ppc::swapped(std::bit_cast<uint32_t>(i % 20 ? float((i + n + k) % 7) / 1000 : 0.f)));
      changed(0x44, palette, 0x3000); call("GX2SetVertexUniformBlock", {2, 0x3000, palette});
      set(info, {0x20000, stream + k * 0x20000, STRIDE, 0, 0, 0, 0, info + 0x20});
      call("GX2SetStreamOutBuffer", {0, info}); call("GX2SetStreamOutContext", {0, info, 1});
      call("GX2SetAttribBuffer", {0, buffer_bytes[k], STRIDE, buffer_at[k]}); call("GX2DrawEx", {1, BONES, k * 600, 1}); ++draws;
    }
    call("GX2SetStreamOutEnable", {0}); call("GX2SetRasterizerClipControl", {1, 1});
    // Shadows: depth only
    call("GX2ClearDepthStencilEx", {SHADOWS, 0, 3}, {1}); call("GX2SetDepthBuffer", {SHADOWS}); call("GX2SetDepthOnlyControl", {1, 1, 1}); call("GX2SetTargetChannelMasks", {0, 0, 0, 0, 0, 0, 0, 0});
    call("GX2SetPixelShader", {nothing}); look(SHADOW, SHADOW);
    for (uint32_t m = 0; m < 24; ++m) mesh(m, false);
    for (uint32_t k = 0; k < CHARACTERS; ++k) character(k, false);
    // Pictures that the game writes itself, like a face or a meter
    for (uint32_t k = 0; k < MOVING; ++k) {
      const uint32_t at = TEXTURES + (IMAGE_COUNT - 1 - k) * 0x200, image = os::rd32(at + 36), bytes = os::rd32(at + 32);
      uint64_t v = n * MOVING + k + 1;
      auto* p = ppc::span(image, bytes, true);
      for (uint32_t b = 0; b + 8 <= bytes; b += 8) { v = v * 0x5851F42D4C957F2Dull + 0x14057B7EF767814Full; std::memcpy(p + b, &v, 8); }
      changed(0x42, image, bytes);
    }
    // What a floor mirrors
    call("GX2SetTargetChannelMasks", {15, 0, 0, 0, 0, 0, 0, 0}); call("GX2SetDepthOnlyControl", {0, 0, 0});
    cover(MIRROR, WIDTH / 2, HEIGHT / 2, one, {NORMALS});
    changed(0x12, os::rd32(MIRROR + 36), os::rd32(MIRROR + 32));
    // The scene
    changed(0x22, os::rd32(SHADOWS + 36), os::rd32(SHADOWS + 32));
    call("GX2SetTargetChannelMasks", {15, 0, 0, 0, 0, 0, 0, 0}); call("GX2ClearColor", {SCENE}, {0, 0, 0, 1}); call("GX2ClearDepthStencilEx", {DEPTH, 0, 3}, {1});
    call("GX2SetColorBuffer", {SCENE, 0}); call("GX2SetDepthBuffer", {DEPTH}); call("GX2SetDepthOnlyControl", {1, 1, 3}); look(WIDTH, HEIGHT);
    use(SHADOWS + 0x100, 7, 3); use(MIRROR_AS + 0x100, 6, 1);
    for (uint32_t m = 0; m < 76; ++m) mesh(m, true);
    for (uint32_t k = 0; k < CHARACTERS; ++k) character(k, true);
    // Smoke and sparks: vertices written for this frame, blended
    call("GX2SetDepthOnlyControl", {1, 0, 3}); call("GX2SetColorControl", {0xCC, 1, 0, 1}); call("GX2SetBlendControl", {0, 4, 5, 0, 0, 0, 0, 0});
    call("GX2SetVertexShader", {plain}); call("GX2SetPixelShader", {one});
    for (uint32_t k = 0; k < 16; ++k) {
      const uint32_t at = DYNAMIC + (n % 2 * 16 + k) * 0x10000, corners = 600;
      std::memcpy(ppc::span(at, corners * STRIDE, true), ppc::span(buffer_at[k] + (n + k) % 50 * STRIDE * 3, corners * STRIDE, false), corners * STRIDE);
      changed(0x41, at, corners * STRIDE);
      use(TEXTURES + (250 + k) * 0x200 + 0x100, 0); call("GX2SetAttribBuffer", {0, corners * STRIDE, STRIDE, at}); call("GX2DrawEx", {4, corners, 0, 1}); ++draws;
    }
    // The glow, smaller each time, and back on the scene's picture
    call("GX2SetDepthOnlyControl", {0, 0, 0}); call("GX2SetColorControl", {0xCC, 0, 0, 1});
    cover(NORMALS, WIDTH, HEIGHT, one, {SCENE}); cover(GLOW1, WIDTH / 2, HEIGHT / 2, one, {SCENE}); cover(GLOW2, WIDTH / 4, HEIGHT / 4, one, {GLOW1_AS}); cover(GLOW3, WIDTH / 2, HEIGHT / 2, one, {GLOW2});
    cover(TV, WIDTH, HEIGHT, two, {NORMALS, GLOW3}); cover(PAD, 854, 480, two, {NORMALS, GLOW3});
    // What stands in front of it, on both screens
    call("GX2SetColorControl", {0xCC, 1, 0, 1});
    for (const auto& [target, w, h, count] : {std::tuple{TV, WIDTH, HEIGHT, 14u}, std::tuple{PAD, 854u, 480u, 8u}}) {
      call("GX2SetColorBuffer", {target, 0}); look(float(w), float(h)); call("GX2SetVertexShader", {plain}); call("GX2SetPixelShader", {one});
      for (uint32_t k = 0; k < count; ++k) { use(TEXTURES + (k < MOVING ? IMAGE_COUNT - 1 - k : 280 + (k + n / 8) % (20 - MOVING)) * 0x200 + 0x100, 0, 1); call("GX2SetAttribBuffer", {0, 60 * STRIDE, STRIDE, buffer_at[k] + 0x3000}); call("GX2DrawEx", {4, 60, 0, 1}); ++draws; }
    }
    call("GX2CopyColorBufferToScanBuffer", {TV, 1}); call("GX2CopyColorBufferToScanBuffer", {PAD, 4});
    timed(swap, 1);
  };
  auto broken = [&] { if (!drawer.render_error()) return false; std::printf("BAD stopped at %s\n", drawer.render_error()); return true; };
  for (uint32_t i = 0; i < 6; ++i) { frame(i); if (broken()) return 1; }                              // compile the shaders and send the textures first
#ifdef SPEED_REPORT
  std::printf("%s\n", card->report().c_str());
#endif
  // Our own side works on this thread. The game's calls do too, so their time is measured apart and taken off.
  submitting = 0;
  const auto spent = card->spent();
  const auto wall = std::chrono::steady_clock::now();
  prof_start();
  const double before = ours();
  std::vector<gfx::Phases> phases{card->phases};
  for (int i = 0; i < frames; ++i) { frame(uint32_t(6 + i)); phases.push_back(card->phases); }
  const double cpu = (ours() - before) * 1e3 / frames;
  prof_stop();
  const double all = std::chrono::duration<double>(std::chrono::steady_clock::now() - wall).count() * 1e3 / frames, waits = (card->spent().waited - spent.waited + card->spent().back - spent.back) * 1e3 / frames;
  if (broken()) return 1;
  std::printf("%u draws, %u announced changes, %.0f MB of textures in the game's memory. Inside of submit: %.2f ms, %.2f of them waiting. This thread worked %.2f ms, the game's calls included. Whole frame: %.1f ms on this card\n",
              draws, told, double(image_bytes) / 1e6, submitting * 1e3 / frames, waits, cpu, all);
  uint64_t sum = 0xCBF29CE484222325ull;
  for (const uint32_t screen : {1u, 4u}) if (const auto* i = drawer.presented(screen)) for (const uint32_t v : i->rgba) sum = (sum ^ v) * 0x100000001B3ull;
  std::printf("Sum of both pictures: %016llX\n", (unsigned long long)sum);
  // The middle one of all frames: other programs on this machine only make some of them longer. A card in software draws
  // while the work is handed over, so that part says nothing here.
  std::array<double, gfx::Phases::Count> middle{};
  double sum_of_them = 0;
  for (unsigned p = 0; p < gfx::Phases::Count; ++p) {
    std::vector<double> v;
    for (size_t i = 1; i < phases.size(); ++i) v.push_back(phases[i].milliseconds(&phases[i - 1])[p]);
    std::nth_element(v.begin(), v.begin() + ptrdiff_t(v.size() / 2), v.end());
    middle[p] = v.empty() ? 0 : v[v.size() / 2];
    if (p != gfx::Phases::Elsewhere && p != gfx::Phases::Waiting && p != gfx::Phases::Handing) sum_of_them += middle[p];
  }
  std::printf("Ours, without handing over and waiting: %.2f ms. %s\n", sum_of_them, gfx::Phases::text(middle).c_str());
#ifdef SPEED_REPORT
  std::printf("%s\n", card->report().c_str());
  for (const auto& [name, n] : drawer.scan().read_back()) std::printf("  back %s: %.2f\n", name.c_str(), double(n) / (frames + 6));
  for (const auto& [name, n] : drawer.scan().streams_here()) std::printf("  stream here, %s: %.2f\n", name.c_str(), double(n) / (frames + 6));
#endif
  gfx::sink = nullptr;
  return 0;
}
