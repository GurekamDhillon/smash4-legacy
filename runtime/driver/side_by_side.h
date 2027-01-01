// Draws the same commands in two ways at once, for example on the CPU and on the graphics card, and names the first draw
// after which their pictures are not the same. Slow: for chosen frames only.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../gfx/draw_bridge.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>
#include <string>
#include <vector>

namespace driver {
class SideBySide {
public:
  // A difference counts when some channel is off by more than this, in more than one of a thousand pixels: rounding and
  // the edges of triangles may differ between two correct ways.
  static constexpr float visible = 8.f / 255;
  bool watching = false;                                 // compare after each draw. Off: only draw
  uint64_t compared = 0, found = 0;
  SideBySide(gfx::DrawBridge& one, gfx::DrawBridge& two, const char* first, const char* second) : one_(one), two_(two), names_{first, second} {
    one.follow_with(&two, [](void* self, uint32_t op) { static_cast<SideBySide*>(self)->after(op); }, this);
  }
  ~SideBySide() { one_.follow_with(nullptr, nullptr, nullptr); }
  void begin(uint64_t frame, bool watch) { frame_ = frame; draw_ = 0; done_ = false; watching = watch; }
  std::string first;                                     // the first difference, for tests and the end of a run

private:
  gfx::DrawBridge &one_, &two_;
  const char* names_[2];
  uint64_t frame_ = 0, draw_ = 0, left_[2] = {};
  bool done_ = false;
  std::set<std::string> told_;
  std::vector<uint64_t> a_, b_;

  void say(const std::string& what) {
    if (first.empty()) first = what;
    ++found;
    std::fprintf(stderr, "DIFFER frame %llu draw %llu: %s\n", (unsigned long long)frame_, (unsigned long long)draw_, what.c_str());
  }
  // How much of a surface differs. Empty: nothing that counts.
  std::string difference(uint32_t address, bool sign) {
    gfx::Surface s, t;
    const bool one = one_.surfaces().held_pixels(address, s, a_), two = two_.surfaces().held_pixels(address, t, b_);
    if (one != two) return std::string("only ") + names_[two] + " has a picture there";
    if (!one || a_ == b_) return {};
    if (!(s == t) || a_.size() != b_.size()) return "they hold different surfaces there";
    size_t off = 0, channels[4]{}, worst_pixel = 0;
    float worst = 0;
    uint32_t left = ~0u, top = ~0u, right = 0, bottom = 0;
    for (size_t i = 0; i < a_.size(); ++i) if (a_[i] != b_[i]) {
      const auto x = gfx::color::unpack(s.format, a_[i], sign), y = gfx::color::unpack(s.format, b_[i], sign);
      float gap = 0;
      for (unsigned k = 0; k < 4; ++k) {
        const float d = std::abs(x[k] - y[k]) / std::max(1.f, std::max(std::abs(x[k]), std::abs(y[k])));
        const float error = std::isfinite(d) ? d : 1.f;
        if (error > visible) ++channels[k];
        gap = std::max(gap, error);
      }
      if (gap > worst) { worst = gap; worst_pixel = i; }
      if (gap <= visible) continue;
      const auto px = uint32_t(i % s.pitch), py = uint32_t(i / s.pitch);
      left = std::min(left, px); right = std::max(right, px); top = std::min(top, py); bottom = std::max(bottom, py);
      ++off;
    }
    if (off * 1000 <= a_.size()) return {};
    char text[360];
    std::snprintf(text, sizeof text, "%.2f%% of it differs, by up to %.3f, between (%u, %u) and (%u, %u)"
                  ", RGBA counts %zu/%zu/%zu/%zu, worst at (%u, %u) raw %016llX vs %016llX (%s)",
                  100. * double(off) / double(a_.size()), worst, left, top, right, bottom,
                  channels[0], channels[1], channels[2], channels[3], uint32_t(worst_pixel % s.pitch), uint32_t(worst_pixel / s.pitch),
                  (unsigned long long)a_[worst_pixel], (unsigned long long)b_[worst_pixel], sign ? "signed" : "unsigned");
    return text;
  }
  void after(uint32_t op) {
    if (op != gfx::DRAW && op != gfx::DRAW_INDEXED && op != gfx::CLEAR_COLOR && op != gfx::COPY_SURFACE) return;
    ++draw_;
    // One of them can leave a draw out that the other makes
    const uint64_t now[2] = {one_.draws_left_out(), two_.draws_left_out()};
    const bool out[2] = {now[0] != left_[0], now[1] != left_[1]};
    left_[0] = now[0]; left_[1] = now[1];
    if (out[0] != out[1]) {
      const auto& b = out[0] ? one_ : two_;
      const std::string what = std::string("only ") + names_[out[1]] + " leaves it out: " + (b.render_error() ? b.render_error() : "no reason");
      if (told_.insert(what).second) say(what);
    }
    if (!watching || done_ || (op != gfx::DRAW && op != gfx::DRAW_INDEXED) || !one_.last()) return;
    const auto& p = *one_.last();
    const auto& b = p.bindings;
    if (b.clip >> 22 & 1) return;
    ++compared;
    for (unsigned i = 0; i < 8; ++i) if (b.color[i].address && b.channel_masks >> (4 * i) & 15) {
      const auto what = difference(b.color[i].address, (b.color[i].info >> 12 & 15) == 1);
      if (what.empty()) continue;
      done_ = true;                                      // whatever comes after it in this frame may only repeat it
      char text[640];
      std::snprintf(text, sizeof text, "target %u at %08X, format %02X, tiles %u: %s. Programs %08X and %08X, shape %u, %u corners, blend %08X, depth %08X, masks %08X, alpha test %03X", i, b.color[i].address, b.color[i].info >> 2 & 63,
                    b.color[i].info >> 8 & 15, what.c_str(), b.stages[0].descriptor, b.stages[1].descriptor, p.draw.shape, p.draw.count, b.blend[i], b.depth_control, b.channel_masks, b.alpha_test);
      std::string all = text;
      if (b.alpha_to_mask) all += ", alpha to mask enabled";
      for (uint32_t k = 0; k < p.draw.shaders[1].sampler_count && k < gfx::DrawPacket::sampler_slots; ++k) {
        const auto* entry = ppc::span(p.draw.shaders[1].samplers + k * 12 + 8, 4, false);
        uint32_t slot = 0;
        if (entry) std::memcpy(&slot, entry, 4);
        slot = ppc::swapped(slot);
        if (!entry || slot >= gfx::DrawPacket::sampler_slots) continue;
        const auto& t = b.stages[1].textures[slot];
        std::snprintf(text, sizeof text, "\n  texture %u at %08X, format %02X, %u x %u", slot, t[2], t[1] >> 26, 1 + (t[0] >> 19), 1 + (t[1] & 8191));
        all += text;
        if (t[2] != b.color[i].address) if (const auto before = difference(t[2], false); !before.empty()) all += ", already different: " + before;
      }
      say(all);
      return;
    }
  }
};
}  // namespace driver
