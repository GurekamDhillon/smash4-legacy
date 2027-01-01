// Compute programs that move a picture between plain rows and the console's tiled layout, without leaving the card.
//
// Both sides are words of 32 bits. Word (x, y) of the rows belongs at
//   place + table[y / tall * across + x / wide] + pattern[y % tall * wide + x % wide]
// of the card's copy of memory. aperture.h decides both lists; `Order` checks that they are right for every word.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "aperture.h"
#include <algorithm>
#include <bit>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <vector>

namespace gfx::retile {
enum Kind : unsigned {
  TO,                                           // rows to tiles, as they are
  TO_DEPTH_STENCIL,                             // 24 bits of depth from the rows, 8 of stencil from bytes at `other`
  TO_DEPTH_STENCIL_FROM_FLOAT,                  // the same from rows of numbers from 0 to 1
  TO_FLOAT_STENCIL,                             // the same for depth in 32 bits: the stencil is the word after it
  TO_FROM_SNORM, TO_FROM_HALF,                  // rows of four 16-bit numbers with signs to signed 10, 10, 10 and 2 bits
  TO_THIRD,                                     // 640 x 360 visible RGBA8 to full-sized tiles
  TO_EXPANDED,                                  // half-resolution RGBA8 to full-sized tiles
  FROM,                                         // tiles to rows, as they are
  FROM_DEPTH_FLOAT,                             // a depth buffer only takes 0 to 1
  FROM_DEPTH_STENCIL_AS_FLOAT,                  // the 24 bits of depth as the nearest number from 0 to 1
  FROM_STENCIL,                                 // the upper 8 bits of four words as the bytes of one
  FROM_FIRST_FLOAT, FROM_SECOND_STENCIL,        // the two halves of TO_FLOAT_STENCIL
  FROM_TO_SNORM, FROM_TO_HALF,                  // the way back of TO_FROM_SNORM and TO_FROM_HALF
  ROUND_SNORM,                                  // round a wide signed picture in place through RGB10A2
  ROUND_IMAGE,                                  // same quantizers on a mutable integer view
  FROM_D24S8,                                   // depth words and packed stencil bytes in one pass
  KINDS
};
inline constexpr bool to_tiles(Kind k) { return k < FROM; }
// The low half holds the RGB round trip, the high half the alpha one.
// Keep the extra encoding of -1 distinct from the ordinary negative endpoint.
inline constexpr uint32_t rounded_snorm(uint16_t bits) {
  if (bits == 0x8000) return 0x80008000u;
  const bool negative = bits > 0x8000;
  const uint32_t magnitude = negative ? 65536u - bits : bits;
  auto round_trip = [&](uint32_t scale) {
    const uint32_t code = (magnitude * scale + 16383) / 32767;
    const uint32_t wide = (code * 32767 + scale / 2) / scale;
    return (negative ? 0u - wide : wide) & 65535u;
  };
  return round_trip(511) | (round_trip(1) << 16);
}
// Words of tiles that one turn of the program looks at
inline constexpr uint32_t step(Kind k) { return (k == FROM_STENCIL || k == FROM_D24S8) ? 4 : k == FROM_FIRST_FLOAT ? 2 : k == FROM_SECOND_STENCIL ? 8 : 1; }
struct Push { uint32_t rows_at, place, table, pattern, width, height, across, wide, tall, other; };   // wide, tall: as shifts

// The lists for one layout.
struct Order {
  uint32_t width = 0, height = 0, across = 0, wide = 0, tall = 0;
  std::vector<uint32_t> table, pattern;
  bool make(const aperture::Slice& s) {
    if (!s.valid() || s.pitch * s.bytes % 4 || s.size() % 4) return false;
    const aperture::Addressing layout(s);
    width = s.pitch * s.bytes / 4; height = s.rows;
    auto word = [&](uint32_t x, uint32_t y) { return layout.offset(s.bytes < 4 ? x * (4 / s.bytes) : x * 4 / s.bytes, y) + (s.bytes > 4 ? x * 4 % s.bytes : 0); };
    // Words of one pixel or of neighbours stay together in every layout, as long as each is whole and in order
    if (s.bytes < 4) for (uint32_t i = 0; i < 8; ++i) if (layout.offset(i, 0) != layout.offset(i & ~(4 / s.bytes - 1), 0) + i % (4 / s.bytes) * s.bytes) return false;
    const uint32_t tile = s.mode < 2 ? 8 : std::max(2 * s.bytes, 2u);
    for (uint32_t area = 10; area--;) for (tall = std::min(area, 3u) + 1; tall--;) {
      wide = area - tall;
      if ((1u << wide) > tile || width % (1u << wide)) continue;
      pattern.clear(); table.clear();
      const uint32_t w = 1u << wide, h = 1u << tall;
      across = width / w;
      for (uint32_t y = 0; y < h; ++y) for (uint32_t x = 0; x < w; ++x) pattern.push_back((word(x, std::min(y, height - 1)) - word(0, 0)) / 4);
      bool right = true;
      for (uint32_t y = 0; y < height && right; y += h) for (uint32_t x = 0; x < width && right; x += w) {
        const uint32_t start = word(x, y);
        if (start % 4) return false;
        table.push_back(start / 4);
        for (uint32_t j = 0; j < h && y + j < height && right; ++j) for (uint32_t i = 0; i < w && right; ++i) right = word(x + i, y + j) == start + 4 * pattern[j * w + i];
      }
      if (right) return true;
    }
    return false;
  }
};

class Writer {
public:
  static std::vector<uint32_t> program(Kind kind) { return Writer().build(kind); }

private:
  using Id = uint32_t;
  using Words = std::vector<uint32_t>;
  Id next_ = 1;
  Words types_, body_;
  std::map<Words, Id> known_;
  static void put(Words& to, unsigned op, std::initializer_list<uint32_t> w) { to.push_back(uint32_t(w.size() + 1) << 16 | op); to.insert(to.end(), w); }
  Id declare(unsigned op, std::initializer_list<uint32_t> w) {
    Words key{op}; key.insert(key.end(), w);
    auto& id = known_[key];
    if (!id) { id = next_++; types_.push_back(uint32_t(w.size() + 2) << 16 | op); types_.push_back(id); types_.insert(types_.end(), w); }
    return id;
  }
  Id literal(Id type, uint32_t v) {
    auto& id = known_[Words{43, type, v}];
    if (!id) { id = next_++; put(types_, 43, {type, id, v}); }
    return id;
  }
  Id uint_() { return declare(21, {32, 0}); }
  Id int_() { return declare(21, {32, 1}); }
  Id float_() { return declare(22, {32}); }
  Id bool_() { return declare(20, {}); }
  Id pair_() { return declare(23, {float_(), 2}); }
  Id u(uint32_t v) { return literal(uint_(), v); }
  Id i(int32_t v) { return literal(int_(), uint32_t(v)); }
  Id f(float v) { return literal(float_(), std::bit_cast<uint32_t>(v)); }
  Id make(unsigned op, Id type, std::initializer_list<uint32_t> w) {
    const Id id = next_++;
    put(body_, op, {}); body_.back() += uint32_t(w.size() + 2) << 16;
    body_.push_back(type); body_.push_back(id); body_.insert(body_.end(), w);
    return id;
  }
  Id math_ = 0;
  Id extra(unsigned op, Id type, std::initializer_list<uint32_t> w) {
    const Id id = next_++;
    body_.push_back(uint32_t(w.size() + 5) << 16 | 12); body_.insert(body_.end(), {type, id, math_, op}); body_.insert(body_.end(), w);
    return id;
  }
  Id op2(unsigned op, Id a, Id b) { return make(op, uint_(), {a, b}); }
  Id add(Id a, Id b) { return op2(128, a, b); }
  Id mul(Id a, Id b) { return op2(132, a, b); }
  Id shr(Id a, Id b) { return op2(194, a, b); }
  Id shl(Id a, Id b) { return op2(196, a, b); }
  Id both(Id a, Id b) { return op2(199, a, b); }
  Id either(Id a, Id b) { return op2(197, a, b); }
  Id buffers_[3]{}, push_ = 0;
  enum { ROWS, TILES, LISTS };
  Id at(unsigned buffer, Id index) { return make(65, declare(32, {12, uint_()}), {buffers_[buffer], u(0), index}); }
  Id load(unsigned buffer, Id index) { return make(61, uint_(), {at(buffer, index)}); }
  void store(unsigned buffer, Id index, Id v) { put(body_, 62, {at(buffer, index), v}); }
  Id given(unsigned which) { return make(61, uint_(), {make(65, declare(32, {9, uint_()}), {push_, u(which)})}); }
  // Numbers with a sign in `from` steps to `to` steps on each side of zero, to the nearest and halves away from zero. In
  // whole numbers, so that every card agrees. The lowest code means -1 as well, and stays the lowest: a pixel that nobody
  // draws on keeps its bits.
  Id steps(Id v, uint32_t at, uint32_t bits, uint32_t from, uint32_t to) {
    const Id whole = make(124, int_(), {v}), n = make(202, int_(), {whole, u(at), u(bits)});          // OpBitFieldSExtract
    const Id minus = make(177, bool_(), {n, i(0)}), size = extra(38, uint_(), {make(124, uint_(), {extra(5, int_(), {n})}), u(from)});
    const Id near = op2(134, add(mul(size, u(2 * to)), u(from)), u(2 * from));
    const Id result = make(169, uint_(), {minus, make(124, uint_(), {make(126, int_(), {make(124, int_(), {near})})}), near});
    return make(169, uint_(), {make(170, bool_(), {n, i(-int32_t(from) - 1)}), u(uint32_t(-int32_t(to) - 1)), result});
  }
  Id half_steps(Id v, uint32_t to) {                                  // from a float
    const Id n = make(133, float_(), {extra(43, float_(), {v, f(-1), f(1)}), f(float(to))});
    const Id away = make(129, float_(), {n, make(169, float_(), {make(184, bool_(), {n, f(0)}), f(-.5f), f(.5f)})});
    return make(124, uint_(), {make(110, int_(), {away})});
  }
  Id real(Id v, uint32_t at, uint32_t bits, uint32_t from) {           // to a float
    const Id n = make(202, int_(), {make(124, int_(), {v}), u(at), u(bits)});
    return extra(40, float_(), {make(136, float_(), {make(111, float_(), {n}), f(float(from))}), f(-1)});
  }
  // v / (2^24 - 1) as a float, in whole numbers because cards may divide a little off. With v moved up to 24 bits, the
  // mantissa is one more than v: the rest of the division is always more than half a step and less than a whole one.
  Id from_24(Id v) {
    const Id top = extra(75, uint_(), {v});                          // FindUMsb
    const Id bits = add(add(shl(add(top, u(103)), u(23)), both(shl(v, op2(130, u(23), top)), u(0x7FFFFF))), u(1));
    return make(169, uint_(), {make(170, bool_(), {v, u(0)}), u(0), bits});
  }
  // The nearest of the 2^24 steps to a float from 0 to 1, halves up. f = m * 2^-(24 + j) with m of 24 bits, so this is
  // m / 2^j - f, and f is less than one.
  Id to_24(Id bits) {
    const Id j = op2(130, u(126), shr(bits, u(23))), m = either(both(bits, u(0x7FFFFF)), u(0x800000));
    const Id near = op2(130, m, make(169, uint_(), {make(172, bool_(), {m, u(0x800000)}), u(1), u(0)}));
    // The shifts stay in range where the result is not taken
    const Id less = shr(op2(130, add(m, shl(u(1), both(op2(130, j, u(1)), u(31)))), u(1)), both(j, u(31)));
    const Id some = make(169, uint_(), {make(170, bool_(), {j, u(0)}), near, less});
    return make(169, uint_(), {make(174, bool_(), {bits, u(0x3F800000)}), u(0xFFFFFF), make(169, uint_(), {make(172, bool_(), {j, u(24)}), u(0), some})});
  }
  Id tile_place(Id x, Id y) {
    const Id wide = given(7), tall = given(8), one = u(1);
    const Id cell = add(mul(shr(y, tall), given(6)), shr(x, wide));
    const Id inside = either(shl(both(y, op2(130, shl(one, tall), one)), wide), both(x, op2(130, shl(one, wide), one)));
    return add(given(1), add(load(LISTS, add(given(2), cell)), load(LISTS, add(given(3), inside))));
  }

