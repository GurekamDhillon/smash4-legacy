// SPDX-License-Identifier: GPL-3.0-or-later
// Real DrawBridge, one synthetic guest display list, no game or graphics device.
// Built by tests/session/CMakeLists.txt together with runtime/gfx/surface.cpp.
#include "../../runtime/gfx/draw_bridge.h"
#include <cstdio>
#include <cstdlib>
#include <memory>

namespace {
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)
constexpr uint32_t address = 0x1000;
uint32_t list[] = {ppc::swapped(gfx::head(gfx::RESTART_INDEX, 1)), ppc::swapped(37u),
                   ppc::swapped(gfx::head(gfx::DRAW, 4)), 0, 0, 0, 0};
const uint32_t call[] = {gfx::head(gfx::CALL, 2), address, sizeof list};
const uint32_t draw[] = {gfx::head(gfx::DRAW, 4), 0, 0, 0, 0};
unsigned packets;
bool interrupt;
void digest(const uint32_t* words, size_t count) {
  CHECK((words == call && count == 3) || (words == draw && count == 5));
  ++packets;
}
void other(const uint32_t*, size_t) {}
}

namespace gfx { void (*sink)(const uint32_t*, size_t) = digest; }
namespace os { bool active_scan(uint32_t, uint32_t (&)[9]) { return false; } }
namespace ppc {
uint8_t* span(uint32_t at, uint32_t bytes, bool write) {
  if (at != address || bytes != sizeof list || write) return nullptr;
  if (interrupt) throw 1;
  return reinterpret_cast<uint8_t*>(list);
}
}

int main() {
  auto a = std::make_unique<gfx::DrawBridge>(nullptr, nullptr, true);
  auto b = std::make_unique<gfx::DrawBridge>(nullptr, nullptr, true);
  CHECK(!a->attached() && !a->hidden_replay(true) && !a->hidden_replay(false));
  CHECK(a->attach() && a->attached() && !b->attach() && !b->hidden_replay(true));
  a->follow_with(b.get(), nullptr, nullptr);
  CHECK(a->hidden_replay(true));
  gfx::sink(call, 3);
  CHECK(packets == 1 && a->lists() == 1 && a->draws() == 0 && b->draws() == 0);
  CHECK(a->moment().bindings.restart == 37 && b->moment().bindings.restart == 37);
  // Even an exception partway through list expansion must unwind both
  // temporary follow flags. The next visible draw reaches both bridges.
  interrupt = true;
  try { gfx::sink(call, 3); CHECK(false); } catch (int code) { CHECK(code == 1); }
  interrupt = false;
  CHECK(a->hidden_replay(false));
  gfx::sink(draw, 5);
  CHECK(packets == 3 && a->draws() == 1 && b->draws() == 1);
  CHECK(a->last()->bindings.restart == 37 && !a->stream_error());
  a->follow_with(nullptr, nullptr, nullptr);
  CHECK(a->hidden_replay(true));
  a->detach();
  CHECK(gfx::sink == digest && !a->attached() && a->attach());
  gfx::sink(draw, 5);
  CHECK(packets == 4 && a->draws() == 2);
  CHECK(a->hidden_replay(true));
  const auto attached_sink = gfx::sink;
  gfx::sink = other;
  CHECK(!a->attached() && !a->hidden_replay(false));
  gfx::sink = attached_sink;
  gfx::sink(draw, 5);
  CHECK(packets == 5 && a->draws() == 3);
  gfx::sink = other;
  a->detach();
  CHECK(gfx::sink == other && !a->attached() && !a->hidden_replay(true));
  std::puts("PASS attached digest, hidden list state, exception recovery and detach");
}
