// Draws the game while it runs without a window and saves chosen frames as pictures. For finding out what is still missing:
// anything we cannot draw is left out and counted by name. The pictures come from the game, so they stay in private/.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../gfx/draw_bridge.h"
#include "../gfx/vulkan_draw.h"
#include "run_watch.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <set>
#include <string>

namespace driver {
class Pictures {
public:
  uint64_t saved = 0, unwritten = 0;
  // where: "card" or "cpu". frames: numbers with commas between them.
  bool open(const std::string& where, const std::string& frames, std::string& why) {
    if (where == "card") {
      card_.reset(gfx::open_vulkan(why));
      if (!card_) return false;
      std::fprintf(stderr, "drawing on %s\n", card_->fault());
    } else if (where != "cpu") { why = "--draw takes card or cpu"; return false; }
    for (size_t at = 0; at < frames.size();) {
      const size_t end = std::min(frames.find(',', at), frames.size());
      const std::string one = frames.substr(at, end - at);
      if (one.empty() || one.size() > 9 || one.find_first_not_of("0123456789") != std::string::npos) { why = "--pictures takes frame numbers with commas"; return false; }
      wanted_.insert(std::stoull(one));
      at = end + 1;
    }
    bridge_ = std::make_unique<gfx::DrawBridge>();
    bridge_->use(card_.get());
    bridge_->keep_going();
    if (!wanted_.empty()) std::filesystem::create_directories("pictures");
    return true;
  }
  bool near_sample(uint64_t frame) const {
    const auto next = wanted_.lower_bound(frame);
    return next != wanted_.end() && *next - frame <= 2;
  }
  void command(const uint32_t* words, size_t count) {
    const auto start = std::chrono::steady_clock::now();
    bridge_->submit(words, count);
    spent_ += std::chrono::steady_clock::now() - start;
  }
  void after(uint64_t frame) {
    watch_.after(frame, *bridge_, card_.get());
    if (!wanted_.count(frame)) return;
    for (const uint32_t screen : {1u, 4u}) {
      const auto* image = bridge_->presented(screen);
      const std::string name = "pictures/" + std::to_string(frame) + (screen == 1 ? "-tv.bmp" : "-gamepad.bmp");
      size_t lit = 0;
      if (image) for (const uint32_t c : image->rgba) lit += (c >> 8) != 0;
      std::fprintf(stderr, "PICTURE %llu %s: %s, %zu lit pixels\n", (unsigned long long)frame, screen == 1 ? "TV" : "GamePad", image ? "drawn" : "nothing shown yet", lit);
      if (image) { if (save(name, *image)) ++saved; else ++unwritten; }
    }
  }
  void skipped() { watch_.skipped(); }
  void finish() { watch_.report(card_.get(), "screens.txt"); }
  uint64_t drawn() const { return bridge_->rendered() - bridge_->draws_left_out(); }
  uint64_t left_out() const { return bridge_->draws_left_out(); }
  void report() const {
    std::fprintf(stderr, "DRAWN %llu of %llu draws, %llu streamed vertices, %.1f s spent drawing\n", (unsigned long long)drawn(),
                 (unsigned long long)bridge_->draws(), (unsigned long long)bridge_->streamed(), std::chrono::duration<double>(spent_).count());
    if (bridge_->approximate_draws()) std::fprintf(stderr, "APPROXIMATE %llu draws with an anisotropic filter\n", (unsigned long long)bridge_->approximate_draws());
    // Where the time goes, for the next thing to make faster
    if (card_) std::fprintf(stderr, "%s\n", card_->report().c_str());
    for (const auto& [why, n] : bridge_->scan().read_back()) std::fprintf(stderr, "BACK %llu times: %s\n", (unsigned long long)n, why.c_str());
    if (bridge_->scan().vertices_back()) std::fprintf(stderr, "BACK %llu times: streamed vertices\n", (unsigned long long)bridge_->scan().vertices_back());
    for (const auto& [why, n] : bridge_->scan().streams_here()) std::fprintf(stderr, "BY HAND %llu streams, the card could not: %s\n", (unsigned long long)n, why.c_str());
    for (const auto& [why, n] : bridge_->left_out()) std::fprintf(stderr, "LEFT OUT %llu %s\n", (unsigned long long)n, why.c_str());
  }

private:
  std::unique_ptr<gfx::Card> card_;              // goes after the bridge that uses it
  std::unique_ptr<gfx::DrawBridge> bridge_;
  std::set<uint64_t> wanted_;
  RunWatch watch_;
  std::chrono::steady_clock::duration spent_{};
  static bool save(const std::string& name, const gfx::Scanout::Image& image) {
    FILE* f = std::fopen(name.c_str(), "wb");
    if (!f) return false;
    uint8_t head[54] = {'B', 'M'};
    auto put = [&](int at, uint32_t v) { for (int i = 0; i < 4; ++i) head[at + i] = uint8_t(v >> (8 * i)); };
    put(2, 54 + image.width * image.height * 4); put(10, 54); put(14, 40); put(18, image.width); put(22, 0u - image.height); put(26, 1 | 32u << 16);
    std::vector<uint8_t> rows(size_t(image.width) * image.height * 4);
    for (size_t i = 0; i < image.rgba.size(); ++i) { const uint32_t c = image.rgba[i]; rows[i * 4] = uint8_t(c >> 8); rows[i * 4 + 1] = uint8_t(c >> 16); rows[i * 4 + 2] = uint8_t(c >> 24); rows[i * 4 + 3] = 255; }
    const bool ok = std::fwrite(head, 1, sizeof head, f) == sizeof head && std::fwrite(rows.data(), 1, rows.size(), f) == rows.size();
    return !std::fclose(f) && ok;
  }
};
}  // namespace driver
