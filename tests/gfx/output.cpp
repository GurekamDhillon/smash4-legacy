// What happens to a pixel after its shader: tests, blending, masks, and targets used again as textures.
// Real GX2 entry points, synthetic shaders and pictures. Every expected color is worked out by hand.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../runtime/gfx/draw_bridge.h"
#include "../../runtime/os/os.h"
#include "../../runtime/state/save.h"
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <string>

namespace {
using gfx::DrawIssue;
using os::wr32;
constexpr uint32_t BASE = 0x10020000, COLOR = BASE, SECOND = BASE + 0x100, DEPTH = BASE + 0x200, TEX = BASE + 0x300,
                   VS = BASE + 0x400, PS = BASE + 0x600, PROG = BASE + 0x800, ATTRS = BASE + 0xA00, STREAM = BASE + 0xB00,
                   FETCH = BASE + 0xC00, VERTS = BASE + 0xD00, VIEW = BASE + 0xE00, SAMP = BASE + 0xE80, TABLE = BASE + 0xEC0,
                   IMAGE = 0x19000000, IMAGE2 = 0x19010000, ZIMAGE = 0x19020000;
unsigned checks = 0, failures = 0;
void check(bool ok, const std::string& what) {
  ++checks;
  if (!ok) { ++failures; std::fprintf(stderr, "FAIL %s\n", what.c_str()); }
}
uint32_t call(const char* name, std::initializer_list<uint32_t> args = {}, std::initializer_list<double> floats = {}) {
  const auto fn = os::function("gx2", name);
  if (!fn) { std::fprintf(stderr, "no %s\n", name); std::exit(2); }
  ppc::Context c{};
  c.r[1] = 0x10080000;                                   // room for the arguments that do not fit in registers
  unsigned r = 3, f = 1, extra = 0;
  for (auto a : args) { if (r <= 10) c.r[r++] = a; else wr32(c.r[1] + 8 + 4 * extra++, a); }
  for (auto v : floats) c.f[f++].ps0 = v;
  fn(c, ppc::g_memory);
  return c.r[3];
}
void set(uint32_t at, std::initializer_list<uint32_t> words) { for (auto w : words) { wr32(at, w); at += 4; } }
void floats(uint32_t at, std::initializer_list<float> v) { for (auto f : v) { wr32(at, std::bit_cast<uint32_t>(f)); at += 4; } }
void code(uint32_t at, uint32_t a, uint32_t b) { set(PROG + at * 8, {ppc::swapped(a), ppc::swapped(b)}); }

constexpr uint32_t SIDE = 8;
constexpr uint32_t DONE = 40u << 23, END = 1u << 21, XYZW = 0 | 1u << 3 | 2u << 6 | 3u << 9;
struct Color { float r, g, b, a; };
struct Corner { float x, y, z, w; };

void surface_at(uint32_t at, uint32_t format, uint32_t mode, uint32_t image, uint32_t use) {
  for (uint32_t i = 0; i < 0x100; i += 4) wr32(at + i, 0);
  set(at, {surface::D2, SIDE, SIDE, 1, 1, format, 0, use, 0, image, 0, 0, mode});
  set(at + 0x74, {0, 0, 1});
  call("GX2CalcSurfaceSizeAndAlignment", {at});
}
void color_at(uint32_t at, uint32_t image, uint32_t format = 0x1A, uint32_t mode = 2) {
  surface_at(at, format, mode, image, 2);
  call("GX2InitColorBufferRegs", {at});
}

// One bridge with a cleared 8x8 target, a passthrough vertex shader and a pixel shader that returns the vertex color.
struct Stage {
  gfx::DrawBridge bridge;
  explicit Stage(Color back = {0, 0, 0, 1}, uint32_t format = 0x1A) {
    if (!bridge.attach()) { std::fputs("a bridge is still attached\n", stderr); std::exit(2); }
    color_at(COLOR, IMAGE, format);
    color_at(SECOND, IMAGE2);
    call("GX2ClearColor", {COLOR}, {back.r, back.g, back.b, back.a});
    call("GX2SetColorBuffer", {COLOR, 0});
    floats(VIEW, {4, 4, -4, 4, .5f, .5f});
    call("GX2SetViewportReg", {VIEW});
    call("GX2SetScissor", {0, 0, SIDE, SIDE});
    call("GX2SetColorControl", {0xCC, 0, 0, 1});
    call("GX2SetTargetChannelMasks", {15, 0, 0, 0, 0, 0, 0, 0});
    call("GX2SetVertexShader", {VS});
    call("GX2SetPixelShader", {PS});
    call("GX2SetFetchShader", {FETCH});
    call("GX2SetAttribBuffer", {0, 32 * 6, 32, VERTS});
    plain();
  }
  static void plain() {
    set(PS + 0x10, {1, 5}); set(PS + 0xA4, {8, PROG + 64 * 8, 0}); set(PS + 0xD0, {0, 0});
    code(64, 0, DONE | END | XYZW);
  }
  // Draws a triangle strip over these corners in one color.
  void strip(std::initializer_list<Corner> corners, Color c) {
    uint32_t at = VERTS;
    for (const auto& p : corners) { floats(at, {p.x, p.y, p.z, p.w, c.r, c.g, c.b, c.a}); at += 32; }
    call("GX2DrawEx", {6, (uint32_t)corners.size(), 0, 1});
  }
  // The whole target at one depth: 0 is near, 1 is far.
  void full(Color c, float depth = .5f) {
    const float z = depth * 2 - 1;
    strip({{-1, 1, z, 1}, {-1, -1, z, 1}, {1, 1, z, 1}, {1, -1, z, 1}}, c);
  }
  void left(Color c, float depth = .5f) {
    const float z = depth * 2 - 1;
    strip({{-1, 1, z, 1}, {-1, -1, z, 1}, {0, 1, z, 1}, {0, -1, z, 1}}, c);
  }
  const std::vector<uint32_t>* screen(uint32_t from = COLOR) {
    call("GX2CopyColorBufferToScanBuffer", {from, 1});
    const uint32_t swap[] = {gfx::head(gfx::SWAP, 0)};               // the real call would wait for a screen nobody runs here
    bridge.submit(swap, 1);
    const auto* i = bridge.presented(1);
    return i ? &i->rgba : nullptr;
  }
  void expect(uint32_t left_color, uint32_t right_color, const std::string& what, uint32_t from = COLOR) {
    const auto* p = screen(from);
    if (!p) { check(false, what + ": no picture, " + (bridge.render_error() ? bridge.render_error() : "no reason")); return; }
    bool ok = p->size() == SIDE * SIDE;
    for (uint32_t i = 0; ok && i < p->size(); ++i) ok = (*p)[i] == (i % SIDE < SIDE / 2 ? left_color : right_color);
    if (!ok) std::fprintf(stderr, "  got %08X and %08X\n", (*p)[0], (*p)[SIDE - 1]);
    check(ok, what);
  }
  void refused(const std::string& reason) {
    check(!screen() && bridge.render_error() && reason == bridge.render_error(),
          "refused by name: " + reason + (bridge.render_error() ? std::string(", got ") + bridge.render_error() : ""));
  }
};
void depth_buffer(uint32_t format, uint32_t stencil = 0, uint32_t which = 3, double z = 1) {
  surface_at(DEPTH, format, 4, ZIMAGE, 4);
  call("GX2InitDepthBufferRegs", {DEPTH});
  call("GX2ClearDepthStencilEx", {DEPTH, stencil, which}, {z});
  call("GX2SetDepthBuffer", {DEPTH});
}

constexpr Color RED{1, 0, 0, 1}, GREEN{0, 1, 0, 1}, BLUE{0, 0, 1, 1};
constexpr uint32_t R = 0xFF0000FF, G = 0x00FF00FF, B = 0x0000FFFF, K = 0x000000FF;

void depth() {
  for (uint32_t format : {5u, 0x11u, 0x80Eu, 0x81Cu}) {
    const auto name = "depth format " + std::to_string(format);
    Stage s;
    depth_buffer(format);
    call("GX2SetDepthOnlyControl", {1, 1, 1});                       // less
    s.left(RED, .25f); s.full(GREEN, .5f);
    s.expect(R, G, name + ": farther pixels stay hidden");
    s.full(BLUE, .25f);
    s.expect(R, B, name + ": equal is not less");
    call("GX2SetDepthOnlyControl", {1, 0, 3});                       // less or equal, without writing
    s.full(GREEN, .25f); s.full(RED, .25f);
    s.expect(R, R, name + ": test without write");
    call("GX2SetDepthOnlyControl", {1, 0, 1}); s.full(BLUE, .1f);    // nearer, but leaves no depth behind
    call("GX2SetDepthOnlyControl", {1, 1, 1}); s.full(GREEN, .2f);
    s.expect(G, G, name + ": nothing was written");
    call("GX2SetDepthOnlyControl", {1, 1, 4});                       // greater
    s.full(BLUE, .75f);
    s.expect(B, B, name + ": greater");
  }
  { Stage s; depth_buffer(0x11, 0, 3, .5); call("GX2SetDepthOnlyControl", {1, 1, 1}); s.full(RED, .75f); s.left(GREEN, .25f);
    s.expect(G, K, "cleared to a middle depth"); }
  { Stage s; depth_buffer(0x11); call("GX2SetDepthOnlyControl", {1, 1, 1}); call("GX2SetColorControl", {0xCC, 0, 0, 0});
    s.left(RED, .25f); call("GX2SetColorControl", {0xCC, 0, 0, 1}); s.full(GREEN, .5f);
    s.expect(K, G, "depth is written with color writes off"); }
  { Stage s; call("GX2SetDepthOnlyControl", {1, 1, 1}); s.full(RED); s.refused(gfx::explain(DrawIssue::DepthTarget)); }
  { Stage s; depth_buffer(0x811); call("GX2SetDepthOnlyControl", {1, 1, 1}); s.full(RED); s.refused("depth target has no matching clear"); }
  { Stage s; depth_buffer(0x11, 0, 2); call("GX2SetDepthOnlyControl", {1, 1, 1}); s.full(RED); s.refused("no matching depth target"); }
}
void stencil() {
  // test, write, how, stencil, both sides, function, pass, depth fail, fail, then the same four for the back
  auto rules = [](uint32_t how, uint32_t pass, uint32_t fail) {
    call("GX2SetDepthStencilControl", {0, 0, 7, 1, 0, how, pass, 0, fail, 7, 0, 0, 0});
  };
  { Stage s; depth_buffer(0x11, 0);
    call("GX2SetStencilMask", {0xFF, 0xFF, 5, 0xFF, 0xFF, 5});
    rules(7, 2, 0); s.left(RED);                                     // always, replace with 5
    rules(2, 0, 0); s.full(GREEN);                                   // only where it is 5
    s.expect(G, K, "stencil replace, then equal");
    call("GX2SetStencilMask", {0xFF, 0xFF, 0, 0xFF, 0xFF, 0});
    rules(2, 3, 5); s.full(BLUE);                                    // equal 0: right. Left is inverted to 250
    s.expect(G, B, "stencil keeps the other half");
    call("GX2SetStencilMask", {0xF0, 0xFF, 0xF7, 0xFF, 0xFF, 0});
    rules(2, 0, 0); s.full(RED);                                     // 0xF7 and 0xFA are equal under 0xF0
    s.expect(R, B, "stencil test mask and inverted value"); }
  { Stage s; depth_buffer(0x11, 255);
    call("GX2SetStencilMask", {0xFF, 0x0F, 0, 0xFF, 0xFF, 0});
    rules(7, 6, 0); s.left(RED);                                     // 255 + 1 wraps to 0, only the low half is written
    call("GX2SetStencilMask", {0xFF, 0xFF, 0xF0, 0xFF, 0xFF, 0});
    rules(2, 0, 0); s.full(GREEN);
    s.expect(G, K, "stencil wrap and write mask"); }
  { Stage s; depth_buffer(5);
    call("GX2SetStencilMask", {0xFF, 0xFF, 0, 0xFF, 0xFF, 0});
    rules(7, 0, 0); s.full(RED); s.refused("no stencil in the depth target"); }
}
void blending() {
  // target, color source, color dest, how, separate alpha, alpha source, alpha dest, how
  auto rule = [](uint32_t src, uint32_t dst, uint32_t how, uint32_t separate = 0, uint32_t as = 0, uint32_t ad = 0, uint32_t ah = 0) {
    call("GX2SetColorControl", {0xCC, 1, 0, 1});
    call("GX2SetBlendControl", {0, src, dst, how, separate, as, ad, ah});
  };
  const Color gray{100 / 255.f, 200 / 255.f, 0, 1};
  { Stage s(gray); rule(4, 5, 0); s.left({1, 0, 0, .6f});            // 0.6 red over (100, 200, 0): 193, 80, 0; alpha .36 + .4
    s.expect(0xC15000C2, 0x64C800FF, "source alpha over"); }
  { Stage s(gray); rule(1, 1, 0); s.left({.8f, .1f, .2f, 0});        // 204 + 100 stops at 255; 25.5 + 200; 51
    s.expect(0xFFE233FF, 0x64C800FF, "additive, limited to one"); }
  { Stage s(gray); rule(1, 1, 4); s.left({.2f, 1, 0, 0});            // old minus new: 100 - 51, 200 - 255
    s.expect(0x310000FF, 0x64C800FF, "reverse subtract, limited to zero"); }
  { Stage s(gray); rule(1, 1, 1); s.left({1, 1, 1, 1});              // new minus old
    s.expect(0x9B37FF00, 0x64C800FF, "subtract"); }
  { Stage s(gray); rule(8, 0, 0); s.left({.5f, .5f, .5f, 1});        // multiply: 50, 100, 0
    s.expect(0x326400FF, 0x64C800FF, "multiply by the old color"); }
  { Stage s(gray); rule(1, 1, 3); s.left({.2f, 1, .4f, .5f}); s.expect(0x64FF66FF, 0x64C800FF, "maximum"); }
  { Stage s(gray); rule(1, 1, 2); s.left({.2f, 1, .4f, .2f}); s.expect(0x33C80033, 0x64C800FF, "minimum"); }
  { Stage s(gray); rule(1, 0, 0, 1, 0, 1, 0); s.left({.2f, .4f, .6f, 0});
    s.expect(0x336699FF, 0x64C800FF, "separate alpha rule"); }
  { Stage s(gray); rule(13, 14, 0); call("GX2SetBlendConstantColor", {}, {.5, .25, 1, 1}); s.left({1, 1, 1, 1});
    s.expect(0xB2D6FFFF, 0x64C800FF, "blend with a fixed color"); }   // 177.5, 213.75, 255
  { Stage s(gray); rule(13, 14, 0); s.full(RED); s.refused("blend color never set"); }
  { Stage s(gray); rule(15, 0, 0); s.full(RED); s.refused("unsupported blend equation"); }
  { Stage s(gray); rule(4, 5, 3); s.full(RED); s.refused("minimum or maximum blend with factors"); }
  { Stage s(gray); call("GX2SetTargetChannelMasks", {2, 0, 0, 0, 0, 0, 0, 0}); s.left({1, 1, 1, 0});
    s.expect(0x64FF00FF, 0x64C800FF, "green channel only"); }
  { Stage s(gray); call("GX2SetColorControl", {0x66, 0, 0, 1}); s.full(RED); s.refused("unsupported logic operation"); }
  { Stage s; call("GX2SetAlphaTest", {1, 4}, {.5}); s.full({1, 0, 0, .5f}); s.left({0, 1, 0, .6f});
    s.expect(0x00FF0099, K, "alpha test, greater"); }
}
void sides() {
  auto cull = [](uint32_t face, uint32_t front, uint32_t back) { call("GX2SetCullOnlyControl", {face, front, back}); };
  // full() goes top left, bottom left, top right: counterclockwise as seen on the screen.
  { Stage s; cull(0, 0, 1); s.full(RED); s.expect(R, R, "both halves of a front strip, back culled"); }
  { Stage s; cull(0, 1, 0); s.full(RED); s.expect(K, K, "front culled"); }
  { Stage s; cull(1, 0, 1); s.full(RED); s.expect(K, K, "clockwise is front: this strip is the back"); }
  { Stage s; cull(1, 1, 0); s.full(RED); s.expect(R, R, "clockwise is front, front culled"); }
  { Stage s; call("GX2SetPolygonControl", {0, 0, 0, 1, 1, 1, 0, 0, 0}); s.full(RED); s.refused("polygons drawn as points or lines"); }
}
void limits() {
  // A floor that goes from in front of the viewer to behind. With w = depth, the part in front covers the lower half.
  { Stage s; s.strip({{-1, -1, 1, 2}, {1, -1, 1, 2}, {-1, -1, -3, -2}, {1, -1, -3, -2}}, RED);
    const auto* p = s.screen();
    check(p != nullptr, std::string("floor behind the viewer is cut: ") + (s.bridge.render_error() ? s.bridge.render_error() : "drawn"));
    if (p) {
      unsigned top = 0, bottom = 0;
      for (uint32_t i = 0; i < p->size(); ++i) ((i / SIDE < SIDE / 2) ? top : bottom) += (*p)[i] == R;
      check(!top && bottom, "nothing from behind shows up above the horizon");
    } }
  { Stage s; call("GX2SetRasterizerClipControl", {1, 1}); s.left(RED, -.5f); s.full(GREEN, 1.5f); s.expect(K, K, "outside the depth range"); }
  { Stage s; call("GX2SetRasterizerClipControl", {1, 0}); s.left(RED, -.5f); s.expect(R, K, "depth limits off"); }
  { Stage s; call("GX2SetRasterizerClipControlEx", {1, 1, 1});        // depth 0 to w
    s.strip({{-1, 1, .1f, 1}, {-1, -1, .1f, 1}, {0, 1, .1f, 1}, {0, -1, .1f, 1}}, RED);
    s.strip({{0, 1, -.1f, 1}, {0, -1, -.1f, 1}, {1, 1, -.1f, 1}, {1, -1, -.1f, 1}}, GREEN);
    s.expect(R, K, "half depth range"); }
}
// The pixel shader samples TEX at the vertex color's x and y.
void sampling(uint32_t image_surface, uint32_t image, uint32_t format = 0x1A, uint32_t mode = 2) {
  (void)image_surface;
  surface_at(TEX, format, mode, image, 1);
  set(TEX + 0x74, {0, 1, 0, 1, 0x00010203});
  call("GX2InitTextureRegs", {TEX});
  call("GX2SetPixelTexture", {TEX, 0});
  call("GX2InitSampler", {SAMP, 2, 0});
  call("GX2SetPixelSampler", {SAMP, 0});
  set(PS + 0xA4, {32, PROG + 64 * 8, 0}); set(PS + 0xD0, {1, TABLE}); set(TABLE, {0, 1, 0});
  code(64, 2, 1u << 23);
  code(65, 0, DONE | END | XYZW);
  code(66, 16, XYZW << 9 | 3u << 28);
  code(67, 1u << 23, 0);
}
void textured_full(Stage& s) {                                       // corners carry their own coordinates
  const float v[4][8] = {{-1, 1, 0, 1, 0, 0, 0, 1}, {-1, -1, 0, 1, 0, 1, 0, 1}, {1, 1, 0, 1, 1, 0, 0, 1}, {1, -1, 0, 1, 1, 1, 0, 1}};
  for (int i = 0; i < 4; ++i) for (int k = 0; k < 8; ++k) wr32(VERTS + i * 32 + k * 4, std::bit_cast<uint32_t>(v[i][k]));
  call("GX2DrawEx", {6, 4, 0, 1});
  (void)s;
}
void reuse() {
  { Stage s; s.left(RED);                                            // draw into the first, then use it as a texture
    call("GX2Invalidate", {0x12, IMAGE, 256});                       // color and texture caches, not the CPU
    call("GX2ClearColor", {SECOND}, {0, 0, 1, 1});
    call("GX2SetColorBuffer", {SECOND, 0});
    sampling(COLOR, IMAGE); textured_full(s);
    s.expect(R, K, "a finished target used as a texture", SECOND); }
  { Stage s; sampling(COLOR, IMAGE); textured_full(s);
    s.refused("unsupported texture, sampler or render target dependency"); }
  { Stage s; s.left(RED); call("GX2ClearColor", {SECOND}, {0, 0, 1, 1}); call("GX2SetColorBuffer", {SECOND, 0});
    sampling(COLOR, IMAGE, 0x1A, 1); textured_full(s);               // the same memory read with another layout
    s.refused("unsupported texture, sampler or render target dependency"); }
  { Stage s; depth_buffer(0x80E); call("GX2ClearColor", {SECOND}, {0, 0, 1, 1}); call("GX2SetColorBuffer", {SECOND, 0});
    sampling(DEPTH, ZIMAGE, 0x1A, 4); textured_full(s);              // a depth buffer's guest bytes are old
    s.refused("unsupported texture, sampler or render target dependency"); }
  { Stage s; s.left(RED); surface_at(SECOND, 0x1A, 1, IMAGE2, 2); call("GX2InitColorBufferRegs", {SECOND});
    call("GX2CopySurface", {COLOR, 0, 0, SECOND, 0, 0});
    s.full(GREEN);                                                   // later drawing must not reach the copy
    s.expect(R, K, "copy to another tile layout, kept apart", SECOND); s.expect(G, G, "source after the copy"); }
  { Stage s; surface_at(SECOND, 0x1A, 1, IMAGE2, 2); call("GX2InitColorBufferRegs", {SECOND});
    const uint32_t pitch = os::rd32(SECOND + 60);                    // wider than the picture in this layout
    for (uint32_t i = 0; i < 64; ++i) wr32(IMAGE2 + (i / 8 * pitch + i % 8) * 4, i % 8 < 4 ? 0x11223344 : 0x55667788);
    color_at(TEX, 0x19040000);
    call("GX2CopySurface", {SECOND, 0, 0, TEX, 0, 0});
    for (uint32_t i = 0; i < pitch * 8; ++i) wr32(IMAGE2 + i * 4, 0);  // the guest uses its memory again
    s.expect(0x11223344, 0x55667788, "copy of a picture from guest memory", TEX);
    for (uint32_t i = 0; i < 64; ++i) check(!os::rd32(0x19040000 + i * 4), "the copy is not written to guest memory"); }
  { Stage s; call("GX2CopySurface", {COLOR, 1, 0, SECOND, 0, 0}); s.refused("unsupported surface copy"); }
}
void ten_bits() {
  {
  Stage s({0, 0, 0, 1}, 0x19);
  s.left({600 / 1023.f, 1, 1 / 1023.f, 1 / 3.f});                    // values 8 bits cannot hold
  call("GX2SetColorControl", {0xCC, 1, 0, 1}); call("GX2SetBlendControl", {0, 1, 1, 0, 0, 0, 0, 0});
  s.left({1 / 1023.f, 0, 1 / 1023.f, 1 / 3.f});                      // 601, 1023, 2, 2
  call("GX2SetColorControl", {0xCC, 0, 0, 1});
  const auto* d = s.bridge.last();
  check(d && ((d->bindings.color[0].info >> 2) & 63) == 0x19, "ten-bit target bound");
  call("GX2ClearColor", {SECOND}, {0, 0, 1, 1});
  call("GX2SetColorBuffer", {SECOND, 0});
  sampling(COLOR, IMAGE, 0x19); textured_full(s);
  s.expect(0x96FF00AA, K, "ten-bit target, blended, then a texture", SECOND);   // 601/1023 is 149.8
  }
  { Stage s; surface_at(TEX, 0x19, 1, 0x19040000, 2);               // red 1023, blue 1 as the chip stores them
    const uint32_t pitch = os::rd32(TEX + 60);
    for (uint32_t i = 0; i < 64; ++i) wr32(0x19040000 + (i / 8 * pitch + i % 8) * 4, i % 8 < 4 ? 0xFF0310C0 : 0x000000C0);
    color_at(DEPTH, ZIMAGE, 0x19);
    call("GX2CopySurface", {TEX, 0, 0, DEPTH, 0, 0});
    sampling(DEPTH, ZIMAGE, 0x19); textured_full(s);
    s.expect(R, K, "ten-bit copy from guest memory, then a texture"); }
  Stage t({0, 0, 0, 1}, 0x19);
  call("GX2CopyColorBufferToScanBuffer", {COLOR, 1});
  check(!t.bridge.presented(1), "a ten-bit screen copy is still refused");
}
void starting_state() {
  { Stage s; call("GX2SetDefaultState");
    call("GX2SetColorBuffer", {COLOR, 0}); call("GX2SetViewportReg", {VIEW}); call("GX2SetScissor", {0, 0, SIDE, SIDE});
    call("GX2SetVertexShader", {VS}); call("GX2SetPixelShader", {PS}); call("GX2SetFetchShader", {FETCH});
    call("GX2SetAttribBuffer", {0, 32 * 6, 32, VERTS});
    depth_buffer(0x11); s.left(RED, .25f); s.full(GREEN, .5f);       // starts with depth test and write on, less
    s.expect(R, G, "the console's starting state tests depth"); }
  { Stage s; call("GX2SetContextState", {BASE + 0x4000});
    call("GX2SetColorBuffer", {COLOR, 0}); call("GX2SetViewportReg", {VIEW}); call("GX2SetScissor", {0, 0, SIDE, SIDE});
    call("GX2SetColorControl", {0xCC, 0, 0, 1}); call("GX2SetTargetChannelMasks", {15, 0, 0, 0, 0, 0, 0, 0});
    call("GX2SetVertexShader", {VS}); call("GX2SetPixelShader", {PS}); call("GX2SetFetchShader", {FETCH});
    call("GX2SetAttribBuffer", {0, 32 * 6, 32, VERTS});
    s.full(RED); s.refused("state left from another context"); }
}
}  // namespace

