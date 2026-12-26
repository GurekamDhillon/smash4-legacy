// Ordered, bounded observer for the runtime's GX2 command sink. A packet
// records a draw request. Only Rendered indicates successful CPU execution.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "draw_packet.h"
#include "scanout.h"
#include <optional>

namespace gfx {
class DrawBridge {
public:
  using Observer = void (*)(const DrawPacket&, void*);
  explicit DrawBridge(Observer report = nullptr, void* data = nullptr, bool inspect_only = false)
      : report_(report), data_(data), inspect_only_(inspect_only) {}
  DrawBridge(const DrawBridge&) = delete;
  DrawBridge& operator=(const DrawBridge&) = delete;
  ~DrawBridge() { detach(); }

  // Attach after driver::start, on the single thread running the guest.
  // Forward a CALL once. Its expanded contents belong to this observer only.
  bool attach() {
    if (current_) return false;
    current_ = this;
    previous_ = sink;
    sink = receive;
    return true;
  }
  void detach() {
    if (current_ != this) return;
    if (sink == receive) sink = previous_;
    current_ = nullptr;
  }
  bool submit(const uint32_t* words, size_t count) {
    remaining_ = 4 * 1024 * 1024;
    if (!words || !count || count > 1026) return reject("invalid sink packet size");
    return packet(words, count, 0);
  }
  const DrawPacket* last() const { return draws_ ? &last_ : nullptr; }
  const Scanout::Image* presented(uint32_t screen) const { return scan_valid_ ? scan_.presented(screen) : nullptr; }
  uint64_t draws() const { return draws_; }
  uint64_t rendered() const { return occurrences(DrawIssue::Rendered); }
  uint64_t fragments() const { return scan_.fragments(); }
  const char* render_error() const { return scan_.render_error(); }
  uint64_t lists() const { return lists_; }
  uint64_t occurrences(DrawIssue issue) const {
    const auto index = static_cast<size_t>(issue);
    return index < issues_.size() ? issues_[index] : 0;
  }
  const char* stream_error() const { return failed_; }
  std::optional<uint32_t> first_unrendered() const { return first_unrendered_; }

private:
  inline static DrawBridge* current_ = nullptr;
  decltype(sink) previous_ = nullptr;
  Observer report_;
  void* data_;
  bool inspect_only_;
  DrawPacket::Bindings bindings_{};
  DrawPacket last_{};
  Scanout scan_;
  bool scan_valid_ = true;
  std::optional<uint32_t> first_unrendered_;
  const char* failed_ = nullptr;
  uint64_t draws_ = 0, lists_ = 0;
  std::array<uint64_t, static_cast<size_t>(DrawIssue::Count)> issues_{};
  uint32_t remaining_ = 0;
  std::array<uint32_t, 8> chain_{};
  std::array<uint32_t, 1026> decoded_{};

