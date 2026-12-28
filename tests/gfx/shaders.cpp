// Random shader programs, run by the interpreter and as SPIR-V on a graphics card. Every register they leave behind must
// have the same 32 bits. Then the operations a card may round differently, one at a time, within a small distance.
//
//     shaders [programs] [first seed]
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../runtime/gfx/draw_bridge.h"
#include "../../runtime/gfx/vulkan_draw.h"
#include "../../runtime/os/os.h"
#include "../../runtime/state/save.h"
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <random>
#include <string>

namespace {
using os::wr32;
constexpr uint32_t BASE = 0x10040000, COLOR = BASE, VS = BASE + 0x500, PS = BASE + 0x700, PROG = BASE + 0x1000, ATTRS = BASE + 0x900,
                   STREAM = BASE + 0xA00, FETCH = BASE + 0xB00, VERTS = BASE + 0xC00, VIEW = BASE + 0xD00, BLOCKS = BASE + 0xD20, UNIFORM = BASE + 0xE00, LOOPS = BASE + 0xF00,
                   IMAGE = 0x19000000;
constexpr uint32_t DONE = 40u << 23, END = 1u << 21, XYZW = 0 | 1u << 3 | 2u << 6 | 3u << 9, LAST = 1u << 31;
uint32_t call(const char* name, std::initializer_list<uint32_t> args = {}, std::initializer_list<double> floats = {}) {
  const auto fn = os::function("gx2", name);
  if (!fn) { std::fprintf(stderr, "no %s\n", name); std::exit(2); }
  ppc::Context c{};
  c.r[1] = 0x10080000;
  unsigned r = 3, f = 1;
  for (auto a : args) c.r[r++] = a;
  for (auto v : floats) c.f[f++].ps0 = v;
  fn(c, ppc::g_memory);
  return c.r[3];
}
void set(uint32_t at, std::initializer_list<uint32_t> words) { for (auto w : words) { wr32(at, w); at += 4; } }
void code(uint32_t at, uint32_t a, uint32_t b) { set(PROG + at * 8, {ppc::swapped(a), ppc::swapped(b)}); }

std::mt19937 dice;
unsigned roll(unsigned n) { return dice() % n; }
float number() {
  static constexpr float plain[] = {0, 1, -1, .5f, 2, -2, 3.75f, -0.f, 100, 1e-3f};
  if (!roll(3)) return plain[roll(std::size(plain))];
  return (float(dice() >> 8) / float(1 << 24) - .5f) * float(1 << roll(8));
}
uint32_t integer() { return roll(2) ? roll(20) - 8 : dice(); }

// Writes a program into PROG. General registers 0 to 3 are read and written. Each component is known to hold a float or an
// integer, so that no float operation sees the tiny numbers integers look like: chips do not agree on those.
class Writer {
public:
  std::array<bool, 16> whole{};                  // component holds an integer
  uint32_t flow = 64, clause = 128;              // PROG words: control flow, then clauses. The program starts at 64
  unsigned depth = 0, counted = 0;               // counted: loop constants given out, of 32
  bool predicate = false;

