// Standalone: clang++ -std=c++20 tests/gfx/coverage.cpp -o coverage
// Synthetic exports only. No title, Vulkan loader or display.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../runtime/gfx/latte_spirv.h"
#include <cstdlib>

namespace {
using namespace gfx::latte;
using Mode = Translator::Coverage;
constexpr uint32_t address = 0x1000;
Pair instruction;
void check(bool ok, const char* msg) {
  if (!ok) { std::fprintf(stderr, "FAIL: %s\n", msg); std::exit(1); }
}

Translation pixel(Mode mode, unsigned wanted, unsigned target = 0, unsigned alpha = 8, unsigned burst = 0) {
  gfx::DrawPacket packet{};
  packet.draw.shaders[1].program = {address, sizeof instruction, 0};
  // EXPORT_DONE of a constant vector. The program has no input variables.
  instruction = {target, (40u << 23) | (1u << 21) | (burst << 17) | 0xB6Du};
  return Translator(packet, 1).pixel({}, wanted, alpha, mode);
}

void outputs(const Translation& t, unsigned expected, bool fixed) {
  check(!t.fault && t.code.size() > 5, "translation");
  unsigned mask = 0, thresholds = 0;
  std::array<uint32_t, 8> ids{};
  for (size_t i = 5; i < t.code.size();) {
    const auto& code = t.code;
    const unsigned count = code[i] >> 16, op = code[i] & 65535;
    check(count && count <= code.size()-i, "SPIR-V instruction length");
    if (op == 71 && count == 4 && code[i+2] == 30) {  // OpDecorate Location
      check(code[i+3] < ids.size(), "location");
      ids[code[i+3]] = code[i+1];
    }
    if (op == 62 && count >= 3) for (unsigned j = 0; j < ids.size(); ++j)
      if (ids[j] == code[i+1]) mask |= 1u << j;        // OpStore
    thresholds += op == 184;                         // OpFOrdLessThan
    i += count;
  }
  check(mask == expected, "stored fragment outputs");
  check(thresholds == unsigned(fixed), "fixed threshold only when requested");
}
}

uint8_t* ppc::span(uint32_t ea, uint32_t bytes, bool write) {
  return !write && ea == address && bytes == sizeof instruction ? reinterpret_cast<uint8_t*>(&instruction) : nullptr;
}

int main() {
  static_assert(Translator::coverage(false, false) == Mode::Disabled &&
                Translator::coverage(false, true) == Mode::Disabled &&
                Translator::coverage(true, false) == Mode::Native &&
                Translator::coverage(true, true) == Mode::Fixed);
  outputs(pixel(Mode::Disabled, 0), 0, false);
  outputs(pixel(Mode::Native, 0), 1, false);
  outputs(pixel(Mode::Fixed, 0), 0, true);
  outputs(pixel(Mode::Native, 1), 1, false);
  outputs(pixel(Mode::Disabled, 2, 0, 8, 1), 2, false);
  outputs(pixel(Mode::Native, 2, 0, 8, 1), 3, false);
  outputs(pixel(Mode::Fixed, 2, 0, 8, 1), 2, true);
  outputs(pixel(Mode::Disabled, 2, 1), 2, false);
  check(pixel(Mode::Native, 2, 1).fault, "missing native alpha");
  check(pixel(Mode::Fixed, 2, 1).fault, "missing fixed alpha");
  check(pixel(Mode::Disabled, 2, 1, 4).fault, "missing alpha for guest test");
  std::puts("PASS 11 coverage export cases");
}