  static void receive(const uint32_t* w, size_t n) {
    auto* self = current_;
    if (self->previous_) self->previous_(w, n);
    self->submit(w, n);
  }
  bool reject(const char* reason) {
    if (!failed_) failed_ = reason;
    scan_valid_ = false;
    return false;
  }
  bool list(uint32_t address, uint32_t bytes, unsigned depth) {
    if (!bytes) return true;
    if (depth >= chain_.size() || bytes > remaining_) return reject("display list work bound exceeded");
    if (!address || (address & 3) || (bytes & 3)) return reject("unaligned display list");
    for (unsigned i = 0; i < depth; ++i) if (chain_[i] == address) return reject("recursive display list");
    const auto* in = ppc::span(address, bytes, false);
    if (!in) return reject("display list outside guest memory");
    remaining_ -= bytes;
    chain_[depth] = address;
    ++lists_;
    auto read = [&](uint32_t at) {
      uint32_t word;
      std::memcpy(&word, in + at, 4);
      return ppc::swapped(word);
    };
    for (uint32_t at = 0; at < bytes;) {
      const uint32_t header = read(at), count = (header & 4095) + 1;
      if (count > decoded_.size() || count * 4 > bytes - at) return reject("truncated display list packet");
      decoded_[0] = header;
      for (uint32_t i = 1; i < count; ++i) decoded_[i] = read(at + 4 * i);
      // CALL arguments are copied before descending. A single scratch
      // packet suffices for all levels of nesting.
      if (!packet(decoded_.data(), count, depth + 1)) return false;
      at += count * 4;
    }
    return true;
  }
  bool packet(const uint32_t* words, size_t count, unsigned depth) {
    const uint32_t n = words[0] & 4095, op = words[0] >> 12 & 4095;
    if ((words[0] & 0xFF000000) != MARK || n + 1 != count) return reject("invalid GX2 packet header");
    const uint32_t* w = words + 1;
    if (op == CALL) return n == 2 ? list(w[0], w[1], depth) : reject("invalid display list call");
    if (!bind(op, w, n)) return reject("unsupported packet size, stage or binding slot");
    if (op == DRAW || op == DRAW_INDEXED) {
      last_.collect(bindings_, ++draws_, op == DRAW_INDEXED, w, failed_ != nullptr);
      if (scan_valid_) {
        if (!inspect_only_ && scan_.draw(last_)) last_.draw.issue = DrawIssue::Rendered;
        else { scan_valid_ = false; first_unrendered_ = op; }
      }
      ++issues_[static_cast<size_t>(last_.draw.issue)];
      if (report_) report_(last_, data_);
    } else if (scan_valid_ && ((inspect_only_ && op == TO_SCREEN) || !scan_.submit(words, count))) {
      scan_valid_ = false;
      first_unrendered_ = op;
    }
    return true;
  }
  bool bind(uint32_t op, const uint32_t* w, uint32_t n) {
    // Fixed word counts come from the matching emitters in os/gx2.cpp.
    constexpr uint8_t state_words[] = {0,2,1,4,2,1,1,2,1,1,1,1,5,2,1,6,1,1,2,3,1,1};
    constexpr uint8_t resource_words[] = {5,5,8,4,5,4,3,0,4,2,7,2,2,2,3,2,1};
    constexpr uint8_t action_words[] = {4,6,5,4,9,6,4,1,1,4,2,3,1,0,9,0,2,0};
    static_assert(sizeof state_words == TESS_MAX + 1 && sizeof resource_words == STREAM_ENABLE - COLOR_BUFFER + 1 &&
                  sizeof action_words == FLUSH - DRAW + 1);
    if (op <= TESS_MAX) { if (n != state_words[op]) return false; }
    else if (op >= COLOR_BUFFER && op <= STREAM_ENABLE) {
      if (op == UNIFORMS ? !n : n != resource_words[op - COLOR_BUFFER]) return false;
    } else if (op < DRAW || op > FLUSH || n != action_words[op - DRAW]) return false;

    auto& b = bindings_;
    constexpr auto limit = DrawPacket::slots;
    switch (op) {
      case CONTEXT:
        if (b.context != w[0]) { b = {}; b.context = w[0]; }
        break;
      case DEFAULTS: { const auto id = b.context; b = {}; b.context = id; break; }
      case RESTART_INDEX: b.restart = w[0]; b.restart_set = true; break;
      case ALPHA_TEST: b.alpha_test = w[0]; break;
      case ALPHA_TO_MASK: b.alpha_to_mask = w[0] & 1; break;
      case POLYGON: b.polygon = w[0]; break;
      case CLIP: b.clip = w[0]; break;
      case STREAM_ENABLE: b.stream_out = w[0]; break;
      case SPECIAL: if (w[1]) b.special = true; break;
      case DEPTH_STENCIL: b.depth_control = w[0]; break;
      case COLOR_CONTROL: b.color_control = w[0]; break;
      case CHANNEL_MASKS: b.channel_masks = w[0]; break;
      case BLEND:
        if (w[0] >= b.blend.size()) return false;
        b.blend[w[0]] = w[1]; break;
      case SCISSOR: std::copy_n(w, 2, b.scissor.begin()); break;
      case VIEWPORT: std::copy_n(w, 6, b.viewport.begin()); break;
      case COLOR_BUFFER:
        if (w[0] >= b.color.size()) return false;
        b.color[w[0]] = {w[1], w[2], w[3], w[4]}; break;
      case DEPTH_BUFFER:
        if (w[3] > 0xFFFFFF) return false;
        b.depth = {w[3] << 8, w[0], w[4], w[2]}; break;
      case ATTRIBUTES:
        if (w[0] >= limit) return false;
        b.buffers[w[0]] = {w[3], w[1], w[2]}; break;
      case FETCH_SHADER:
        b.fetch = w[0]; b.elements = w[1]; b.divisor[0] = w[2]; b.divisor[1] = w[3]; break;
      case SHADER_MODE: b.mode = w[0]; break;
      case SHADER:
        if (w[0] >= b.stages.size()) return false;
        b.stages[w[0]].descriptor = w[1]; break;
      case TEXTURE: case SAMPLER: case UNIFORM_BLOCK: case UNIFORMS: {
        const uint32_t k = w[0] >> 16, slot = w[0] & 65535;
        const auto bound = op == TEXTURE || op == SAMPLER ? DrawPacket::sampler_slots : limit;
        if (k >= b.stages.size() || (op != UNIFORMS && slot >= bound)) return false;
        auto& s = b.stages[k];
        if (op == TEXTURE) std::copy_n(w + 1, 7, s.textures[slot].begin());
        else if (op == SAMPLER) {
          std::copy_n(w + 1, 3, s.samplers[slot].begin());
          s.sampler_set.set(slot);
        } else if (op == UNIFORM_BLOCK) s.blocks[slot] = {w[2], w[1], 0};
        else {
          if (slot + n - 1 > s.registers.size()) return false;
          for (uint32_t i = 0; i < n - 1; ++i) {
            s.registers[slot + i] = w[i + 1];
            s.register_set.set(slot + i);
          }
        }
        break;
      }
      default: break;
    }
    return true;
  }
};
}  // namespace gfx
