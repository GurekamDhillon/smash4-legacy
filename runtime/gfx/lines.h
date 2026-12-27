// Which pixels a line has, and what is needed to ask a graphics card whether its lines have the same.
//
// The console's library leaves PA_SC_LINE_CNTL at 0. Its LAST_PIXEL bit would keep the last pixel of a line from being
// "killed by the diamond exit rule" (R6xx 3D registers), so without it that rule decides: a pixel belongs to a line that
// leaves the diamond around its centre, and the one it ends in does not. Vulkan's Bresenham lines are the same. The default
// ones are rectangles or parallelograms on most cards, which differ at the ends.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <utility>
#include <vector>

namespace gfx::lines {
struct Line { double ax, ay, bx, by; };           // in pixels, from the upper left corner
// Whether this pixel is one of the line's. In each column, or in each row when the line is steep, there are as many as it is
// wide. A wide one is a thin one moved up, or left, by half of what is more, and repeated, as Vulkan does it. Two things are
// not known of the console: a line exactly between two pixels, here the upper or left one, and one that begins or ends
// exactly on the border of a diamond, which counts as outside. last: with the pixel it ends in, only for tests.
inline bool covers(const Line& l, double width, int x, int y, bool last = false) {
  double ax = l.ax, ay = l.ay, bx = l.bx, by = l.by, u = x + .5, v = y + .5;
  if (std::abs(by - ay) > std::abs(bx - ax)) { std::swap(ax, ay); std::swap(bx, by); std::swap(u, v); }
  if (ax == bx) return false;
  const double up = (width - 1) / 2, at = ay + (by - ay) * (u - ax) / (bx - ax);
  if (v < at - width / 2 || v >= at + width / 2) return false;
  const double middle = std::ceil(at - up) - .5;                       // the centre of the thin line's pixel here
  auto inside = [&](double p, double q) { return std::abs(p - u) + std::abs(q - up - middle) < .5; };
  if (inside(bx, by)) return last;
  return (ax < u && u < bx) || (bx < u && u < ax) || inside(ax, ay);
}
// The pixels of all these in a square picture
inline std::vector<bool> picture(const std::vector<Line>& all, double width, int side, bool last = false) {
  std::vector<bool> out(size_t(side) * side);
  const double more = width / 2 + 1;
  for (const auto& l : all) {
    const int x1 = std::min(side, int(std::max(l.ax, l.bx) + more) + 1), y1 = std::min(side, int(std::max(l.ay, l.by) + more) + 1);
    for (int y = std::max(0, int(std::min(l.ay, l.by) - more)); y < y1; ++y) for (int x = std::max(0, int(std::min(l.ax, l.bx) - more)); x < x1; ++x)
      if (covers(l, width, x, y, last)) out[size_t(y) * side + x] = true;
  }
  return out;
}
// The lines a card is asked for, each in a cell of its own: level, upright and slanted, in every direction, with ends on
// centres, before and behind them, inside and outside of the diamonds. None depends on what is not known, see above.
inline constexpr int SIDE = 128;
inline std::vector<Line> known() {
  std::vector<Line> out;
  auto add = [&](double ax, double ay, double bx, double by) {
    const double x = double(out.size() % 8 * 16 + 4), y = double(out.size() / 8 * 16 + 4);
    out.push_back({x + ax, y + ay, x + bx, y + by});
  };
  // Those of tests/gfx/output.cpp. The first two are the ones an Intel UHD 630 gave a pixel too many.
  add(1.25, 2.5, 6.25, 2.5); add(3.5, 4.25, 3.5, 7.25); add(1.25, 1.25, 6.25, 6.25); add(1.5, 1.25, 1.5, 6.25); add(1.5, 6.25, 5.75, 6.5); add(5.75, 6.5, 1.5, 1.25);
  for (const auto& [ax, ay, bx, by] : {Line{1.5, 2.5, 6.5, 2.5}, {1.75, 2.5, 6.25, 2.5}, {1.25, 2.5, 6.75, 2.5}, {1.875, 2.25, 6.875, 2.75}, {1.5, 1.5, 6.5, 4.5}, {1.0625, 1.1875, 5.9375, 5.8125}})
    for (unsigned turn = 0; turn < 8; ++turn) {
      double p[4] = {turn & 1 ? 8 - ax : ax, turn & 2 ? 8 - ay : ay, turn & 1 ? 8 - bx : bx, turn & 2 ? 8 - by : by};
      if (turn & 4) { std::swap(p[0], p[1]); std::swap(p[2], p[3]); }
      add(p[0], p[1], p[2], p[3]);
    }
  return out;
}

// The two programs that draw them in white. The places are part of the first one, so they need no buffers.
class Writer {
public:
  static std::vector<uint32_t> places(const std::vector<Line>& all, int side) {
    enum : uint32_t { MAIN = 1, NOTHING, PLAIN, FLOAT, PLACE, INT, UINT, MANY, ALL, TO_ALL, TO_ONE, TO_INDEX, TO_OUT, LIST, VALUES, INDEX, OUT, START, WHICH, ONE, VALUE, ZERO, UNIT, FREE };
    Writer w;
    w.head(0, {INDEX, OUT});
    w.put(71, {INDEX, 11, 42}); w.put(71, {OUT, 11, 0});             // the number of the vertex, and its position
    w.put(19, {NOTHING}); w.put(33, {PLAIN, NOTHING}); w.put(22, {FLOAT, 32}); w.put(23, {PLACE, FLOAT, 4}); w.put(21, {INT, 32, 1}); w.put(21, {UINT, 32, 0});
    w.put(43, {UINT, MANY, uint32_t(all.size() * 2)}); w.put(28, {ALL, PLACE, MANY});
    w.put(32, {TO_ALL, 6, ALL}); w.put(32, {TO_ONE, 6, PLACE}); w.put(32, {TO_INDEX, 1, INT}); w.put(32, {TO_OUT, 3, PLACE});
    w.number(FLOAT, ZERO, 0); w.number(FLOAT, UNIT, 1);
    uint32_t next = FREE;
    std::vector<uint32_t> list{ALL, VALUES};
    for (const auto& l : all) for (const auto& [x, y] : {std::pair{l.ax, l.ay}, std::pair{l.bx, l.by}}) {
      w.number(FLOAT, next, float(x / side * 2 - 1)); w.number(FLOAT, next + 1, float(y / side * 2 - 1));
      w.put(44, {PLACE, next + 2, next, next + 1, ZERO, UNIT});
      list.push_back(next + 2); next += 3;
    }
    w.put(44, list);
    w.put(59, {TO_ALL, LIST, 6, VALUES}); w.put(59, {TO_INDEX, INDEX, 1}); w.put(59, {TO_OUT, OUT, 3});
    w.put(54, {NOTHING, MAIN, 0, PLAIN}); w.put(248, {START});
    w.put(61, {INT, WHICH, INDEX}); w.put(65, {TO_ONE, ONE, LIST, WHICH}); w.put(61, {PLACE, VALUE, ONE}); w.put(62, {OUT, VALUE});
    return w.end(next);
  }
  static std::vector<uint32_t> white() {
    enum : uint32_t { MAIN = 1, NOTHING, PLAIN, FLOAT, COLOR, TO_OUT, OUT, UNIT, WHITE, START, FREE };
    Writer w;
    w.head(4, {OUT}); w.put(16, {MAIN, 7});
    w.put(71, {OUT, 30, 0});
    w.put(19, {NOTHING}); w.put(33, {PLAIN, NOTHING}); w.put(22, {FLOAT, 32}); w.put(23, {COLOR, FLOAT, 4}); w.put(32, {TO_OUT, 3, COLOR});
    w.number(FLOAT, UNIT, 1); w.put(44, {COLOR, WHITE, UNIT, UNIT, UNIT, UNIT}); w.put(59, {TO_OUT, OUT, 3});
    w.put(54, {NOTHING, MAIN, 0, PLAIN}); w.put(248, {START}); w.put(62, {OUT, WHITE});
    return w.end(FREE);
  }

private:
  std::vector<uint32_t> words_{0x07230203, 0x00010300, 0, 0, 0};
  void put(unsigned op, const std::vector<uint32_t>& w) { words_.push_back(uint32_t(w.size() + 1) << 16 | op); words_.insert(words_.end(), w.begin(), w.end()); }
  void number(uint32_t type, uint32_t id, float v) { put(43, {type, id, std::bit_cast<uint32_t>(v)}); }
  void head(uint32_t stage, std::initializer_list<uint32_t> variables) {
    put(17, {1}); put(14, {0, 1});
    std::vector<uint32_t> entry{stage, 1, 0x6E69616D, 0};              // "main"
    entry.insert(entry.end(), variables);
    put(15, entry);
  }
  std::vector<uint32_t> end(uint32_t ids) { put(253, {}); put(56, {}); words_[3] = ids; return std::move(words_); }
};
}  // namespace gfx::lines
