// SPDX-License-Identifier: GPL-3.0-or-later
// Offline Legacy only. Import the private reference once at boot. Never
// mutate the source files or keep pointers into a decoder's output.
#pragma once
#include "auto_landing.h"
#include "../../game/parameters.h"
#include <filesystem>
#include <fstream>
#include <iterator>
#include <locale>
#include <sstream>
#include <string_view>

namespace os::legacy_dash {
class Rule {
  // Join tools/melee_stats.py codes to the *fighter kind* from
  // tools/hero_moves.py::landing_rows by name. Character-select order
  // differs. Pr is Jigglypuff. Dr uses the mariod body, not its portrait
  // alias, and is independent of Mr. No special forms inherit a value.
  struct Owner { const char* code; unsigned kind; };
  static constexpr Owner owners[] = {
    {"Mr", 3}, {"Dk", 4}, {"Lk", 5}, {"Ss", 6}, {"Ys", 7}, {"Kb", 8},
    {"Fx", 9}, {"Pk",10}, {"Lg",11}, {"Ca",12}, {"Ns",13}, {"Pe",14},
    {"Kp",15}, {"Zd",16}, {"Sk",17}, {"Ms",18}, {"Gw",19}, {"Gn",20},
    {"Fc",21}, {"Pr",35}, {"Dr",36}, {"Mt",51}, {"Fe",54}
  };
  static_assert(std::size(owners) == std::tuple_size_v<decltype(gameplay::Table::fighters)>);
  std::array<uint32_t, auto_landing::rows> speeds{}; // zero means leave this kind alone
  std::array<uint8_t, auto_landing::rows> startup{};
  bool jump = false;
  bool ready = false;

public:
  bool load(const char* path, bool with_jump = false) {
    if (!path || !*path) return false;
    try {
      std::ifstream input(std::filesystem::path(reinterpret_cast<const char8_t*>(path)), std::ios::binary);
      return input && load(input, with_jump);
    } catch (const std::filesystem::filesystem_error&) {
      return false;
    }
  }

  bool load(std::istream& input, bool with_jump = false) {
    // game/prepare.py emits a bounded ASCII table of unsigned decimal
    // words. Unsigned stream extraction alone would accept wrapped negatives.
    std::string bytes(65536, '\0');
    input.read(bytes.data(), std::streamsize(bytes.size()));
    if (!input.eof() || input.bad()) return false;
    bytes.resize(size_t(input.gcount()));
    constexpr std::string_view header = "s4-parameters-v1";
    if (!bytes.starts_with(header) || bytes.find_first_of("+-", header.size()) != bytes.npos) return false;
    std::istringstream file(bytes);
    file.imbue(std::locale::classic());
    gameplay::Table table;
    if (!table.load(file)) return false;
    Rule next;
    next.jump = with_jump;
    for (const auto& owner : owners) {
      const auto* stats = table.find(owner.code);
      if (!stats || owner.kind >= next.speeds.size() || next.speeds[owner.kind] ||
          !(stats->dash_initial_velocity > 0)) return false;
      // Table::load already checks that the reference has finite whole frames.
      if (with_jump) {
        const float frames = stats->jump_startup_time;
        if (!(frames >= 1 && frames <= 9)) return false;
        next.startup[owner.kind] = static_cast<uint8_t>(frames);
      }
      next.speeds[owner.kind] = std::bit_cast<uint32_t>(stats->dash_initial_velocity);
    }
    next.ready = true;
    *this = next;
    return true;
  }

  // Only called on an authenticated v304 decode, before or after the
  // independent landing overlay. Validate every row before changing any.
  bool apply(std::span<uint8_t> data) const {
    constexpr uint8_t header[] = {0xff,0xff,0,0,0,0,0,0,0x20};
    if (!ready || data.size() != auto_landing::size ||
        !std::equal(std::begin(header), std::end(header), data.begin()) ||
        auto_landing::word(data.data() + 9) != speeds.size()) return false;
    auto field = [&](unsigned kind, unsigned col) {
      return data.data() + 13 + 5 * (kind * auto_landing::fields + col);
    };
    for (unsigned kind = 0; kind < speeds.size(); ++kind) {
      const auto* id = field(kind, 0);
      const auto* dash = field(kind, 8);
      if (*id != 5 || auto_landing::word(id + 1) != kind || *dash != 7) return false;
      if (jump) {
        // The installed US v304 squat count is signed integer column 12.
        // Check the original row before writing either movement field.
        const auto* squat = field(kind, 12);
        const auto frames = auto_landing::word(squat + 1);
        if (*squat != 5 || frames < 1 || frames > 9) return false;
      }
      const float old = std::bit_cast<float>(auto_landing::word(dash + 1));
      if (!std::isfinite(old) || (speeds[kind] && !(old > 0))) return false;
    }
    for (const auto& owner : owners) {
      uint8_t* out = field(owner.kind, 8) + 1;
      if (jump) {
        // Input and output are both in [1, 9], so the high bytes are zero.
        field(owner.kind, 12)[4] = startup[owner.kind];
      }
      const uint32_t value = speeds[owner.kind];
      for (unsigned i = 0; i < 4; ++i) out[i] = uint8_t(value >> (24 - 8*i));
    }
    return true;
  }
};

inline Rule active;
inline bool enabled = false;
} // namespace os::legacy_dash