  struct Operand { uint32_t bits; bool ok; };
  std::vector<uint32_t> literals;
  std::array<int, 5> before{-1, -1, -1, -1, -1}; // what the last group left: -1 nothing, 0 float, 1 integer
  Operand source(bool integers) {
    for (int tries = 0; tries < 20; ++tries) {
      const uint32_t part = roll(4);
      switch (roll(6)) {
        case 0: case 1: { const unsigned r = roll(4); if (whole[r * 4 + part] == integers) return {r | part << 10, true}; break; }
        case 2: if (literals.size() < 4) { literals.push_back(integers ? integer() : std::bit_cast<uint32_t>(number())); return {253u | uint32_t(literals.size() - 1) << 10, true}; } break;
        case 3: return {(integers ? 128u + 8 : 128u) + roll(8) | part << 10, true};             // uniform block: rows 0 to 7 floats, 8 to 15 integers
        case 4: { const unsigned p = roll(5); if (before[p] == int(integers)) return {p == 4 ? 255u : 254u | p << 10, true}; break; }
        default: return {integers ? 248u + roll(4) / 2 * 2 : (const uint32_t[]){248, 249, 252, 248}[roll(4)], !integers || true};
      }
    }
    return {248, true};
  }
  static uint32_t sign(uint32_t s) { return roll(4) ? s : s | 1u << 12; }
  void alu(uint32_t type, bool deciding, bool predicated = false) {
    const uint32_t start = clause;
    before = {-1, -1, -1, -1, -1};
    const unsigned groups = deciding ? 1 : 1 + roll(3);
    for (unsigned g = 0; g < groups; ++g) {
      literals.clear();
      auto next = whole;
      std::array<int, 5> left{-1, -1, -1, -1, -1};
      const unsigned count = deciding ? 1 : 1 + roll(5);
      unsigned lanes = 0, named = 0;
      const bool dot = !deciding && count >= 4 && !roll(4);
      const bool cube = dot && !roll(3);              // the same shape of group: which side of a cube a direction hits
      for (unsigned i = 0; i < count; ++i) {
        const bool fifth = i == 4;
        const unsigned lane = fifth ? roll(4) : dot ? i : i;
        const uint32_t end = i + 1 == count ? LAST : 0;
        uint32_t a, b;
        bool result = false;
        if (deciding) {
          const bool integers = roll(2);
          const unsigned op = integers ? 66 + roll(4) : 32 + roll(4);
          a = source(integers).bits | source(integers).bits << 13; b = op << 7 | (predicated ? 8 : 4);
        } else if (dot && !fifth) {
          a = sign(source(false).bits) | sign(source(false).bits) << 13; b = (cube ? 82 : 80) << 7 | 16 | roll(4) << 21 | lane << 29;
        } else if (!fifth && !roll(4)) {                              // three inputs
          static constexpr unsigned ops[] = {16, 17, 18, 19, 20, 21, 24, 25, 26, 28, 29, 30};
          const unsigned op = ops[roll(std::size(ops))];
          const bool test = op >= 28, value = op >= 24 && roll(2);
          result = value;
          a = source(test).bits | source(op >= 24 ? value : false).bits << 13;
          b = source(op >= 24 ? value : false).bits | op << 13 | roll(4) << 21 | lane << 29;
        } else {
          const bool integers = roll(2);
          if (integers && fifth) {
            static constexpr unsigned ops[] = {108, 109, 115, 116, 117, 118, 52};
            const unsigned op = ops[roll(std::size(ops))];
            result = op > 109 || op == 52;
            a = source(true).bits | source(true).bits << 13; b = op << 7;
          } else if (integers) {
            static constexpr unsigned ops[] = {25, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 112, 113, 114};
            const unsigned op = ops[roll(std::size(ops))];
            result = true;
            a = source(true).bits | source(true).bits << 13; b = op << 7;
          } else {
            static constexpr unsigned ops[] = {0, 1, 2, 3, 4, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 25, 107};
            const unsigned op = fifth ? 107 : ops[roll(std::size(ops) - 1)];
            result = (op >= 12 && op <= 15) || op == 107;
            a = sign(source(false).bits) | sign(source(false).bits) << 13; b = op << 7 | (roll(4) ? 0 : 1);
            if (!result && !roll(4)) b |= roll(4) << 5;
            if (!result && !roll(5)) b |= LAST;
          }
          b |= 16 | roll(4) << 21 | lane << 29;
        }
        // One write for each component in a group
        const unsigned to = (b >> 21 & 127) * 4 + (b >> 29 & 3);
        if (!deciding) {
          const bool three = b >> 15 & 7 && (b >> 13 & 31) >= 16;
          if (lanes >> to & 1 && !(three || dot)) b &= ~16u;
          else if (lanes >> to & 1) { b = 25u << 7 | lane << 29; a = 248; result = false; }     // same place twice: nothing instead
          if (three || (b & 16)) {
            // Under a predicate the old value may stay, so the kind must not change.
            if (predicate && !dot && whole[to] == result && !roll(4)) a |= (2 + roll(2)) << 29;
            next[to] = result; lanes |= 1u << to;
          }
        }
        left[fifth ? 4 : lane] = a >> 29 & 3 ? -1 : result;
        code(clause++, a | end, b);
        named = std::max(named, gfx::latte::Pair{a, b}.literals() * 2);
      }
      literals.resize(std::min<size_t>(literals.size() + 1 & ~1u, named));   // only those an instruction still names
      if (dot) for (unsigned k = 0; k < 4; ++k) left[k] = 0;
      for (unsigned i = 0; i < literals.size(); i += 2) code(clause++, literals[i], i + 1 < literals.size() ? literals[i + 1] : 0);
      whole = next; before = left;
    }
    code(flow++, (start - 64) | 2u << 30, type << 26 | (clause - start - 1) << 18);
  }
  // Both sides of a branch must agree on the kinds: the merge turns every component that differs into a float.
  void settle(const std::array<bool, 16>& other, uint32_t type) {
    const uint32_t start = clause;
    for (unsigned i = 0; i < 16; ++i) code(clause++, (whole[i] == other[i] ? i / 4 | (i & 3) << 10 : 249u) | LAST, 25u << 7 | 16 | (i / 4) << 21 | (i & 3) << 29);
    for (unsigned i = 0; i < 16; ++i) if (whole[i] != other[i]) whole[i] = false;
    code(flow++, start - 64, type << 26 | (clause - start - 1) << 18);
  }
  void body(unsigned length) {
    for (unsigned i = 0; i < length; ++i) {
      const unsigned what = depth < 3 ? roll(8) : 7;
      if (what == 0) {                           // if, else
        alu(9, true);
        ++depth;
        const auto entry = whole;
        body(1 + roll(2));
        settle(entry, 8);
        const auto taken = whole;
        // The other side starts from the state before, with the same components given up.
        code(flow++, 0, 13u << 23 | 1);
        whole = entry;
        body(1 + roll(2));
        settle(taken, 8);
        code(flow++, 0, 14u << 23 | 1);
        const uint32_t start = clause;           // where one side gave a component up, both do
        for (unsigned k = 0; k < 16; ++k) if (taken[k] != whole[k] || taken[k] != entry[k]) { code(clause++, 249 | LAST, 25u << 7 | 16 | (k / 4) << 21 | (k & 3) << 29); whole[k] = false; }
        if (clause != start) code(flow++, start - 64, 8u << 26 | (clause - start - 1) << 18);
        --depth;
        predicate = false;
      } else if (what == 1) { alu(8, true, true); predicate = true; }
      else if (what == 2 && !depth) loop();
      else alu(8, false);
    }
  }
  // Register 4 counts, so the body cannot touch it. One leaves early, one turn is cut short.
  void loop() {
    const unsigned turns = 1 + roll(5), cut = roll(6);
    auto one = [&](uint32_t type, std::initializer_list<std::pair<uint32_t, uint32_t>> words, unsigned extra = 0) {
      const uint32_t start = clause;
      for (const auto& [a, b] : words) code(clause++, a, b);
      code(flow++, start - 64, type << 26 | (clause - start - 1) << 18);
      (void)extra;
    };
    one(8, {{248 | LAST, 25u << 7 | 16 | 4u << 21}});
    const uint32_t head = flow, constant = counted++;
    const bool counts = constant < 32 && roll(2);                    // by a constant, or until a break
    const unsigned step = roll(3), first = roll(4 - std::min(3u, (turns - 1) * step));
    const bool inside = first + (turns - 1) * step < 4;              // the index names one of the registers 0 to 3
    if (constant < 32) { set(LOOPS + constant * 8, {constant * 4, turns | first << 12 | step << 24}); set(PS + 0xC8, {constant + 1, LOOPS}); }
    code(flow++, 0, counts ? 4u << 23 | constant << 3 : 6u << 23);
    ++depth;
    if (!counts) one(14, {{253 | 4u << 13 | LAST, 67u << 7 | 4}, {turns, 0}});    // stay while turns > r4.x
    else if (const unsigned k = roll(4); inside && whole[k] == whole[4 + k] && whole[k] == whole[8 + k] && whole[k] == whole[12 + k])
      one(8, {{whole[k] ? 512 | k << 10 | 4u << 13 | 4u << 26 | LAST : 252 | 4u << 26 | LAST, (whole[k] ? 50u : 25u) << 7 | 16 | 1u << 28 | k << 29}});
    one(8, {{4 | 250u << 13 | LAST, 52u << 7 | 16 | 4u << 21}});
    one(13, {{4 | 253u << 13 | LAST, 69u << 7 | 4}, {cut, 0}});      // next turn when r4.x == cut
    const auto entry = whole;
    const bool had = predicate;
    predicate = false;
    alu(8, false);
    settle(entry, 8);
    // What changed kind is a float now, but the next turn starts with the old kind: put a harmless integer back.
    const uint32_t start = clause;
    for (unsigned k = 0; k < 16; ++k) if (whole[k] != entry[k]) { code(clause++, (entry[k] ? 250u : 249u) | LAST, 25u << 7 | 16 | (k / 4) << 21 | (k & 3) << 29); whole[k] = entry[k]; }
    if (clause != start) code(flow++, start - 64, 8u << 26 | (clause - start - 1) << 18);
    code(flow++, head + 1 - 64, 5u << 23);
    --depth;
    predicate = had && false;
  }
  // Sends one register out as two halves of 16 bits for each component, as exact floats.
  void finish(unsigned gpr) {
    const uint32_t start = clause;
    for (unsigned k = 0; k < 4; ++k) {
      code(clause++, gpr | k << 10 | 253u << 13 | LAST, 48u << 7 | 16 | 5u << 21 | k << 29); code(clause++, 0xFFFF, 0);
      code(clause++, gpr | k << 10 | 253u << 13 | LAST, 113u << 7 | 16 | 6u << 21 | k << 29); code(clause++, 16, 0);
    }
    for (unsigned r : {5u, 6u}) for (unsigned k = 0; k < 4; ++k) code(clause++, r | k << 10 | LAST, 109u << 7 | 16 | r << 21 | k << 29);
    code(flow++, start - 64, 8u << 26 | (clause - start - 1) << 18);
    const uint32_t xy = 0 | 1u << 3 | 4u << 6 | 5u << 9, zw = 2 | 3u << 3 | 4u << 6 | 5u << 9;
    code(flow++, 0 | 5u << 15, 39u << 23 | xy); code(flow++, 1 | 5u << 15, 39u << 23 | zw);
    code(flow++, 2 | 6u << 15, 39u << 23 | xy); code(flow++, 3 | 6u << 15, DONE | END | zw);
  }
};

struct Result { bool ok = false; std::string why; std::array<uint32_t, 4> bits{}; };
Result run(gfx::Card* card, uint32_t size) {
  gfx::DrawBridge bridge;
  bridge.use(card);
  bridge.attach();
  call("GX2SetTargetChannelMasks", {15, 15, 15, 15, 0, 0, 0, 0});
  for (uint32_t i = 0; i < 4; ++i) call("GX2SetColorBuffer", {COLOR + i * 0x100, i});
  call("GX2SetViewportReg", {VIEW}); call("GX2SetScissor", {0, 0, 1, 1}); call("GX2SetColorControl", {0xCC, 0, 0, 1});
  call("GX2SetVertexShader", {VS}); call("GX2SetPixelShader", {PS}); call("GX2SetFetchShader", {FETCH});
  call("GX2SetAttribBuffer", {0, 20 * 3, 20, VERTS}); call("GX2SetPixelUniformBlock", {0, 256, UNIFORM});
  set(PS + 0xA4, {size * 8, PROG + 64 * 8, 1});
  call("GX2DrawEx", {4, 3, 0, 1});
  Result r;
  std::array<std::vector<uint64_t>, 4> p;
  for (uint32_t i = 0; i < 4; ++i) if (!bridge.inspect(COLOR + i * 0x100, p[i])) { r.why = bridge.render_error() ? bridge.render_error() : "no pixels"; return r; }
  r.ok = true;
  for (unsigned k = 0; k < 4; ++k) {
    auto half = [&](unsigned from) { return uint32_t(std::bit_cast<float>(uint32_t(p[from + k / 2][0] >> (k % 2 * 32)))); };
    r.bits[k] = half(0) | half(2) << 16;
  }
  return r;
}
}  // namespace

