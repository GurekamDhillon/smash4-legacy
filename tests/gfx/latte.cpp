// Direct Latte instructions in a synthetic memory map. No guest game needed.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../runtime/gfx/latte_shader.h"
#include "../../runtime/os/os.h"
#include "../../runtime/state/save.h"
#include <cstdio>
#include <cstdlib>
#include <string>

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
  std::array<Vec, 16> input;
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
  code(2, last, 0x24 << 7 | 16);
  check(!pixel.pixel(input, color) && std::string(pixel.fault) == "unsupported OP2 36", "unknown ALU opcode is named");

  // One operation on r0.x, or on r0.x and r0.y, checked against values worked out by hand.
  auto one = [&](unsigned op, float a, float b = 0) {
    code(0, 2, 8u << 26);
    code(2, last | (1u << 23), op << 7 | 16);        // second input: r0.y
    input[0] = {a, b, 0, 1};
    return pixel.pixel(input, color) ? color[0] : -99.f;
  };
  check(one(16, 1.75f) == .75f && one(16, -.25f) == .75f, "FRACT");
  check(one(17, -1.75f) == -1 && one(18, -1.75f) == -1 && one(20, -1.75f) == -2, "TRUNC, CEIL and FLOOR");
  check(one(19, 2.5f) == 2 && one(19, 3.5f) == 4, "RNDNE rounds halves to even");
  check(one(8, 2, 2) == 1 && one(8, 2, 3) == 0 && one(11, 2, 3) == 1, "SETE and SETNE");
  check(one(9, 2, 2) == 0 && one(10, 2, 2) == 1 && one(9, 3, 2) == 1, "SETGT and SETGE");
  check(one(97, 3) == 8 && one(99, 8) == 3 && one(102, 4) == .25f, "EXP, LOG and RECIP");
  check(one(105, 16) == .25f && one(106, 16) == 4, "RECIPSQRT and SQRT are different operations");
  check(one(101, 0) == 0 && one(104, 0) == 0 && one(100, 0) == std::numeric_limits<float>::max(), "reciprocals of zero");
  check(one(102, 0) == -99 && std::string(pixel.fault) == "pixel color that is no number", "infinite color export is refused");
  check(one(106, -1) == -99 && std::string(pixel.fault) == "nonfinite ALU result OP2 106", "invalid square root names its opcode");
  code(2, last, (102u << 7) | 16 | (1u << 31));
  input[0] = {0.f, .25f, 0, 1};
  check(pixel.pixel(input, color) && color[0] == 1, "saturate positive reciprocal infinity");
  input[0][0] = -0.f;
  check(pixel.pixel(input, color) && color[0] == 0, "saturate negative reciprocal infinity");
  code(0, 2, (8u << 26) | (1u << 18));
  code(2, last, (102u << 7) | 16);
  code(3, last | (1u << 23), (3u << 7) | 16);
  check(pixel.pixel(input, color) && color[0] == .25f, "max after a negative reciprocal infinity");
  input[0] = {0.f, 0.f, .75f, 1.f};
  code(3, last | (1u << 23), (1u << 7) | 16);
  check(pixel.pixel(input, color) && color[0] == 0.f, "legacy MUL of infinity by zero");
  code(3, last | (1u << 23), (2u << 7) | 16);
  check(!pixel.pixel(input, color), "IEEE MUL does not mask infinity times zero");
  code(3, last | (1u << 23), (2u << 10) | (16u << 13));
  check(pixel.pixel(input, color) && color[0] == .75f, "legacy MULADD of infinity by zero preserves the addend");
  input[0][1] = -2.f;
  code(3, last | (1u << 23), (2u << 7) | 16 | (1u << 31));
  check(pixel.pixel(input, color) && color[0] == 0, "saturate after scaling reciprocal infinity");
  code(3, last, (102u << 7) | 16);
  check(pixel.pixel(input, color) && color[0] == 0, "reciprocal after reciprocal infinity");
  code(3, last, (107u << 7) | 16);
  check(!pixel.pixel(input, color) && std::string(pixel.fault) == "nonfinite ALU input OP2 107", "no float-to-int conversion of infinity");
  auto three = [&](unsigned op, float a, float b, float c) {
    code(0, 2, 8u << 26);
    code(2, last | (1u << 23), (2u << 10) | op << 13);  // inputs r0.x, r0.y, r0.z
    input[0] = {a, b, c, 1};
    return pixel.pixel(input, color) ? color[0] : -99.f;
  };
  check(three(16, std::numeric_limits<float>::max(), 2, 0) == -99 &&
        std::string(pixel.fault) == "nonfinite ALU result OP3 16", "overflow names its three-input opcode");
  check(three(17, 2, 3, 1) == 14 && three(18, 2, 3, 1) == 28 && three(19, 2, 3, 1) == 3.5f, "scaled MULADD");
  check(three(24, 0, 5, 7) == 5 && three(24, 1, 5, 7) == 7, "CNDE");
  check(three(25, 0, 5, 7) == 7 && three(26, 0, 5, 7) == 5 && three(26, -1, 5, 7) == 7, "CNDGT and CNDGE");
  check(three(27, 1, 1, 1) == -99 && std::string(pixel.fault) == "unsupported OP3 27", "unknown three-input opcode is named");
  // Five operations at once: x, y, z, w and a scalar RECIP that also writes a component. Then PS reads it back.
  input[0] = {4, 2, 3, 5};
  code(0, 2, (8u << 26) | (5u << 18));
  code(2, 1u << 10, mov);                                            // r0.x = old y
  code(3, 0, mov | (1u << 29));                                      // r0.y = old x
  code(4, 3u << 10, mov | (2u << 29));                               // r0.z = old w
  code(5, last, (3u << 29) | (102u << 7) | 16);                      // r0.w = 1 / old x, scalar unit
  code(6, 255, mov);                                                 // r0.x = previous scalar
  code(7, last | 254 | (2u << 10), mov | (1u << 29));                // r0.y = previous vector z
  check(pixel.pixel(input, color) && color == Vec{.25f, 5, 5, .25f}, "scalar unit, PS and PV");
  // The same component twice in a group: the second goes to the scalar unit. A third has nowhere to go.
  code(0, 2, (8u << 26) | (1u << 18));
  code(2, 0, 25u << 7);                                              // no write, only PV
  code(3, last | (1u << 10), mov);
  check(pixel.pixel(input, color) && color[0] == 2, "second operation for one component");
  code(0, 2, (8u << 26) | (2u << 18));
  code(3, 0, 25u << 7); code(4, last, 25u << 7);
  check(!pixel.pixel(input, color), "three operations for one component");
  check(std::abs(one(110, .25f) - 1) < 1e-6f && std::abs(one(111, .5f) + 1) < 1e-6f, "SIN and COS take turns");

  // Integers, and moves that carry them. Literals follow the group they belong to.
  auto whole = [](int32_t v) { return std::bit_cast<float>(v); };
  auto ints = [&](unsigned op, int32_t a, int32_t b) {
    code(0, 2, (8u << 26) | (2u << 18));
    code(2, last | (1u << 23), op << 7 | 16);
    code(3, 248, mov | (1u << 29));                                  // the export wants plain numbers
    code(4, last, 108u << 7 | 16);                                   // r0.x = float(r0.x)
    input[0] = {whole(a), whole(b), 0, 1};
    return pixel.pixel(input, color) ? color[0] : -99.f;
  };
  check(ints(52, -7, 4) == -3 && ints(53, -7, 4) == -11, "ADD_INT and SUB_INT");
  check(ints(48, 12, 10) == 8 && ints(49, 12, 10) == 14 && ints(50, 12, 10) == 6 && ints(51, 12, 0) == -13, "AND, OR, XOR and NOT");
  check(ints(54, -2, 1) == 1 && ints(56, -2, 1) == -2 && ints(57, -2, 1) == 1, "signed and unsigned limits");
  check(ints(112, -8, 1) == -4 && ints(114, 3, 4) == 48 && ints(113, -8, 28) == 15, "shifts");
  check(ints(115, -3, 5) == -15 && ints(116, 1 << 20, 1 << 14) == 4, "MULLO and MULHI");
  check(ints(59, 1, -1) == -1 && ints(62, 1, -1) == 0, "true is minus one, signed and unsigned");
  code(0, 2, (8u << 26) | (3u << 18));
  code(2, last | (1u << 23), 13u << 7 | 16);                         // r0.x = r0.x > r0.y, all bits
  code(3, last | (253u << 13), 48u << 7 | 16);                       // r0.x &= bits of 0.75
  code(4, std::bit_cast<uint32_t>(.75f), 0);
  code(5, last, mov);
  input[0] = {2, 1, 0, 1};
  check(pixel.pixel(input, color) && color[0] == .75f, "comparison mask keeps a float");
  input[0] = {1, 2, 0, 1};
  check(pixel.pixel(input, color) && color[0] == 0, "comparison mask clears a float");
  code(0, 2, 8u << 26);
  code(2, last | (1u << 12), 52u << 7 | 16);
  check(!pixel.pixel(input, color), "a sign change on an integer is refused");
  code(2, last | (1u << 12) | (249u << 13), 28u << 13 | 248);
  check(!pixel.pixel(input, color), "a sign change on the integer condition is still refused");

  // if (r0.x > 0.5) r1 = (1, 0) else r1 = (0, 1). The clauses start at 16.
  auto cf_alu = [](unsigned type, unsigned units) { return type << 26 | (units - 1) << 18; };
  constexpr uint32_t one_r1 = mov | (1u << 21), y = 1u << 29, z = 2u << 29, w = 3u << 29;
  packet.draw.shaders[1].program.bytes = 256;
  Shader branch(packet, 1);
  code(0, 16, cf_alu(9, 1));                                         // push, then decide
  code(1, 3, 10u << 23 | 1);                                         // jump to the other side if nobody stays
  code(2, 17, cf_alu(8, 2));
  code(3, 5, 13u << 23 | 1);
  code(4, 19, cf_alu(10, 2));                                        // the other side, then pop
  code(5, 21, cf_alu(8, 2));
  code(6, 1u << 15, done | swizzle);
  code(16, last | (252u << 13), 33u << 7 | 4);                       // PRED_SETGT r0.x, 0.5
  code(17, 249, one_r1); code(18, last | 248, one_r1 | y);
  code(19, 248, one_r1); code(20, last | 249, one_r1 | y);
  code(21, 248, one_r1 | z); code(22, last | 249, one_r1 | w);
  auto taken = [&](float x) { input[0] = {x, 0, 0, 1}; return branch.pixel(input, color) ? color : Vec{-1, -1, -1, -1}; };
  check(taken(.75f) == Vec{1, 0, 0, 1} && taken(.25f) == Vec{0, 1, 0, 1} && taken(.5f) == Vec{0, 1, 0, 1}, "both sides of a branch");
  code(4, 19, cf_alu(8, 2));
  check(taken(.75f)[0] == -1 && std::string(branch.fault) == "program ends inside a branch", "missing pop");
  code(4, 19, cf_alu(11, 2));
  check(taken(.75f)[0] == -1 && std::string(branch.fault) == "branch stack is empty", "one pop too many");
  code(0, 16, cf_alu(9, 2));
  check(taken(.75f)[0] == -1 && std::string(branch.fault) == "ALU group after a branch decision", "decision must come last");

  // Predicate without a branch: r1.x = 1 where it holds, r1.y = 1 where it does not.
  code(0, 16, cf_alu(8, 6));
  code(1, 1u << 15, done | swizzle);
  code(16, 248, one_r1); code(17, 248, one_r1 | y); code(18, 248, one_r1 | z); code(19, last | 249, one_r1 | w);
  code(20, last | (252u << 13), 33u << 7 | 8);
  code(21, last | 249 | (3u << 29), one_r1);
  check(taken(.75f) == Vec{1, 0, 0, 1} && taken(.25f) == Vec{0, 0, 0, 1}, "selected when true");
  code(21, last | 249 | (2u << 29), one_r1 | y);
  check(taken(.75f) == Vec{0, 0, 0, 1} && taken(.25f) == Vec{0, 1, 0, 1}, "selected when false");
  code(0, 21, cf_alu(8, 1));
  check(taken(.75f)[0] == -1 && std::string(branch.fault) == "predicate never set", "predicate from nowhere");

  // for (i = 0; i < 5; ) { ++i; if (i == 3) continue; r1.x += 1/8; }
  code(0, 16, cf_alu(8, 4));
  code(1, 6, 6u << 23);                                              // LOOP_START_DX10
  code(2, 20, cf_alu(14, 2));                                        // break unless 5 > i
  code(3, 22, cf_alu(8, 1));
  code(4, 23, cf_alu(13, 2));                                        // continue unless i != 3
  code(5, 25, cf_alu(8, 2));
  code(6, 2, 5u << 23);                                              // LOOP_END
  code(7, 1u << 15, done | swizzle);
  code(16, 248, one_r1); code(17, 248, one_r1 | y); code(18, 248, one_r1 | z); code(19, last | 249, one_r1 | w);
  code(20, last | 253 | (1u << 13) | (1u << 23), 67u << 7 | 4);      // PRED_SETGT_INT 5, r1.y
  code(21, 5, 0);
  code(22, last | 1 | (1u << 10) | (250u << 13), 52u << 7 | 16 | (1u << 21) | y);
  code(23, last | 1 | (1u << 10) | (253u << 13), 69u << 7 | 4);      // PRED_SETNE_INT r1.y, 3
  code(24, 3, 0);
  code(25, last | 1 | (253u << 13), 16 | (1u << 21));                // r1.x += 0.125
  code(26, std::bit_cast<uint32_t>(.125f), 0);
  check(taken(0)[0] == .5f && std::bit_cast<int32_t>(color[1]) == 5, "loop with break and continue");
  code(2, 0, 0);
  check(taken(0)[0] == -1 && std::string(branch.fault) == "shader ran too long", "endless loop is stopped");
  code(2, 20, cf_alu(14, 2)); code(6, 3, 5u << 23);
  check(taken(0)[0] == -1 && std::string(branch.fault) == "loop end goes somewhere else", "loop end checked");
  packet.draw.shaders[1].program.bytes = 128;
  code(1, 0, done | swizzle);
  input[0] = {4, 2, 3, 5};
  // MAX4 fills all components; a pixel kill reports no color.
  code(0, 2, (8u << 26) | (3u << 18));
  for (unsigned i = 0; i < 4; ++i) code(2 + i, (i == 3 ? last : 0) | (i << 10), (i << 29) | (83u << 7) | 16);
  check(pixel.pixel(input, color) && color == Vec{5,5,5,5}, "MAX4");
  code(0, 2, 8u << 26);
  code(2, last | (1u << 23), 45u << 7);
  input[0] = {1, 2, 0, 1};
  check(pixel.pixel(input, color) && !pixel.killed && color[0] == 1, "KILLGT keeps the pixel");
  input[0] = {3, 2, 0, 1};
  check(pixel.pixel(input, color) && pixel.killed, "KILLGT drops the pixel");
  input[0] = {1, 2, 0, 1};
  check(pixel.pixel(input, color) && !pixel.killed, "a kill does not reach the next pixel");
  code(0, 0, 18u << 23);
  check(!pixel.pixel(input, color), "unsupported subroutine call");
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
  std::array<uint64_t, 64> drawn;
  drawn.fill(0xFF00FF00);                                            // green, alpha last
  Sampler::Picture picture{drawn.data(), texels, 8, 8, 0x1A, 2};
  alias.render_targets[0].picture = &picture;
  check(alias.pixel(input, color) && color == Vec{0,1,0,1}, "sample the renderer's own picture");
  for (auto field : {&Sampler::Picture::base, &Sampler::Picture::pitch, &Sampler::Picture::rows, &Sampler::Picture::format,
                     &Sampler::Picture::mode}) {
    auto other = picture;
    ++(other.*field);
    Shader different(packet, 1);
    different.render_targets[0] = {texels, 256, &other};
    check(!different.pixel(input, color), "the texture must be exactly that picture");
    different.render_targets[0].written = true;
    Shader through(packet, 1);
    through.render_targets = different.render_targets;
    check(through.pixel(input, color) && color == Vec{.5f,0,.5f,1}, "otherwise it is read from memory");
  }
  ps.textures[0][5] = 1 << 4;
  Shader mip(packet, 1);
  check(!mip.pixel(input, color), "unsupported array slice");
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
  // BC3: eight-step alpha block, then a color block that must stay four-color although its first end is the smaller.
  ps.textures[0][1] = 31u | (0x33u << 26);
  wr32(texels, 0x00FF0200);                                          // ends 0 and 255: five steps, code 2 = 1/5
  wr32(texels + 4, 0);
  wr32(texels + 8, 0x1F0000F8);                                      // blue, red
  wr32(texels + 12, 0x03000000);                                     // first pixel: code 3
  check(Shader(packet, 1).pixel(input, color) && color == Vec{2.f/3,0,1.f/3,.2f}, "BC3 alpha and four-color block");
  // BC2: the same colors with four plain bits of alpha per pixel.
  ps.textures[0][1] = 31u | (0x32u << 26);
  wr32(texels, 0xF9000000);
  check(Shader(packet, 1).pixel(input, color) && color == Vec{2.f/3,0,1.f/3,.6f}, "BC2 first alpha");
  input[0][0] = 1.f/32;
  check(Shader(packet, 1).pixel(input, color) && color[3] == 1, "BC2 second alpha");
  // Attribute formats, from bytes 80 01 7F FF 00 10 F0 00. A NaN result means the format or byte order is refused.
  const uint8_t bytes[] = {0x80, 0x01, 0x7F, 0xFF, 0x00, 0x10, 0xF0, 0x00};
  auto part = [&](uint32_t format, unsigned k, uint32_t endian = 3) {
    const auto f = gfx::VertexFormat::of(format);
    return f.supports(endian) && k < f.parts ? f.read(bytes, k, endian) : missing;
  };
  auto as_int = [](float v) { return std::bit_cast<int32_t>(v); };
  check(as_int(part(0x10A, 0)) == 0x80 && as_int(part(0x30A, 0)) == -128 && as_int(part(0x10A, 0, 2)) == 0xFF, "UINT, SINT and byte order of 8_8_8_8");
  check(part(0x20A, 0) == -1 && part(0x20A, 1) == 1 / 127.f && part(0x20A, 2) == 1 && part(0x80A, 0) == 128 && part(0xA0A, 3) == -1, "SNORM and scaled 8_8_8_8");
  check(part(7, 0) == 32769 / 65535.f && part(0x207, 1) == 32767 / 32767.f && as_int(part(0x307, 0, 0)) == 0x180, "16_16 in both byte orders");
  check(as_int(part(0x105, 0)) == int32_t(0x80017FFF) && as_int(part(0x105, 0, 0)) == int32_t(0xFF7F0180) && absent(part(5, 0)), "32-bit integers, and no 32-bit fractions");
  check(as_int(part(0x10B, 0)) == 0x3FF && as_int(part(0x10B, 1)) == 0x05F && as_int(part(0x10B, 2)) == 0 && as_int(part(0x10B, 3)) == 2, "10_10_10_2");
  check(absent(part(0x80A, 0, 1)) == false && absent(part(0x9, 0)) && absent(part(0x13F, 0)) && absent(part(0x906, 0)), "unknown formats");

  // A palette of three rows, chosen by a register: with an address register, then with a fetch.
  for (unsigned i = 0; i < 12; ++i) wr32(block + i * 4, ppc::swapped(std::bit_cast<uint32_t>(float(10 * (i / 4) + i % 4))));
  ps.blocks[2] = {block, 48, 0};
  packet.draw.shaders[1].program.bytes = 256;
  Shader palette(packet, 1);
  auto pick = [&](float x) { input[0] = {x, 0, 0, 1}; return palette.pixel(input, color) ? color : Vec{-1, -1, -1, -1}; };
  code(0, 16 | (2u << 22) | (1u << 30), cf_alu(8, 5));
  code(1, 0, done | swizzle);
  code(16, last, 22u << 7 | y);                                      // MOVA_FLOOR AR.y = r0.x
  for (unsigned i = 0; i < 4; ++i) code(17 + i, (i == 3 ? last : 0) | 128 | 512 | (i << 10) | (1u << 26), mov | (i << 29));
  check(pick(0) == Vec{0, 1, 2, 3} && pick(1.9f) == Vec{10, 11, 12, 13} && pick(2) == Vec{20, 21, 22, 23}, "address register picks a row");
  check(pick(3)[0] == -1 && pick(-1)[0] == -1, "row outside the block");
  code(17, 128 | 512, mov);
  check(pick(0)[0] == -1, "address register never set");
  code(0, 16, cf_alu(8, 1));
  code(1, 18, 2u << 23);
  code(2, 0, done | swizzle);
  code(16, last, 107u << 7 | 16);                                    // r0.x = int(r0.x)
  code(18, 2u << 5 | (0x82u << 8), (swizzle << 9) | (1u << 21)); code(19, 0, 0);
  check(pick(0) == Vec{0, 1, 2, 3} && pick(2) == Vec{20, 21, 22, 23}, "fetch picks a row");
  check(pick(3)[0] == -1 && std::string(palette.fault) == "vertex fetch outside its uniform block", "fetch outside the block");
  packet.draw.shaders[1].program.bytes = 128;
  std::printf("PASS %u shader checks\n", checks);
}