int main() {
  if (!state::init()) return 2;
  set(VS + 0x0C, {1, 0xFFFFFF05}); set(VS + 0x40, {2, 3, 1}); set(VS + 0xD0, {24, PROG, 0});
  code(0, 0, 19u << 23);
  code(1, 60 | 1u << 13 | 1u << 15, DONE | XYZW);
  code(2, 2u << 13 | 2u << 15, DONE | END | XYZW);
  set(ATTRS, {3, 0, 0, 0x813, 0, 0, 0x00010203, 3, 1, 0, 16, 0x813, 0, 0, 0x00010203, 3});
  call("GX2InitFetchShaderEx", {FETCH, STREAM, 2, ATTRS, 0, 0});
  for (const auto& [name, run] : std::initializer_list<std::pair<const char*, void (*)()>>{
           {"depth", depth}, {"stencil", stencil}, {"blending", blending}, {"sides", sides}, {"limits", limits},
           {"reuse", reuse}, {"ten bits", ten_bits}, {"starting state", starting_state}}) {
    const unsigned before = failures;
    run();
    if (failures != before) std::fprintf(stderr, "%s: %u failed\n", name, failures - before);
  }
  std::printf("%s %u output checks, %u failed\n", failures ? "BAD" : "PASS", checks, failures);
  return failures ? 1 : 0;
}