  Words build(Kind kind) {
    math_ = next_++;
    const Id main = next_++, void_ = declare(19, {}), nothing = declare(33, {void_}), many = next_++, block = next_++, pushed = next_++, three = declare(23, {uint_(), 3});
    put(types_, 29, {many, uint_()}); put(types_, 30, {block, many});
    const Id u32 = uint_();
    put(types_, 30, {pushed, u32, u32, u32, u32, u32, u32, u32, u32, u32, u32});
    const Id to_block = declare(32, {12, block}), to_push = declare(32, {9, pushed}), to_place = declare(32, {1, three});
    for (auto& b : buffers_) { b = next_++; put(types_, 59, {to_block, b, 12}); }
    Id image_type = 0, image = 0;
    if (kind == ROUND_IMAGE) {
      image_type = declare(25, {u32, 1, 0, 0, 0, 2, 31});  // storage image, 2D Rgba16ui
      image = next_++;
      put(types_, 59, {declare(32, {0, image_type}), image, 0});
    }
    push_ = next_++; put(types_, 59, {to_push, push_, 9});
    const Id where = next_++; put(types_, 59, {to_place, where, 1});
    const Id yes = next_++, done = next_++, start = next_++;
    put(body_, 54, {void_, main, 0, nothing}); put(body_, 248, {start});
    const Id place = make(61, three, {where});
    Id x = make(81, u32, {place, 0});
    const Id y = make(81, u32, {place, 1}), width = given(4);
    if (step(kind) > 1) x = mul(x, u(step(kind)));
    const Id in = make(167, bool_(), {make(176, bool_(), {x, width}), make(176, bool_(), {y, given(5)})});
    put(body_, 247, {done, 0}); put(body_, 250, {in, yes, done}); put(body_, 248, {yes});
    const Id n = add(mul(y, width), x), row = add(given(0), n), pair = add(given(0), shl(n, u(1)));
    if (kind == ROUND_IMAGE) {
      // One invocation per texel. Integer access preserves both encodings of -1.
      const Id pixel = declare(23, {u32, 4}), target = make(61, image_type, {image});
      const Id xy = make(80, declare(23, {u32, 2}), {x, y});
      const Id raw = make(98, pixel, {target, xy});
      Id c[4];
      for (unsigned k = 0; k < 4; ++k) {
        const Id v = load(TILES, make(81, u32, {raw, k}));
        c[k] = k == 3 ? shr(v, u(16)) : both(v, u(65535));
      }
      put(body_, 99, {target, xy, make(80, pixel, {c[0], c[1], c[2], c[3]})});
    } else if (kind == ROUND_SNORM) {
      // Each invocation owns both words of its pixel. Use the exact two
      // quantizers, including the two encodings of -1, without a tiled copy.
      for (unsigned k = 0; k < 2; ++k) {
        const Id index = add(pair, u(k)), v = load(ROWS, index);
        const Id lo = load(TILES, both(v, u(65535))), hi = load(TILES, shr(v, u(16)));
        store(ROWS, index, either(both(lo, u(65535)), k ? both(hi, u(0xFFFF0000)) : shl(hi, u(16))));
      }
    } else if (to_tiles(kind)) {
      Id v = 0;
      if (kind == TO) v = load(ROWS, row);
      else if (kind == TO_THIRD) {
        const Id source = add(mul(op2(134, y, u(3)), op2(134, width, u(3))), op2(134, x, u(3)));
        v = load(ROWS, add(given(0), source));
      } else if (kind == TO_EXPANDED) {
        const Id source = add(mul(shr(y, u(1)), shr(width, u(1))), shr(x, u(1)));
        v = load(ROWS, add(given(0), source));
      }
      else if (kind == TO_DEPTH_STENCIL || kind == TO_DEPTH_STENCIL_FROM_FLOAT) {
        const Id mark = both(shr(load(ROWS, add(given(9), shr(n, u(2)))), shl(both(n, u(3)), u(3))), u(255));
        v = either(kind == TO_DEPTH_STENCIL ? both(load(ROWS, row), u(0xFFFFFF)) : to_24(load(ROWS, row)), shl(mark, u(24)));
      } else if (kind == TO_FLOAT_STENCIL) {
        const Id pixel = shr(n, u(1)), mark = both(shr(load(ROWS, add(given(9), shr(n, u(3)))), shl(both(pixel, u(3)), u(3))), u(255));
        v = make(169, uint_(), {make(170, bool_(), {both(n, u(1)), u(0)}), load(ROWS, add(given(0), pixel)), mark});
      } else {
        const Id low = load(ROWS, pair), high = load(ROWS, add(pair, u(1)));
        Id c[4];
        if (kind == TO_FROM_SNORM) for (unsigned k = 0; k < 4; ++k) c[k] = steps(k < 2 ? low : high, k % 2 * 16, 16, 32767, k == 3 ? 1 : 511);
        else {
          const Id a = extra(62, pair_(), {low}), b = extra(62, pair_(), {high});
          for (unsigned k = 0; k < 4; ++k) c[k] = half_steps(make(81, float_(), {k < 2 ? a : b, k % 2}), k == 3 ? 1 : 511);
        }
        v = either(either(both(c[0], u(1023)), shl(both(c[1], u(1023)), u(10))), either(shl(both(c[2], u(1023)), u(20)), shl(both(c[3], u(3)), u(30))));
      }
      store(TILES, tile_place(x, y), v);
    } else if (kind == FROM_STENCIL || kind == FROM_D24S8) {
      // Each invocation owns four depth words and one packed stencil
      // word. The depth copy ignores the high byte of X8_D24_UNORM_PACK32.
      Id v = u(0);
      for (unsigned k = 0; k < 4; ++k) {
        const Id raw = load(TILES, tile_place(add(x, u(k)), y));
        if (kind == FROM_D24S8) store(ROWS, add(row, u(k)), raw);
        const Id s = shr(raw, u(24));
        v = k ? either(v, shl(s, u(8 * k))) : s;
      }
      store(ROWS, add(given(9), shr(n, u(2))), v);
    } else if (kind == FROM_SECOND_STENCIL) {
      Id v = u(0);
      for (unsigned k = 0; k < 4; ++k) { const Id s = both(load(TILES, tile_place(add(x, u(2 * k + 1)), y)), u(255)); v = k ? either(v, shl(s, u(8 * k))) : s; }
      store(ROWS, add(given(9), shr(n, u(3))), v);
    } else {
      const Id v = load(TILES, tile_place(x, y));
      if (kind == FROM) store(ROWS, row, v);
      else if (kind == FROM_DEPTH_FLOAT || kind == FROM_FIRST_FLOAT) {
        const Id odd = make(172, bool_(), {v, u(0x7F800000)}), over = make(172, bool_(), {v, u(0x3F800000)});       // a sign or no number; above 1
        store(ROWS, kind == FROM_FIRST_FLOAT ? add(given(0), shr(n, u(1))) : row, make(169, u32, {odd, u(0), make(169, u32, {over, u(0x3F800000), v})}));
      } else if (kind == FROM_DEPTH_STENCIL_AS_FLOAT) store(ROWS, row, from_24(both(v, u(0xFFFFFF))));
      else {
        const uint32_t at[] = {0, 10, 20, 30};
        Id words[2];
        if (kind == FROM_TO_SNORM) {
          Id c[4];
          for (unsigned k = 0; k < 4; ++k) c[k] = both(steps(v, at[k], k == 3 ? 2 : 10, k == 3 ? 1 : 511, 32767), u(65535));
          for (unsigned k = 0; k < 2; ++k) words[k] = either(c[2 * k], shl(c[2 * k + 1], u(16)));
        } else for (unsigned k = 0; k < 2; ++k) {
          const Id a = real(v, at[2 * k], 10, 511), b = real(v, at[2 * k + 1], k ? 2 : 10, k ? 1 : 511);
          words[k] = extra(58, u32, {make(80, pair_(), {a, b})});
        }
        store(ROWS, pair, words[0]); store(ROWS, add(pair, u(1)), words[1]);
      }
    }
    put(body_, 249, {done}); put(body_, 248, {done}); put(body_, 253, {}); put(body_, 56, {});

    Words out{0x07230203, 0x00010300, 0, next_, 0};
    put(out, 17, {1});
    out.insert(out.end(), {6u << 16 | 11, math_, 0x4C534C47, 0x6474732E, 0x3035342E, 0});             // "GLSL.std.450"
    put(out, 14, {0, 1});
    out.insert(out.end(), {6u << 16 | 15, 5, main, 0x6E69616D, 0, where});                            // "main"
    put(out, 16, {main, 17, 8, 8, 1});
    put(out, 71, {where, 11, 28});
    put(out, 71, {many, 6, 4}); put(out, 71, {block, 2}); put(out, 72, {block, 0, 35, 0});
    put(out, 71, {pushed, 2}); for (uint32_t k = 0; k < 10; ++k) put(out, 72, {pushed, k, 35, 4 * k});
    for (uint32_t k = 0; k < 3; ++k) { put(out, 71, {buffers_[k], 34, 0}); put(out, 71, {buffers_[k], 33, k}); }
    if (image) { put(out, 71, {image, 34, 0}); put(out, 71, {image, 33, 3}); }
    out.insert(out.end(), types_.begin(), types_.end());
    out.insert(out.end(), body_.begin(), body_.end());
    return out;
  }
};
}  // namespace gfx::retile
