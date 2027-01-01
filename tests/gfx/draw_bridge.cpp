// Real GX2 entry points with synthetic guest descriptors. No display or game.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../runtime/gfx/draw_probe.h"
#include "../../runtime/os/os.h"
#include "../../runtime/state/save.h"
#include "../../host/graphics_restore.h"
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <vector>

namespace {
using gfx::DrawIssue;
using os::wr32;
constexpr uint32_t SCREEN = 0x10010000, VS = SCREEN + 0x100, PS = SCREEN + 0x300, GS = SCREEN + 0x400,
                   FETCH = SCREEN + 0x600, PROGRAM = SCREEN + 0x700, INPUT = SCREEN + 0x800,
                   TABLE = SCREEN + 0x900, UNIFORM = SCREEN + 0xA00, TEX = SCREEN + 0xB00, SAMP = SCREEN + 0xC00,
                   VERTICES = SCREEN + 0xD00, INDEX = SCREEN + 0xE00, INNER = SCREEN + 0x1000, OUTER = SCREEN + 0x2000,
                   ACTIVE = 0x14000000;
unsigned checks, forwarded;

void check(bool ok, const char* what) {
  if (!ok) { std::fprintf(stderr, "FAIL after %u checks: %s\n", checks, what); std::exit(1); }
  ++checks;
}
uint32_t call(const char* name, std::initializer_list<uint32_t> args = {}) {
  const auto fn = os::function("gx2", name);
  check(fn != nullptr, name);
  ppc::Context c{};
  unsigned r = 3;
  for (auto a : args) c.r[r++] = a;
  c.f[1].ps0 = c.f[4].ps0 = 1.0;
  fn(c, ppc::g_memory);
  return c.r[3];
}
void set(uint32_t base, std::initializer_list<uint32_t> words) {
  for (auto w : words) { wr32(base, w); base += 4; }
}
void forward(const uint32_t*, size_t) { ++forwarded; }

void rollback_sink() {
  const uint32_t packet = gfx::head(gfx::PAD, 0);
  const auto before = forwarded;
  gfx::DrawBridge bridge;
  host::GraphicsRestore pair(bridge);
  gfx::sink = nullptr;
  check(bridge.attach() && !pair.claim(), "rollback requires a digest");
  bridge.detach();
  gfx::driver_digest = forward;
  gfx::sink = [](const uint32_t*, size_t) { ++forwarded; ++forwarded; };
  check(bridge.attach() && !pair.claim(), "rollback rejects an existing renderer");
  gfx::sink(&packet, 1);
  check(forwarded == before + 2, "standalone forwarding remains available");
  bridge.detach();
  gfx::sink = gfx::driver_digest;
  check(bridge.attach() && pair.claim(), "rollback owns a digest-only bridge");
  check(bridge.hidden_replay(true), "enter hidden replay");
  gfx::sink(&packet, 1);
  check(bridge.hidden_replay(false), "leave hidden replay");
  gfx::sink(&packet, 1);
  check(!pair.needs_redraw() && forwarded == before + 4, "one digest per packet");
  bridge.detach();
  check(gfx::sink == gfx::driver_digest, "digest restored");
  gfx::sink = nullptr;
  check(bridge.attach() && pair.needs_redraw(), "replaced digest invalidates rollback");
  bridge.detach();
  gfx::driver_digest = nullptr;
}
void observe(const gfx::DrawPacket& packet, void* context) {
  auto& reports = *static_cast<std::vector<gfx::DrawPacket>*>(context);
  check(packet.draw.serial == reports.size() + 1, "draw sequence");
  reports.push_back(packet);
}

void packets() {
  // Exercise every writer on the immediate and display-list paths. A full
  // uniform packet includes a header and a register offset before the data.
  // Keep the packet scratch range separate from raster()'s shader tables.
  constexpr uint32_t src = SCREEN + 0x8000, list = SCREEN + 0xA000;
  constexpr uint32_t capacity = 1040 * 4;
  std::vector<uint32_t> expected{
      gfx::head(gfx::DEFAULTS, 0),
      gfx::head(gfx::ALPHA_TO_MASK, 1), 5,
      gfx::head(gfx::ALPHA_TO_MASK, 1), 5,
      gfx::head(gfx::UNIFORMS, 1), 1024,
      gfx::head(gfx::UNIFORMS, 1025), 1u << 16};
  for (uint32_t i = 0; i < 1024; ++i) {
    const uint32_t value = 0xABCD0000u | i;
    wr32(src + i * 4, value);
    expected.push_back(value);
  }
  wr32(src + 4096, 5);
  auto send = [&] {
    call("GX2SetDefaultState");
    call("GX2SetAlphaToMask", {1, 2});
    call("GX2SetAlphaToMaskReg", {src + 4096});
    call("GX2SetVertexUniformReg", {1024, 0, src});
    call("GX2SetPixelUniformReg", {0, 1024, src});
    call("GX2SetVertexUniformReg", {0xFFFFFFFFu, 1, src});
  };
  static std::vector<uint32_t> observed;
  observed.clear();
  gfx::sink = [](const uint32_t* p, size_t n) {
    check(n && n == 1 + (p[0] & 0xFFFu), "packet length matches header");
    observed.insert(observed.end(), p, p + n);
  };
  send();
  check(observed == expected, "exact immediate packets");
  wr32(list + capacity, 0xBAADF00D);
  call("GX2BeginDisplayListEx", {list, capacity, 1});
  send();
  check(call("GX2EndDisplayList", {list}) == capacity, "uniform list padded length");
  check(observed == expected, "recording does not forward packets");
  gfx::sink = nullptr;
  for (uint32_t i = 0; i < capacity / 4; ++i)
    check(os::rd32(list + 4 * i) == (i < expected.size() ? expected[i] : gfx::head(gfx::PAD, 0)),
          "display-list packet or padding");
  check(os::rd32(list + capacity) == 0xBAADF00D, "display-list end sentinel");
}

void collect() {
  std::vector<gfx::DrawPacket> reports;
  gfx::sink = forward;
  gfx::DrawBridge bridge(observe, &reports), nested;
  check(bridge.attach() && !nested.attach() && !bridge.last(), "single observer");
  auto expect = [&](DrawIssue issue) {
    call("GX2DrawEx", {4, 3, 0, 1});
    check(bridge.last() && bridge.last()->draw.issue == issue, gfx::explain(issue));
  };
  call("GX2SetTVBuffer", {ACTIVE, 0x400000, 1, 0x1A, 2});
  call("GX2GetCurrentScanBuffer", {1, SCREEN});
  call("GX2ClearColor", {SCREEN});
  call("GX2MarkScanBufferCopied", {1});
  call("GX2SwapScanBuffers");
  check(bridge.presented(1) && bridge.presented(1)->rgba[0] == 0xFF0000FF, "direct clear reaches scanout");
  check(!bridge.first_unrendered(), "clear and scan are supported operations");
  expect(DrawIssue::ColorTarget);
  check(!bridge.presented(1) && bridge.first_unrendered() == gfx::DRAW, "unsupported draw suppresses stale pixels");
  call("GX2SetColorBuffer", {SCREEN, 0});
  expect(DrawIssue::VertexShader);
  call("GX2SetVertexShader", {VS});
  call("GX2SetPixelShader", {PS});
  set(VS + 0xD0, {16, PROGRAM + 128, 1, 1, TABLE});
  set(TABLE, {0, 2, 32});
  expect(DrawIssue::UniformBlock);
  check(bridge.last()->draw.slot == 2, "binding diagnostics include slot");
  call("GX2SetVertexUniformBlock", {2, 16, UNIFORM});
  expect(DrawIssue::UniformBlock);
  call("GX2SetVertexUniformBlock", {2, 32, UNIFORM});
  expect(DrawIssue::PixelShader);
  set(PS + 0xA4, {0, 0, 1});
  set(PS + 0xD0, {1, TABLE + 16});
  set(TABLE + 16, {0, 1, 3});
  set(PS + 0xD8, {0, 8, 0x20000002, PROGRAM + 160});
  expect(DrawIssue::PixelShader);  // 4 GiB + 16 must not wrap into a small shader
  set(PS + 0xA4, {16, 0, 1});
  expect(DrawIssue::PixelShader);  // explicit length still relies on the invalid GX2R storage
  check(bridge.last()->draw.firm == DrawIssue::PixelShader, "overflowing GX2R capacity is a hard shader fault");
  set(PS + 0xA4, {16, PROGRAM + 160, 1});
  expect(DrawIssue::Texture);  // direct program ignores unused GX2R fields
  set(PS + 0xA4, {0, 0, 1});
  set(PS + 0xD8, {0, 4, 4, PROGRAM + 160});
  expect(DrawIssue::Texture);
  check(bridge.last()->draw.shaders[1].program.bytes == 16, "program size from GX2R elements");
  set(PS + 0xA4, {16, 0, 1});
  set(PS + 0xD8, {0, 4, 2, PROGRAM + 160});
  expect(DrawIssue::PixelShader);
  set(PS + 0xD8, {0, 4, 8, PROGRAM + 160});
  expect(DrawIssue::Texture);
  check(bridge.last()->draw.shaders[1].program.bytes == 16, "explicit program within a larger GX2R buffer");
  set(PS + 0xD8, {0, 4, 4, PROGRAM + 160});
  expect(DrawIssue::Texture);
  check(bridge.last()->draw.stage == 1 && bridge.last()->draw.slot == 3, "texture resource location");
  set(TEX, {surface::D2, 64, 64, 1, 1, 0x1A, 0, 1, 0, 0x13000000, 0, 0, 4});
  call("GX2CalcSurfaceSizeAndAlignment", {TEX});
  call("GX2InitTextureRegs", {TEX});
  call("GX2SetPixelTexture", {TEX, 3});
  expect(DrawIssue::Sampler);
  wr32(TEX + 36, 0x4FFFFFFC);
  call("GX2SetPixelTexture", {TEX, 3});
  expect(DrawIssue::Texture);
  wr32(TEX + 36, 0x13000000);
  call("GX2SetPixelTexture", {TEX, 3});
  set(SAMP, {3, 4, 5});
  call("GX2SetPixelSampler", {SAMP, 3});
  call("GX2SetPixelSampler", {SAMP, 17});
  call("GX2SetPixelTexture", {TEX, 17});
  expect(DrawIssue::FetchProgram);
  check(bridge.last()->bindings.stages[1].sampler_set[17], "last hardware sampler slot");
  set(INPUT, {2, 1, 4, 0x811, 0, 0, 0x00010205, 3,
              4, 5, 0, 0xA, 1, 3, 0x00010203, 0});
  call("GX2InitFetchShaderEx", {FETCH, PROGRAM, 2, INPUT, 0, 0});
  call("GX2SetFetchShader", {FETCH});
  expect(DrawIssue::AttributeBuffer);
  call("GX2SetAttribBuffer", {1, 47, 16, VERTICES});
  call("GX2SetAttribBuffer", {5, 8, 4, VERTICES + 64});
  expect(DrawIssue::AttributeRange);
  call("GX2SetAttribBuffer", {1, 48, 16, VERTICES});
  const auto memory = state::hash_memory();
  expect(DrawIssue::ShaderExecution);
  const auto& d = bridge.last()->draw;
  check(state::hash_memory() == memory, "draw inspection cannot change memory");
  check(d.inputs[0].location == 2 && d.inputs[0].bytes == 12 && d.inputs[0].endian == 3 &&
        d.inputs[1].divisor == 3 && d.shaders[1].program.address == PROGRAM + 160, "decoded binding metadata");
  call("GX2DrawEx", {4, 3, 0, 7});
  check(d.issue == DrawIssue::AttributeRange && d.slot == 5, "instance count respects fetch divisor");
  call("GX2DrawEx", {4, 3, 0, 6});
  check(d.issue == DrawIssue::ShaderExecution, "exact per-instance end");
  call("GX2DrawIndexedEx", {4, 3, 2, INDEX, 0, 1});
  check(d.issue == DrawIssue::IndexFormat, "unknown index type");
  call("GX2DrawIndexedEx", {4, 3, 4, 0xFFFFFFFE, 0, 1});
  check(d.issue == DrawIssue::IndexRange, "unmapped indices");
  for (uint32_t type : {0u, 1u, 4u, 9u}) {
    if (type == 0) set(INDEX, {0x00000200, 0x01000000});
    if (type == 1) set(INDEX, {0, 0x02000000, 0x01000000});
    if (type == 4) set(INDEX, {2, 0x00010000});
    if (type == 9) set(INDEX, {0, 2, 1});
    call("GX2DrawIndexedEx", {4, 3, type, INDEX, 0, 1});
    check(d.issue == DrawIssue::ShaderExecution && d.max_vertex == 2 && d.indexed, "index width and endian");
  }
  call("GX2DrawIndexedEx", {4, 3, 9, INDEX, 1, 1});
  check(d.issue == DrawIssue::AttributeRange, "base vertex");
  call("GX2SetPrimitiveRestartIndex", {2});
  call("GX2DrawIndexedEx", {4, 3, 9, INDEX, 1, 1});
  check(d.issue == DrawIssue::ShaderExecution && d.max_vertex == 2, "restart before base vertex");
  call("GX2SetPrimitiveRestartIndex", {0xFFFFFFFF});
  wr32(VS + 0xDC, 17);
  expect(DrawIssue::Reflection);
  wr32(VS + 0xDC, 1);
  wr32(VS + 0xD4, 0x4FFFFFFC);
  expect(DrawIssue::VertexShader);
  wr32(VS + 0xD4, PROGRAM + 128);
  call("GX2SetDepthOnlyControl", {1, 1, 3});
  expect(DrawIssue::DepthTarget);
  call("GX2SetDepthOnlyControl", {0, 0, 0});
  call("GX2SetShaderModeEx", {2, 1, 2, 3, 4, 5, 6});
  expect(DrawIssue::GeometryShader);
  set(GS + 0x4C, {16, PROGRAM + 128, 8, PROGRAM + 160, 2});
  call("GX2SetGeometryShader", {GS});
  expect(DrawIssue::ShaderExecution);
  wr32(GS + 0x54, 4);
  expect(DrawIssue::GeometryShader);
  wr32(GS + 0x54, 8);
  call("GX2SetShaderModeEx", {1, 1, 2, 3, 4, 5, 6});

  // The real list writer stores register values inside the list, while
  // buffer addresses remain references until the call.
  set(UNIFORM, {0xABCD, 0x2345});
  call("GX2BeginDisplayListEx", {INNER, 512, 1});
  call("GX2SetVertexUniformReg", {3, 2, UNIFORM});
  call("GX2DrawIndexedEx", {4, 3, 9, INDEX, 0, 1});
  const auto inner = call("GX2EndDisplayList", {INNER});
  call("GX2BeginDisplayListEx", {OUTER, 512, 1});
  call("GX2CallDisplayList", {INNER, inner});
  call("GX2DrawEx", {4, 3, 0, 1});
  const auto outer = call("GX2EndDisplayList", {OUTER});
  set(UNIFORM, {7, 8});
  const auto count = reports.size();
  const auto sent = forwarded;
  call("GX2DirectCallDisplayList", {OUTER, outer});
  check(forwarded == sent + 1 && reports.size() == count + 2 && bridge.lists() == 2, "ordered list dispatch");
  check(reports[count].draw.indexed && !reports.back().draw.indexed &&
        reports.back().bindings.stages[0].registers[3] == 0xABCD &&
        reports.back().bindings.stages[0].register_set[4], "register capture and nested order");
  call("GX2SetVertexUniformReg", {3, 2, UNIFORM});
  expect(DrawIssue::ShaderExecution);
  check(reports[count].bindings.stages[0].registers[3] == 0xABCD &&
        reports.back().bindings.stages[0].registers[3] == 7, "independent binding snapshots");
  call("GX2SetDefaultState");
  expect(DrawIssue::ColorTarget);
  check(!bridge.stream_error() && bridge.occurrences(DrawIssue::ColorTarget) == 2, "reset and issue counters");
  call("GX2SetColorBuffer", {SCREEN, 0});
  call("GX2SetContextState", {INNER});
  expect(DrawIssue::ColorTarget);
  check(bridge.last()->bindings.context == INNER && bridge.first_unrendered() == gfx::DRAW, "context change resets bindings");
  set(INNER, {gfx::head(gfx::CALL, 2), INNER, 12});
  call("GX2CallDisplayList", {INNER, 12});
  check(bridge.stream_error() != nullptr, "recursive list termination");
  expect(DrawIssue::BadStream);
  bridge.detach();
  check(gfx::sink == forward, "prior sink restored");
  gfx::sink = nullptr;
}

void faults() {
  gfx::DrawBridge bad;
  const uint32_t sampler[] = {gfx::head(gfx::SAMPLER, 4), 18, 0, 0, 0};
  check(!bad.submit(sampler, 5), "out of bounds sampler");
  const uint32_t invalid[][4] = {
      {gfx::head(gfx::CALL, 2), 0xFFFFFFFC, 16}, {gfx::head(gfx::CALL, 2), INNER, 8},
      {gfx::head(gfx::CALL, 2), INNER, 8 * 1024 * 1024}, {gfx::head(gfx::SHADER, 2), 3, 0},
      {gfx::head(gfx::UNIFORMS, 2), 1024, 0}, {gfx::head(gfx::DRAW, 4), 0, 0}, {0, 0, 0}};
  for (const auto& words : invalid) {
    gfx::DrawBridge bridge;
    check(!bridge.submit(words, 3) && bridge.stream_error() && !bridge.last(), "malformed packet rejection");
  }
}

void shaders() {
  auto code = [](unsigned size) { return gfx::latte::Program({PROGRAM, size, 0}); };
  auto write = [](unsigned at, uint32_t a, uint32_t b) {
    set(PROGRAM + at * 8, {ppc::swapped(a), ppc::swapped(b)});
  };
  // CALL_FS, ALU (one MOV with one literal pair), TEX, EXP_DONE.
  write(0, 0, 19u << 23);
  write(1, 4, (8u << 26) | (1u << 18));
  write(2, 6, 1u << 23);
  write(3, 0, (40u << 23) | (1u << 21));
  write(4, (1u << 31) | 253, (25u << 7) | 16);
  write(5, 0x3F800000, 0);
  write(6, 16, 0);
  write(7, 0, 0);
  gfx::latte::Opcodes ops;
  check(ops.scan(code(64)) && ops.cf.count() == 3 && ops.cf[19] && ops.cf[40] &&
        ops.alu[8] && ops.op2[25] && ops.op2.count() == 1 && ops.tex[16], "bounded shader inventory");
  check(!ops.scan(code(56)), "truncated TEX clause");
  check(!ops.scan(code(60)), "misaligned program size");
  write(1, 4, 8u << 26);
  check(!ops.scan(code(64)), "missing literal in ALU clause");
  write(4, 0, 0);
  check(!ops.scan(code(64)), "unterminated ALU group");
  write(4, 1u << 31, 16u << 13);
  check(ops.scan(code(64)) && ops.op3[16], "three-input ALU operation");
  write(2, 0xFFFFFFFF, 1u << 23);
  check(!ops.scan(code(64)), "overflowing texture clause start");
  write(2, 0, 0);
  write(3, 0, 0);
  check(!ops.scan(code(64)), "unterminated instruction list");

  gfx::DrawProbe probe;
  const uint32_t draw[] = {gfx::head(gfx::DRAW, 4), 4, 3, 0, 1};
  probe.submit(draw, 5);
  probe.submit(draw, 5);
  check(probe.bridge.occurrences(DrawIssue::ColorTarget) == 2, "probe counts repeated shader pairs");
  probe.report();
}

// A 4x4 guest viewport over an 8x8 cleared buffer. Two triangles with
// perspective-correct, interpolated color. No application-specific handles.
void raster() {
  constexpr auto color = SCREEN + 0x4000, vs = color + 0x100, ps = color + 0x300,
                 prog = color + 0x400, attrs = color + 0x500, stream = color + 0x600,
                 fetch = color + 0x700, vertices = color + 0x800, indices = color + 0x900,
                 viewport = color + 0xA00;
  auto floats = [](unsigned at, std::initializer_list<float> v) {
    for (auto f : v) { wr32(at, std::bit_cast<uint32_t>(f)); at += 4; }
  };
  auto shader = [](unsigned addr, unsigned a, unsigned b) {
    set(addr, {ppc::swapped(a), ppc::swapped(b)});
  };
  constexpr uint32_t swizzle = 0 | (1u << 3) | (2u << 6) | (3u << 9);
  constexpr uint32_t done = 40u << 23, end = 1u << 21;
  set(color, {surface::D2, 8, 8, 1, 1, 0x1A, 0, 2, 0, 0x19000000, 0, 0, 2});
  set(color + 0x74, {0, 0, 1});
  call("GX2CalcSurfaceSizeAndAlignment", {color});
  call("GX2InitColorBufferRegs", {color});
  // VS fetches two attributes, then exports position and color.
  set(vs + 0x0C, {1, 0xFFFFFF05});
  set(vs + 0x40, {2, 3, 1});
  set(vs + 0xD0, {24, prog, 0});
  shader(prog, 0, 19u << 23);
  shader(prog + 8, 60 | (1u << 13) | (1u << 15), done | swizzle);
  shader(prog + 16, (2u << 13) | (2u << 15), done | end | swizzle);
  // PS exports the interpolated input, with green/blue exchanged.
  set(ps + 0x10, {1, 5});
  set(ps + 0xA4, {8, prog + 32, 0});
  shader(prog + 32, 0, done | end | (2u << 3) | (1u << 6) | (3u << 9));
  set(attrs, {3, 0, 0, 0x80D, 0, 0, 0x00010405, 3, 1, 0, 8, 10, 0, 0, 0x00010203, 0});
  call("GX2InitFetchShaderEx", {fetch, stream, 2, attrs, 0, 0});
  floats(vertices, {-1, 1}); wr32(vertices + 8, 0x000000FF);
  floats(vertices + 12, {1, 1}); wr32(vertices + 20, 0xFF0000FF);
  floats(vertices + 24, {-1, -1}); wr32(vertices + 32, 0x00FF00FF);
  floats(vertices + 36, {1, -1}); wr32(vertices + 44, 0xFFFF00FF);
  set(indices, {1, 0x00020002, 0x00010003});
  floats(viewport, {2, 3, -2, 3, .5f, .5f});
  gfx::DrawBridge bridge;
  check(bridge.attach(), "raster observer installed");
  call("GX2Invalidate", {0x40, attrs, 64});
  call("GX2ClearColor", {color});
  call("GX2Invalidate", {0x40, vertices, 48});
  call("GX2SetColorBuffer", {color, 0});
  call("GX2SetViewportReg", {viewport});
  call("GX2SetScissor", {1, 1, 4, 4});
  call("GX2SetColorControl", {0xCC, 0, 0, 1});
  call("GX2SetTargetChannelMasks", {15, 0, 0, 0, 0, 0, 0, 0});
  call("GX2SetVertexShader", {vs});
  call("GX2SetPixelShader", {ps});
  call("GX2SetFetchShader", {fetch});
  call("GX2SetAttribBuffer", {0, 48, 12, vertices});
  auto screen = [&] {
    call("GX2CopyColorBufferToScanBuffer", {color, 1});
    call("GX2SwapScanBuffers");
    return bridge.presented(1);
  };
  const auto hash = state::hash_memory();
  call("GX2DrawEx", {6, 4, 0, 1});
  check(state::hash_memory() == hash, "draw leaves guest memory unchanged");
  const auto* frame = screen();
  if (!frame && bridge.render_error()) std::fprintf(stderr, "Renderer stopped at %s\n", bridge.render_error());
  check(frame && frame->width == 8 && frame->height == 8, "shader output reaches screen copy");
  check(bridge.rendered() == 1 && bridge.fragments() == 16 && !bridge.first_unrendered(), "shared edges covered once");
  auto sample = *bridge.last();
  sample.draw.issue = DrawIssue::ShaderExecution;
  sample.bindings.depth_control = 2;
  sample.bindings.color_control |= 1 << 8;
  gfx::latte::Raster probe(sample);
  check(probe.probe_fragment() && probe.fragments == 1, "bounded pre-depth and pre-blend fragment");
  gfx::Scanout invalidated;
  const uint32_t clear[] = {gfx::head(gfx::CLEAR_COLOR, 5),color,0,0,0,0};
  const uint32_t invalidate[] = {gfx::head(gfx::INVALIDATE, 3),0x40,0x19000004,4};
  const uint32_t before = os::rd32(0x19000004);
  check(invalidated.submit(clear, 6) && invalidated.submit(invalidate, 4), "a flush without a CPU write changes nothing");
  os::wr32(0x19000004, before + 1);
  // Small surfaces merge CPU cache lines on flush. The output suite
  // checks the merged pixels. Here check that rendering can resume.
  check(invalidated.submit(invalidate, 4) && invalidated.submit(clear, 6),
        "overlapping CPU write permits a new clear after the merge");
  os::wr32(0x19000004, before);
  for (unsigned y = 0; y < 8; ++y) for (unsigned x = 0; x < 8; ++x) {
    constexpr unsigned tones[] = {32, 96, 159, 223};
    const bool inside = x >= 1 && x < 5 && y >= 1 && y < 5;
    const uint32_t expected = inside ? (tones[x - 1] << 24) | (tones[y - 1] << 8) | 255 : 0xFF0000FF;
    check(frame->rgba[y * 8 + x] == expected, "exact axis gradient and untouched background");
  }
  call("GX2ClearColor", {color});
  call("GX2SetScissor", {2, 2, 2, 2});
  call("GX2DrawIndexedEx", {4, 6, 4, indices, 0, 1});
  frame = screen();
  check(frame && bridge.fragments() == 20 && frame->rgba[9] == 0xFF0000FF && frame->rgba[18] == 0x600060FF,
        "indexed triangles honor scissor and reset the old clear");
  // ALU moves a uniform register to r0.x. A second slot in the same
  // group reads old r0.x before the first operation overwrites it.
  set(ps + 0xA4, {32, prog + 32, 0});
  shader(prog + 32, 2, (8u << 26) | (1u << 18));
  shader(prog + 40, 0, done | end | swizzle);
  shader(prog + 48, 256, (25u << 7) | 16);
  shader(prog + 56, (1u << 31), (1u << 29) | (25u << 7) | 16);
  floats(viewport + 32, {.5f});
  call("GX2SetPixelUniformReg", {0, 1, viewport + 32});
  call("GX2DrawEx", {6, 4, 0, 1});
  frame = screen();
  check(frame && frame->rgba[18] == 0x806000FF, "ALU uses uniform registers and parallel reads");
  shader(prog + 56, 1u << 31, (1u << 29) | (0x24u << 7) | 16);
  call("GX2DrawEx", {6, 4, 0, 1});
  check(!screen() && bridge.render_error() && bridge.first_unrendered() == gfx::DRAW,
        "unsupported OP2 leaves no stale scanout");
}
}  // namespace

int main() {
  check(state::init(), "guest memory");
  rollback_sink();
  packets();
  collect();
  faults();
  shaders();
  raster();
  std::printf("PASS %u draw bridge checks\n", checks);
}
