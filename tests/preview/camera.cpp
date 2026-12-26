// The CPU preview must draw 3D meshes from any camera direction, not only straight ahead.
// Synthetic triangle and matrices in synthetic guest memory. No game file is needed.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "draw_bridge.h"
#include "runtime/state/save.h"
#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>
#include <string>
unsigned long long diagnostic_frame = 7;
#include "observe.h"

namespace {
void wr32(uint32_t at, uint32_t value) {
  auto* p = ppc::span(at, 4, true);
  if (!p) { std::fputs("address outside memory\n", stderr); std::exit(2); }
  value = ppc::swapped(value);
  std::memcpy(p, &value, 4);
}
constexpr uint32_t BASE = 0x10010000, POSITIONS = BASE, UVS = BASE + 0x100, INDICES = BASE + 0x200,
                   MODEL = BASE + 0x300, CAMERA = BASE + 0x400;
unsigned checks = 0, failures = 0;
void check(bool ok, const std::string& what) {
  ++checks;
  if (!ok) { ++failures; std::fprintf(stderr, "FAIL %s\n", what.c_str()); }
}
void floats(uint32_t at, std::initializer_list<float> values, bool gpu_order) {
  for (float f : values) {
    const auto w = std::bit_cast<uint32_t>(f);
    wr32(at, gpu_order ? ppc::swapped(w) : w);
    at += 4;
  }
}
using M = std::array<std::array<float, 4>, 4>;   // [row][column]
M times(const M& a, const M& b) {
  M r{};
  for (int i = 0; i < 4; ++i) for (int j = 0; j < 4; ++j) for (int k = 0; k < 4; ++k) r[i][j] += a[i][k] * b[k][j];
  return r;
}
void store(uint32_t at, const M& m) {            // uniform blocks hold columns in GPU byte order
  for (int c = 0; c < 4; ++c) for (int r = 0; r < 4; ++r) {
    wr32(at, ppc::swapped(std::bit_cast<uint32_t>(m[r][c])));
    at += 4;
  }
}
// A camera that orbits the origin at this distance and always looks at it.
M orbit(float pitch, float yaw, float distance) {
  const float d = 3.14159265f / 180, cp = std::cos(pitch * d), sp = std::sin(pitch * d), cy = std::cos(yaw * d), sy = std::sin(yaw * d);
  const M turn{{{cy, 0, sy, 0}, {0, 1, 0, 0}, {-sy, 0, cy, 0}, {0, 0, 0, 1}}};
  const M tilt{{{1, 0, 0, 0}, {0, cp, -sp, 0}, {0, sp, cp, 0}, {0, 0, 0, 1}}};
  const M back{{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, -distance}, {0, 0, 0, 1}}};
  const M lens{{{1.5f, 0, 0, 0}, {0, 2.6667f, 0, 0}, {0, 0, -1.001f, -1.001f}, {0, 0, -1, 0}}};
  return times(lens, times(back, times(tilt, turn)));
}
gfx::DrawPacket triangle() {
  gfx::DrawPacket p;
  auto& d = p.draw; auto& b = p.bindings;
  d.issue = gfx::DrawIssue::ShaderExecution;
  d.indexed = true; d.shape = 4; d.count = 3; d.instances = 1; d.index_format = 4; d.indices = INDICES; d.max_vertex = 2;
  d.inputs[0] = {0, 0, 0, 0x811, 0, 3, 0, 12};
  d.inputs[1] = {2, 1, 0, 0x808, 0, 3, 0, 4};
  b.buffers[0] = {POSITIONS, 36, 12};
  b.buffers[1] = {UVS, 12, 4};
  b.stages[0].blocks[2] = {MODEL, 64, 0};
  b.stages[0].blocks[3] = {CAMERA, 64, 0};
  const float view[] = {960, 960, -540, 540, .5f, .5f};
  for (int i = 0; i < 6; ++i) b.viewport[i] = std::bit_cast<uint32_t>(view[i]);
  return p;
}
size_t lit() { return std::count_if(preview::canvas.begin(), preview::canvas.end(), [](uint32_t c) { return (c >> 8) != 0; }); }
}  // namespace

int main() {
  if (!state::init()) { std::fputs("no guest memory\n", stderr); return 2; }
  preview::requested.insert(diagnostic_frame);
  floats(POSITIONS, {-4, -4, 0, 4, -4, 0, 0, 6, 0}, false);
  wr32(INDICES, 0x00000001); wr32(INDICES + 4, 0x00020000);
  store(MODEL, {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}});
  const auto packet = triangle();
  const auto memory = [] { return state::hash_memory(); };
  for (float pitch : {0.f, 5.f, 9.f, 20.f, -35.f, 60.f}) for (float yaw : {0.f, 12.f, -40.f}) {
    store(CAMERA, orbit(pitch, yaw, 40));
    const auto before = memory();
    preview::begin();
    preview::collect_frame(packet, nullptr);
    const auto name = "pitch " + std::to_string(int(pitch)) + " yaw " + std::to_string(int(yaw));
    check(preview::meshdraws == 1, name + ": accepted as a mesh");
    check(lit() > 300, name + ": visible");
    check((preview::canvas[270 * 960 + 480] >> 8) != 0, name + ": the point it looks at is in the middle");
    check(memory() == before, name + ": guest memory unchanged");
  }
  // What must still be refused: flat (orthographic) and broken matrices.
  for (int bad = 0; bad < 3; ++bad) {
    M m = orbit(0, 0, 40);
    if (bad == 0) m[3] = {0, 0, 0, 1};
    if (bad == 1) m[3] = {0, 0, 0, 40};
    if (bad == 2) m[3][2] = std::numeric_limits<float>::quiet_NaN();
    store(CAMERA, m);
    preview::begin();
    preview::collect_frame(packet, nullptr);
    check(preview::meshdraws == 0 && !lit(), "refused matrix " + std::to_string(bad));
  }
  std::printf("%u checks, %u failures\n", checks, failures);
  return failures ? 1 : 0;
}
