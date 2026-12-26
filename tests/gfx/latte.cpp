// Direct Latte instructions in a synthetic memory map. No guest game needed.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../runtime/gfx/latte_shader.h"
#include "../../runtime/os/os.h"
#include "../../runtime/state/save.h"
#include <cstdio>
#include <cstdlib>

namespace {
unsigned checks = 0;
void check(bool ok, const char* what) {
  if (!ok) { std::fprintf(stderr, "FAIL after %u checks: %s\n", checks, what); std::exit(1); }
  ++checks;
}
}

int main() {
  using namespace gfx::latte;
  using os::wr32;
  check(state::init(), "guest memory");
  constexpr unsigned base = 0x10010000, program = base + 0x200, vertices = base + 0x400, block = base + 0x500;
  auto code = [](unsigned i, uint32_t a, uint32_t b) {
    wr32(program + i * 8, ppc::swapped(a));
    wr32(program + i * 8 + 4, ppc::swapped(b));
  };
  constexpr uint32_t swizzle = 0 | (1u << 3) | (2u << 6) | (3u << 9);
  constexpr uint32_t done = (40u << 23) | (1u << 21);
  constexpr uint32_t mov = 25u << 7 | 16u, last = 1u << 31;
  gfx::DrawPacket packet;
  packet.draw.max_vertex = 1;
  packet.draw.instances = 1;
  packet.bindings.stages[0].descriptor = base;
  packet.draw.shaders[0].program = {program, 32, 0};
  packet.draw.inputs[0] = {3, 0, 0, 0x80D, 0x00010405, 3, 0, 8};
  packet.bindings.buffers[0] = {vertices, 16, 8};
  wr32(base + 0x40, 1); wr32(base + 0x44, 3);
  wr32(vertices + 8, std::bit_cast<uint32_t>(1.5f));
  wr32(vertices + 12, std::bit_cast<uint32_t>(-.5f));
  code(0, 0, 19u << 23);
  code(1, 60 | (1u << 13) | (1u << 15), done | swizzle);
  Shader vertex(packet, 0);
  Output out;
  check(vertex.vertex(1, 0, out) && out.position == Vec{1.5f, -.5f, 0, 1}, "vertex fetch, stride, position and swizzle");
  check(!vertex.vertex(2, 0, out), "vertex bound");
  packet.draw.inputs[0].location = 1;
  check(!vertex.vertex(1, 0, out), "missing semantic");
  packet.draw.inputs[0].location = 3;
  packet.draw.inputs[0].format = 0x808;
  packet.draw.inputs[0].bytes = 4;
  wr32(vertices, 0x3C00B800);
  check(vertex.vertex(0, 0, out) && out.position == Vec{1.f,-.5f,0,1}, "half-float texture coordinates");
  wr32(vertices, 0x00018000);
  check(vertex.vertex(0, 0, out) && out.position[0] == std::ldexp(1.f,-24) && std::signbit(out.position[1]),
        "half-float subnormal and negative zero");
  wr32(vertices, 0x7C000000);
  check(!vertex.vertex(0, 0, out), "infinite half-float coordinate");
  packet.draw.shaders[1].program = {program, 128, 0};
  auto& ps = packet.bindings.stages[1];
  ps.blocks[2] = {block, 16, 0};
  wr32(block, ppc::swapped(std::bit_cast<uint32_t>(.5f)));
  ps.register_set.set(0);
  ps.registers[0] = std::bit_cast<uint32_t>(.25f);
  std::array<Vec, 8> input;
  input.fill(unbound);
  input[0] = {.125f, .25f, .5f, 1};
  Vec color;
  Shader pixel(packet, 1);
  code(0, 2 | (2u << 22) | (1u << 30), (8u << 26) | (2u << 18));
  code(1, 0, done | swizzle);
  code(2, 128, mov);
  code(3, 256, mov | (1u << 29));
  code(4, last, mov | (2u << 29));
  check(pixel.pixel(input, color) && color == Vec{.5f,.25f,.125f,1}, "parallel ALU, block and uniform register");
  ps.blocks[2].bytes = 3;
  check(!pixel.pixel(input, color), "short uniform block");
  ps.blocks[2].bytes = 16;
  code(0, 2, (8u << 26) | (1u << 18));
  code(2, last | 253, mov);
  code(3, std::bit_cast<uint32_t>(.875f), 0);
  check(pixel.pixel(input, color) && color[0] == .875f, "inline literal");
  code(0, 2, (8u << 26) | (3u << 18));
  for (unsigned i = 0; i < 4; ++i)
    code(2 + i, (i == 3 ? last : 0) | (i << 10) | (249u << 13), (i << 29) | (80u << 7) | 16);
  check(pixel.pixel(input, color) && color == Vec{1.875f,1.875f,1.875f,1.875f}, "DOT4 reduction");
  code(0, 2, (8u << 26));
  code(2, last | (252u << 13), (16u << 13) | 252);
  check(pixel.pixel(input, color) && color[0] == .5625f, "MULADD");
  code(2, last | 254, mov);
  check(!pixel.pixel(input, color), "previous vector reset between fragments");
  code(2, last, 0x10 << 7 | 16);
  check(!pixel.pixel(input, color), "unknown ALU opcode");
  code(0, 0, 10u << 23);
  check(!pixel.pixel(input, color), "unsupported jump");
  // A single, microtiled RGBA8 texture. Its first horizontal neighbor is
  // four bytes away. Verify point and linear samples plus channel routing.
  const unsigned texels = base + 0x1000;
  wr32(texels, 0xFF0000FF); wr32(texels + 4, 0x0000FFFF);
  ps.textures[0] = {1 | (2u << 3) | (7u << 19), 7u | (0x1Au << 26), texels, texels, swizzle << 16, 0, 0};
  ps.samplers[0][0] = 2 | (2 << 3);
  ps.sampler_set.set(0);
  code(0, 2, 1u << 23);
  code(1, 1u << 15, done | swizzle);
  code(2, 16, 1 | (swizzle << 9) | (3u << 28));
  code(3, 1u << 23, 0);
  input[0] = {.125f,.0625f,0,1};
  Shader point(packet, 1);
  check(point.pixel(input, color) && color == Vec{0,0,1,1}, "nearest texel");
  ps.samplers[0][0] |= (1 << 9) | (1 << 12);
  Shader linear(packet, 1);
  check(linear.pixel(input, color) && color == Vec{.5f,0,.5f,1}, "bilinear interpolation");
  Shader alias(packet, 1);
  alias.render_targets[0] = {texels, 256};
  check(!alias.pixel(input, color), "reject stale guest bytes for a renderer-owned target");
  ps.textures[0][5] = 1;
  Shader mip(packet, 1);
  check(!mip.pixel(input, color), "unsupported mip selection");
  ps.samplers[0][0] = 2 | (2 << 3);
  ps.textures[0][5] = 0;
  ps.textures[0][1] = 7u | (0x19u << 26);
  wr32(texels, 0xFF0300C0);
  input[0] = {0,0,0,1};
  check(Shader(packet, 1).pixel(input, color) && color == Vec{1,0,0,1}, "R10 G10 B10 A2");
  ps.textures[0][0] = 1 | (2u << 3) | (3u << 8) | (31u << 19);
  ps.textures[0][1] = 31u | (0x31u << 26);
  wr32(texels, 0x00F81F00);
  wr32(texels + 4, 0xE4000000);
  Shader bc1(packet, 1);
  check(bc1.pixel(input, color) && color == Vec{1,0,0,1}, "BC1 first RGB565 endpoint");
  input[0][0] = 1.f/32;
  check(bc1.pixel(input, color) && color == Vec{0,0,1,1}, "BC1 second RGB565 endpoint");
  input[0][0] = 2.f/32;
  check(bc1.pixel(input, color) && color == Vec{2.f/3,0,1.f/3,1}, "BC1 interpolated entry");
  wr32(texels, 0x0000FFFF);
  input[0][0] = 3.f/32;
  check(bc1.pixel(input, color) && color == Vec{0,0,0,0}, "BC1 one-bit alpha");
  ps.textures[0][1] = 31u | (0x34u << 26);
  wr32(texels, 0xFF000200);
  wr32(texels + 4, 0);
  input[0][0] = 0;
  check(Shader(packet, 1).pixel(input, color) && color == Vec{6.f/7,0,0,1}, "BC4 seven-step table");
  ps.textures[0][1] = 31u | (0x35u << 26);
  wr32(texels + 8, 0x00FF0700);
  wr32(texels + 12, 0);
  check(Shader(packet, 1).pixel(input, color) && color == Vec{6.f/7,1,0,1}, "BC5 paired channels");
  std::printf("PASS %u shader checks\n", checks);
}
