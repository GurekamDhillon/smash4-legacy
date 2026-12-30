// What the game asks the graphics chip to do, as we write it down: into the game's display lists, and to the
// program that draws. One word says what and how long, then its values.
//
// The console's own format is not used. Each of ours is no longer than the console's, so display lists the
// game made room for always fit. State values are laid out as in the chip's registers.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>

namespace gfx {
constexpr uint32_t MARK = 0x5A000000;                 // top byte of a command; then 12 bits what, 12 bits how many words follow
constexpr uint32_t head(uint32_t op, uint32_t words) { return MARK | op << 12 | words; }

enum Op : uint32_t {
  PAD = 0,
  // state
  ALPHA_TEST = 1, ALPHA_TO_MASK, BLEND_COLOR, BLEND, COLOR_CONTROL, DEPTH_STENCIL, STENCIL_MASK, LINE_WIDTH, POINT_SIZE, POINT_LIMITS,
  POLYGON, POLYGON_OFFSET, SCISSOR, CHANNEL_MASKS, VIEWPORT, CLIP, RESTART_INDEX, SPECIAL, TESSELLATION, TESS_MIN, TESS_MAX,
  // what drawing reads and writes. Stage: 0 vertex, 1 pixel, 2 geometry
  COLOR_BUFFER = 32,          // number, address, size, view, info
  DEPTH_BUFFER,               // size, 0, info, address, view
  TEXTURE,                    // stage << 16 | number, then the chip's 7 words with whole addresses in words 2 and 3
  SAMPLER,                    // stage << 16 | number, 3 words
  BORDER_COLOR,               // stage << 16 | number, 4 floats
  ATTRIBUTES,                 // number, bytes, stride, address
  UNIFORM_BLOCK,              // stage << 16 | number, bytes, address
  UNIFORMS,                   // stage << 16 | first word, then the words
  FETCH_SHADER,               // address of the program (see GX2InitFetchShaderEx), attributes, 2 divisors
  SHADER,                     // stage, address of the game's shader structure
  SHADER_MODE,                // mode, then 6 limits
  RING_IN, RING_OUT,          // address, bytes
  STREAM_BUFFER, STREAM_CONTEXT, STREAM_SAVE, STREAM_ENABLE,
  // actions
  DRAW = 64,                  // shape, count, first vertex, copies
  DRAW_INDEXED,               // shape, count, index type, address, first vertex, copies
  CLEAR_COLOR, CLEAR_DEPTH,   // buffer structure, then values
  CLEAR_BOTH, COPY_SURFACE, RESOLVE, EXPAND_COLOR, EXPAND_DEPTH, DEPTH_TO_TEXTURE,
  CALL, INVALIDATE, CONTEXT, DEFAULTS,
  TO_SCREEN,                  // color buffer structure's address, size, mode and so on; then which screen
  SWAP, TIME_STAMP, FLUSH,
};
// Gets every command that is not inside a display list. nullptr: nobody draws. It must not change the game.
extern void (*sink)(const uint32_t* words, size_t count);
// Registered by driver::start. Only this reversible packet hash may sit
// behind a rollback bridge, including when a carried picture is rebuilt.
inline decltype(sink) driver_digest = nullptr;
}  // namespace gfx