int main(int argc, char** argv) {
  const unsigned programs = argc > 1 ? std::atoi(argv[1]) : 2000, seed = argc > 2 ? std::atoi(argv[2]) : 1;
  if (!state::init()) return 2;
  std::string why;
  gfx::Card* card = gfx::open_vulkan(why, true);
  if (!card) { std::printf("SKIPPED: %s\n", why.c_str()); return 3; }
  std::printf("comparing with %s\n", card->fault());
  for (uint32_t i = 0; i < 4; ++i) {
    const uint32_t at = COLOR + i * 0x100;
    set(at, {surface::D2, 8, 8, 1, 1, 0x81E, 0, 2, 0, IMAGE + i * 0x10000, 0, 0, 2}); set(at + 0x74, {0, 0, 1});
    call("GX2CalcSurfaceSizeAndAlignment", {at}); call("GX2InitColorBufferRegs", {at});
  }
  set(VS + 0x0C, {1, 0xFFFFFF05}); set(VS + 0x40, {2, 3, 1}); set(VS + 0xD0, {24, PROG, 1});
  code(0, 0, 19u << 23); code(1, 60 | 1u << 13 | 1u << 15, DONE | XYZW); code(2, 2u << 13 | 2u << 15, DONE | END | XYZW);
  set(PS + 0x10, {1, 5}); set(PS + 0xD0, {0, 0});
  set(ATTRS, {3, 0, 0, 0x80D, 0, 0, 0x00010405, 3, 1, 0, 8, 0x811, 0, 0, 0x00010205, 3});
  call("GX2InitFetchShaderEx", {FETCH, STREAM, 2, ATTRS, 0, 0});
  const float view[] = {4, 4, -4, 4, .5f, .5f};
  for (int i = 0; i < 6; ++i) wr32(VIEW + i * 4, std::bit_cast<uint32_t>(view[i]));

  // Two small programs reduced from seeds 494 and 624 on an Intel UHD 630.
  // Keep them independent of changes to the random generator.
  unsigned regressions = 0;
  const float place[][2] = {{-1, 1}, {-1, -3}, {3, 1}};
  for (int v = 0; v < 3; ++v) {
    for (int k = 0; k < 2; ++k) wr32(VERTS + v * 20 + k * 4, std::bit_cast<uint32_t>(place[v][k]));
    for (int k = 0; k < 3; ++k) wr32(VERTS + v * 20 + 8 + k * 4, 0);
  }
  auto check = [&](unsigned end, unsigned reg, unsigned lane, uint32_t expected, const char* name) {
    Writer w;
    code(64, (128 - 64) | 2u << 30, 8u << 26 | (end - 129) << 18);
    w.flow = 65; w.clause = end;
    w.finish(reg);
    const auto a = run(nullptr, w.clause - 64), b = run(card, w.clause - 64);
    if (!a.ok || !b.ok || a.bits[lane] != expected || b.bits[lane] != expected) {
      ++regressions;
      std::printf("BAD %s: expected %08X, CPU %08X, card %08X\n", name, expected, a.bits[lane], b.bits[lane]);
    }
  };

  // SETNE_DX10 produces an all-ones mask, which INT_TO_FLT must read as -1.
  wr32(UNIFORM, ppc::swapped(0x3f000000u));
  code(128, 128 | 248u << 13 | LAST, 15u << 7 | 16);
  code(129, LAST, 108u << 7 | 16);
  check(130, 0, 0, 0xbf800000u, "signed comparison mask");

  // Dot product followed by MULADD_IEEE_M2. The scale must not be folded
  // into earlier operations, even when the addend is zero.
  wr32(UNIFORM + 12 * 4, 0);
  wr32(UNIFORM + 15 * 4, 0);
  wr32(UNIFORM + 13 * 4, ppc::swapped(0x41d05492u));
  constexpr uint32_t neg = 1u << 12, dot = 80u << 7 | 16;
  code(128, 253 | 252u << 13, dot | 1u << 21);
  code(129, (253 | 1u << 10 | neg) | (131 | 1u << 10) << 13, dot | 2u << 21 | 1u << 29);
  code(130, (248 | neg) | (131 | neg) << 13, dot | 2u << 21 | 2u << 29);
  code(131, (131 | 3u << 10) | (253 | 2u << 10 | neg) << 13 | LAST, dot | 2u << 21 | 3u << 29);
  code(132, 0x3efd35a8, 0x3ea130a0);
  code(133, 0, 0);
  code(134, 1 | 253u << 13 | LAST, 248u | 21u << 13 | 1u << 29);
  code(135, 0x3a83126f, 0);
  check(136, 0, 1, 0xbc82458du, "scaled multiply after dot");

  unsigned equal = 0, refused = 0, bad = 0, both = 0;
  for (unsigned n = 0; n < programs && bad < 8; ++n) {
    dice.seed(seed + n);
    const float tint[] = {number(), number(), number()};
    for (int v = 0; v < 3; ++v)
      for (int k = 0; k < 3; ++k) wr32(VERTS + v * 20 + 8 + k * 4, std::bit_cast<uint32_t>(tint[k]));
    for (unsigned i = 0; i < 64; ++i) wr32(UNIFORM + i * 4, ppc::swapped(i < 32 ? std::bit_cast<uint32_t>(number()) : integer()));
    for (unsigned i = 64; i < 512; ++i) code(i, 0, 0);
    Writer w;
    // Registers 1 to 3 start with something of each kind
    const uint32_t start = w.clause;
    for (unsigned k = 4; k < 16; ++k) { w.whole[k] = roll(2); code(w.clause++, 253 | LAST, 25u << 7 | 16 | (k / 4) << 21 | (k & 3) << 29); code(w.clause++, w.whole[k] ? integer() : std::bit_cast<uint32_t>(number()), 0); }
    code(w.flow++, start - 64, 8u << 26 | (w.clause - start - 1) << 18);
    w.body(2 + roll(6));
    const unsigned shown = roll(4);
    w.finish(shown);
    if (w.flow > 128 || w.clause > 512 - 1) { ++refused; continue; }
    const auto ours = run(nullptr, w.clause - 64), theirs = run(card, w.clause - 64);
    if (!ours.ok) {                              // an infinity on the way, or no room for the clause
      ++refused;
      if (!theirs.ok) ++both;
      if (std::getenv("S4_WHY")) std::printf("%u: %s / %s\n", seed + n, ours.why.c_str(), theirs.ok ? "drawn" : theirs.why.c_str());
      continue;
    }
    bool alike = theirs.ok;
    // Zero may have either sign: the rules for the larger or smaller of 0 and -0 leave it open.
    for (unsigned k = 0; k < 4; ++k) alike &= ours.bits[k] == theirs.bits[k] || (!w.whole[shown * 4 + k] && !((ours.bits[k] | theirs.bits[k]) & 0x7FFFFFFF));
    if (alike) { ++equal; continue; }
    ++bad;
    std::printf("BAD seed %u: %08X %08X %08X %08X, card %s %08X %08X %08X %08X\n", seed + n, ours.bits[0], ours.bits[1], ours.bits[2], ours.bits[3],
                theirs.ok ? "" : theirs.why.c_str(), theirs.bits[0], theirs.bits[1], theirs.bits[2], theirs.bits[3]);
  }
  std::printf("%u programs: %u equal in every bit, %u different, %u left out (infinite numbers or too long)\n", equal + refused + bad, equal, bad, refused);

  // Functions a card may round its own way: at most this far from the interpreter, relative to the size of the result.
  struct Function { unsigned op; const char* name; float low, high, near; };
  unsigned far = 0;
  for (const auto& f : {Function{97, "EXP", -20, 20, 4e-6f}, {99, "LOG", .001f, 1000, 4e-6f}, {98, "LOG limited", .001f, 1000, 4e-6f}, {102, "RECIP", .01f, 100, 1e-6f}, {100, "RECIP limited", .01f, 100, 1e-6f},
                        {101, "RECIP to zero", .01f, 100, 1e-6f}, {103, "RECIPSQRT limited", .01f, 100, 1e-6f}, {104, "RECIPSQRT to zero", .01f, 100, 1e-6f}, {105, "RECIPSQRT", .01f, 100, 1e-6f},
                        {106, "SQRT", .01f, 100, 1e-6f}, {110, "SIN", -3, 3, 1e-5f}, {111, "COS", -3, 3, 1e-5f}}) {
    float worst = 0;
    for (int i = 0; i < 40; ++i) {
      dice.seed(i);
      const float x = f.low + (f.high - f.low) * float(roll(100000)) / 100000;
      Writer w;
      code(64, 128 - 64, 8u << 26 | 1u << 18); code(128, 253 | LAST, f.op << 7 | 16); code(129, std::bit_cast<uint32_t>(x), 0);
      w.flow = 65; w.clause = 130;
      w.finish(0);
      const auto a = run(nullptr, w.clause - 64), b = run(card, w.clause - 64);
      const float p = std::bit_cast<float>(a.bits[0]), q = std::bit_cast<float>(b.bits[0]);
      worst = std::max(worst, a.ok && b.ok ? std::abs(p - q) / std::max(std::abs(p), f.op >= 110 ? 1.f : 1e-6f) : 1.f);
    }
    if (worst > f.near) { ++far; std::printf("BAD %s: off by %g\n", f.name, worst); }
  }
  delete card;
  const bool ok = !regressions && !bad && !far && equal > programs / 3;
  std::printf("%s\n", ok ? "PASS" : "BAD");
  return ok ? 0 : 1;
}
