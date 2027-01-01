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
    if (current_ || sink == receive) return false;
    current_ = this;
    previous_ = sink;
    sink = receive;
    return true;
  }
  bool attached() const { return current_ == this && sink == receive; }
  // Standalone observers can chain another renderer. Rollback cannot:
  // receive() also forwards hidden packets and redraws to the saved sink.
  bool rollback_attached() const { return attached() && driver_digest && previous_ == driver_digest; }
  // Keep the driver's original packet digest in the chain during replay.
  // A displaced sink cannot be switched into replay mode.
  bool hidden_replay(bool on) {
    const bool active = attached();
    hidden_ = on && active;
    return active;
  }
  void detach() {
    hidden_ = false;
    if (current_ != this) return;
    if (sink == receive) sink = previous_;
    current_ = nullptr;
  }
  bool inspect(uint32_t structure, std::vector<uint64_t>& pixels) { return scan_.inspect(structure, pixels); }
  void use(Card* card) { scan_.card = card; }     // before the first command
  void keep_going() { scan_.keep_going = true; }  // see Scanout
  const std::map<std::string, uint64_t>& left_out() const { return scan_.left_out(); }
  bool submit(const uint32_t* words, size_t count) {
    remaining_ = 4 * 1024 * 1024;
    const auto timing = in(Phases::Commands);
    if (scan_.card) ++scan_.card->phases.commands;
    if (!words || !count || count > 1026) return reject("invalid sink packet size");
    return packet(words, count, 0);
  }
  // Going back in time: take a moment at the start of a frame, together with the game's own state. After going back, give
  // the commands of the frames that are played again and not shown to `follow`, and the one that is shown to `submit`.
  using Contexts = std::map<uint32_t, std::shared_ptr<const DrawPacket::Bindings>>;
  struct Moment { DrawPacket::Bindings bindings; Contexts contexts; Scanout::Moment scan; };
  Moment moment() { return {bindings_, contexts_, scan_.moment()}; }
  void back_to(const Moment& m, const Scanout::Range* changed, size_t count) { movie_ = {}; bindings_ = m.bindings; contexts_ = m.contexts; scan_.back_to(m.scan, changed, count); }
  void back_to(const Moment& m) { const Scanout::Range everything{0, 0xFFFFFFFF}; back_to(m, &everything, 1); }
  // For runs that only draw some frames: takes over the state that the commands of the others leave, and draws nothing.
  // Surfaces and memory stay as they were.
  bool learn(const uint32_t* words, size_t count) {
    learning_ = true;
    const bool ok = submit(words, count);
    learning_ = false;
    return ok;
  }
  bool follow(const uint32_t* words, size_t count) {
    struct Scope {
      bool& value;
      bool saved;
      explicit Scope(bool& flag) : value(flag), saved(flag) { value = true; }
      ~Scope() { value = saved; }
    } scope(following_);
    if (twin_) {
      Scope twin_scope(twin_->following_);
      return submit(words, count);
    }
    return submit(words, count);
  }
  // Another bridge gets every command right after this one, with display lists taken apart, and `then` is told.
  void follow_with(DrawBridge* twin, void (*then)(void*, uint32_t op), void* data) { twin_ = twin; then_ = then; then_data_ = data; }
  Scanout& surfaces() { return scan_; }            // for comparing two ways of drawing
  const DrawPacket* last() const { return draws_ ? &last_ : nullptr; }
  const Scanout::Image* presented(uint32_t screen) const { return scan_valid_ ? scan_.presented(screen) : nullptr; }
  uint64_t draws() const { return draws_; }
  uint64_t rendered() const { return occurrences(DrawIssue::Rendered); }
  uint64_t fragments() const { return scan_.fragments(); }
  uint64_t approximate_draws() const { return scan_.approximate_draws(); }
  const Scanout& scan() const { return scan_; }
  uint64_t draws_left_out() const { return scan_.draws_left_out(); }
  uint64_t streamed() const { return scan_.streamed(); }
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
  bool inspect_only_, following_ = false, learning_ = false, hidden_ = false;
  DrawBridge* twin_ = nullptr;
  void (*then_)(void*, uint32_t) = nullptr;
  void* then_data_ = nullptr;
  DrawPacket::Bindings bindings_{};
  Contexts contexts_;                              // what each one was left with, except the one in use
  DrawPacket last_{};
  Scanout scan_;
  MoviePlanes movie_;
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
    if (!self) return;
    if (self->previous_) self->previous_(w, n);
    if (self->hidden_) self->follow(w, n);
    else self->submit(w, n);
  }
  bool reject(const char* reason) {
    if (scan_.keep_going) { scan_.leave_out(reason); return true; }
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
    if (twin_ && learning_) {
      twin_->learning_ = true;
      const bool ok = one(op, words, count) & twin_->one(op, words, count);
      twin_->learning_ = false;
      return ok;
    }
    if (twin_) {
      const bool ok = one(op, words, count) & twin_->one(op, words, count);
      if (then_) then_(then_data_, op);
      return ok;
    }
    return one(op, words, count);
  }
  bool one(uint32_t op, const uint32_t* words, size_t count) {
    const auto* w = words + 1;
    const auto n = uint32_t(count - 1);
    MoviePlanes planes;
    if (op == SWAP || op == CONTEXT || following_ || learning_) movie_ = {};
    else if (op == TEXTURE && scan_.keep_going) {
      if (n == 8) movie_.texture(w); else movie_ = {};
    }
    else if (op == DRAW || op == DRAW_INDEXED) { planes = movie_; movie_ = {}; }
    if (const bool known = bind(op, w, n); learning_) return true;
    else if (!known) {
      if (!scan_.keep_going) return reject("unsupported packet size, stage or binding slot");
      char text[96];
      std::snprintf(text, sizeof text, "unsupported packet size, stage or binding slot: command %u, %u words, first %X", op, n, n ? w[0] : 0);
      scan_.leave_out(text);
      return true;
    }
    if (following_) {
      if (op != DRAW && op != DRAW_INDEXED) { if (scan_valid_ && !scan_.follow(words, count)) scan_valid_ = false; return true; }
      scan_.follow(bindings_);
      if (!bindings_.stream_out) return true;
      last_.collect(bindings_, draws_, op == DRAW_INDEXED, w, failed_ != nullptr);
      if (scan_valid_ && !scan_.follow(last_)) scan_valid_ = false;
      return true;
    }
    if (op == DRAW || op == DRAW_INDEXED) {
      { const auto timing = in(Phases::Packets); last_.collect(bindings_, ++draws_, op == DRAW_INDEXED, w, failed_ != nullptr); }
      const auto timing = in(Phases::Surfaces);
      if (scan_valid_) {
        if (!inspect_only_ && scan_.draw(last_, planes)) last_.draw.issue = DrawIssue::Rendered;
        else { scan_valid_ = false; first_unrendered_ = op; }
      }
      ++issues_[static_cast<size_t>(last_.draw.issue)];
      if (report_) report_(last_, data_);
      return true;
    }
    const auto timing = in(op == INVALIDATE ? Phases::Changes : Phases::Surfaces, op >= DRAW);
    if (scan_valid_ && ((inspect_only_ && op == TO_SCREEN) || !scan_.submit(words, count))) {
      scan_valid_ = false;
      first_unrendered_ = op;
    }
    return true;
  }
  Phases::In in(Phases::Phase to, bool counts = true) { return Phases::In(counts && scan_.card ? &scan_.card->phases : nullptr, to); }
  // GX2SetContextState. While a context is in use the chip writes its registers down in it, and loads them when the game
  // comes back to it. Without a context they stay as they are, and nobody writes them down. The first time a context is
  // seen, what the game does not set has values that we did not see.
  void change_context(uint32_t to) {
    auto& b = bindings_;
    if (b.context == to) return;
    if (b.context) {
      if (contexts_.size() >= 64 && !contexts_.contains(b.context)) contexts_.clear();
      contexts_[b.context] = std::make_shared<const DrawPacket::Bindings>(b);
    }
    if (const auto known = contexts_.find(to); known != contexts_.end()) b = *known->second;
    else if (to) { b = {}; b.inherited = true; }
    b.context = to;
  }
  // GX2SetDefaultState. Values from decaf-emu, src/libdecaf/src/cafe/libraries/gx2/gx2_contextstate.cpp. Only the
  // state that drawing reads. Buffers, textures and shaders still have to be bound again.
  static void defaults(DrawPacket::Bindings& b) {
    b.depth_control = 0x16 | 7u << 8 | 2u << 11 | 2u << 14 | 2u << 17 | 7u << 20 | 2u << 23 | 2u << 26 | 2u << 29;
    b.polygon = 2u << 5 | 2u << 8;
    b.stencil_masks = {0xFFFF01, 0xFFFF01}; b.stencil_masks_set = true;
    b.restart = 0xFFFFFFFF; b.restart_set = true;
    b.alpha_test = 1;
    b.channel_masks = 0xFFFFFFFF;
    b.color_control = 0xCC0000;
    b.blend.fill(4 | 5u << 8 | 4u << 16 | 5u << 24 | 1u << 29);
    b.blend_color_set = true;
    b.clip = 1u << 24;
    b.point_size = 8 | 8u << 16; b.line_width = 8;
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
    if (op <= TESS_MAX) b.written.set(op);
    constexpr auto limit = DrawPacket::slots;
    switch (op) {
      case CONTEXT: change_context(w[0]); break;
      case DEFAULTS: { const auto id = b.context; b = {}; b.context = id; defaults(b); break; }
      case RESTART_INDEX: b.restart = w[0]; b.restart_set = true; break;
      case ALPHA_TEST: b.alpha_test = w[0]; b.alpha_reference = w[1]; break;
      case BLEND_COLOR: std::copy_n(w, 4, b.blend_color.begin()); b.blend_color_set = true; break;
      case STENCIL_MASK: std::copy_n(w, 2, b.stencil_masks.begin()); b.stencil_masks_set = true; break;
      case ALPHA_TO_MASK: b.alpha_to_mask = w[0] & 1; break;
      case POLYGON: b.polygon = w[0]; break;
      case POLYGON_OFFSET: std::copy_n(w, 5, b.polygon_offset.begin()); break;
      case CLIP: b.clip = w[0]; break;
      case POINT_SIZE: b.point_size = w[0]; break;
      case LINE_WIDTH: b.line_width = w[0]; break;
      case STREAM_ENABLE: b.stream_out = w[0]; break;
      case SPECIAL:                                  // number 0 is for clearing: off sets the usual clipping. Number 1 sets no register
        if (w[0] > 1 && w[1]) b.special = true;
        if (w[0]) break;
        b.special = w[1] != 0;
        if (!b.special) { b.clip = 1u << 24; b.written.set(CLIP); }
        break;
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
