// Which corners belong together: points, lines and triangles out of a draw's list of vertices.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "draw_packet.h"
#include <utility>

namespace gfx {
// GX2PrimitiveMode without adjacency and tessellation
enum Shape : uint32_t { POINTS = 1, LINES, LINE_STRIP, TRIANGLES, FAN, STRIP, RECTANGLES = 17, LINE_LOOP, QUADS, QUAD_STRIP, POLYGON_SHAPE };
struct Primitives {
  uint32_t shape;
  const char* fault = nullptr;
  explicit Primitives(uint32_t s) : shape(s) {}
  // How many corners each has: 0 for a shape we do not know
  static constexpr unsigned corners(uint32_t s) {
    return s == POINTS ? 1 : s == LINES || s == LINE_STRIP || s == LINE_LOOP ? 2 : s == TRIANGLES || s == FAN || s == STRIP || s == QUADS || s == QUAD_STRIP || s == POLYGON_SHAPE ? 3 : 0;
  }
  // Lists have no order between their parts, so a restart in the middle of one says nothing.
  static constexpr unsigned group(uint32_t s) { return s == POINTS ? 1 : s == LINES ? 2 : s == TRIANGLES ? 3 : s == QUADS ? 4 : 0; }
  static constexpr uint32_t least(uint32_t s) { return s == POINTS ? 1 : corners(s) == 2 ? 2 : s == QUADS || s == QUAD_STRIP ? 4 : 3; }
  // Whether the first corner that `out` gets is the one with the flat color.
  static constexpr bool flat(uint32_t s) { return (s >= POINTS && s <= TRIANGLES) || s == STRIP; }
  // Takes one vertex after another and gives `out` what they make, `corners` at a time. The rest of the three is the same again.
  template <typename F> bool add(uint32_t v, F out) {
    at_[used_++] = v;
    switch (shape) {
      case POINTS: used_ = 0; return out(v, v, v);
      case LINES: if (used_ == 2) { used_ = 0; return out(at_[0], at_[1], at_[1]); } return true;
      case LINE_STRIP: case LINE_LOOP:
        if (used_ == 1) { start_ = v; return true; }
        used_ = 1; ++made_;
        { const uint32_t from = std::exchange(at_[0], v); return out(from, v, v); }
      case TRIANGLES: if (used_ == 3) { used_ = 0; return out(at_[0], at_[1], at_[2]); } return true;
      case STRIP: {
        if (used_ < 3) return true;
        const uint32_t a = at_[0], b = at_[1];
        used_ = 2; at_[0] = b; at_[1] = v;
        // Every second triangle has its corners the other way round.
        return std::exchange(odd_, !odd_) ? out(a, v, b) : out(a, b, v);
      }
      case FAN: case POLYGON_SHAPE: if (used_ < 3) return true; { used_ = 2; const uint32_t b = std::exchange(at_[1], v); return out(at_[0], b, v); }
      case QUADS: if (used_ == 4) { used_ = 0; return out(at_[0], at_[1], at_[2]) && out(at_[0], at_[2], at_[3]); } return true;
      case QUAD_STRIP: {                                               // the corners of one quad are 0, 1, 3 and 2
        if (used_ < 4) return true;
        const uint32_t a = at_[0], b = at_[1], c = at_[2];
        used_ = 2; at_[0] = c; at_[1] = v;
        return out(a, b, v) && out(a, v, c);
      }
    }
    return false;
  }
  // A restart, or the end of the draw
  template <typename F> bool end(F out) {
    bool ok = true;
    if (shape == LINE_LOOP && made_ > 1) ok = out(at_[0], start_, start_);
    used_ = 0; made_ = 0; odd_ = false;
    return ok;
  }

private:
  uint32_t at_[4]{}, start_ = 0, made_ = 0;
  unsigned used_ = 0;
  bool odd_ = false;
};
// How wide points or lines are, in pixels. PA_SU_POINT_SIZE and PA_SU_LINE_CNTL hold one half in sixteenths of a pixel.
inline const char* thickness(const DrawPacket& packet, unsigned corners, float& size) {
  const auto& b = packet.bindings;
  if (b.polygon >> 13 & 1 && b.depth_control & 2) return "polygon offset for points or lines";
  if (corners == 1) {
    const auto* d = ppc::span(b.stages[0].descriptor, 0x134, false);
    uint32_t control = 0;
    if (d) std::memcpy(&control, d + 0x38, 4);
    if (ppc::swapped(control) >> 16 & 1) return "points whose size the vertex program gives";
    if (b.point_size >> 16 != (b.point_size & 0xFFFF)) return "points that are not square";
  }
  size = float((corners == 1 ? b.point_size : b.line_width) & 0xFFFF) / 8;
  return size ? nullptr : corners == 1 ? "size of points never set" : "width of lines never set";
}
}  // namespace gfx
