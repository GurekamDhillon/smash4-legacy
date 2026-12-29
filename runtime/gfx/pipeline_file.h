// Driver-specific compiled pipelines stay local. A missing, stale or broken
// file must never prevent a cold start.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "scanout.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace gfx {
class PipelineFile {
  std::filesystem::path path_;
public:
  static constexpr size_t limit = 256u << 20;
  void load(Card& card) noexcept try {
    const char* file = std::getenv("S4_PIPELINES");
    if (!file || !*file) return;
    path_ = file;
    std::ifstream in(path_, std::ios::binary | std::ios::ate);
    if (!in) { std::fputs("COMPILED BEFORE: nothing yet\n", stderr); return; }
    const std::streamoff size = in.tellg();
    bool ready = false;
    if (size > 0 && size <= std::streamoff(limit)) {
      std::vector<uint8_t> data(static_cast<size_t>(size));
      in.seekg(0);
      if (in.read(reinterpret_cast<char*>(data.data()), size)) ready = card.use_compiled(data.data(), data.size());
    }
    std::fprintf(stderr, "COMPILED BEFORE: %s\n", ready ? "taken over" : "invalid or from another card or driver, not used");
  }
  catch (...) {
    path_.clear();
    std::fputs("Vulkan cache unavailable, starting cold\n", stderr);
  }
  void save(Card& card) const noexcept try {
    if (path_.empty()) return;
    const auto bytes = card.compiled();
    if (bytes.empty() || bytes.size() > limit) return;
    auto temp = path_;
    temp += "." + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".new";
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    if (out) {
      out.write(reinterpret_cast<const char*>(bytes.data()), bytes.size());
      out.close();
      std::error_code error;
      if (out) {
        std::filesystem::rename(temp, path_, error);
        if (!error) return;
      }
      std::filesystem::remove(temp, error);
    }
    std::fputs("what was compiled could not be kept\n", stderr);
  }
  catch (...) { std::fputs("Vulkan cache could not be saved\n", stderr); }
};
} // namespace gfx
