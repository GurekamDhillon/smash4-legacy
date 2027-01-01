// SPDX-License-Identifier: GPL-3.0-or-later
// A prepared movement table is input. Check existing file identities before
// opening a truncating log or replacing a policy, report, picture or cache.
#pragma once
#include <filesystem>
#include <string>
#include <string_view>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace driver::movement_files {
namespace fs = std::filesystem;

struct Outputs {
  const char* log = nullptr;
  const char* policy_dir = nullptr;   // only when explicitly writing the policy
  const char* writable_saves = nullptr;
  std::string_view draw{};
  bool windows = false;
  bool windowed_player = false;
  const char* cache = nullptr;
  const char* shader_dump = nullptr;
};

inline fs::path utf8(const char* path) { return fs::path(reinterpret_cast<const char8_t*>(path)); }

inline bool separate(const fs::path& source, const fs::path& target) {
  std::error_code error;
  if (!fs::exists(target, error)) return !error;
  const bool same = fs::equivalent(source, target, error);
  return !error && !same;
}

inline bool allowed(const char* table, const Outputs& out) try {
  if (!table) return true;
  const auto source = utf8(table);
  if (!fs::is_regular_file(source)) return false;
  // The log uses narrow fopen. Also protect the UTF-8 name supplied by the
  // player when the Windows narrow code page interprets the bytes differently.
  if (out.log && !separate(source, out.log)) return false;
#ifdef _WIN32
  if (out.log && !separate(source, utf8(out.log))) return false;
#endif
  if (out.policy_dir && !separate(source, utf8(out.policy_dir) / ".legacy-save-mode")) return false;
  if (out.writable_saves) {
    const auto root = utf8(out.writable_saves);
    if (fs::exists(root)) {
      for (auto p = fs::canonical(source).parent_path(); ; p = p.parent_path()) {
        if (fs::equivalent(p, root)) return false;
        if (p == p.root_path()) break;
      }
      // Saves use temporary files inside the marked tree before a rename.
      // A hard link or a symbolic link there may point outside the tree.
      if (fs::exists(root / "smash4-legacy-saves.txt")) {
        const bool linked = fs::hard_link_count(source) > 1;
        for (const auto& file : fs::recursive_directory_iterator(root)) {
          // A later save may follow a linked directory skipped by this walk.
          if (file.is_symlink()) return false;
#ifdef _WIN32
          const DWORD flags = GetFileAttributesW(file.path().c_str());
          if (flags == INVALID_FILE_ATTRIBUTES || (flags & FILE_ATTRIBUTE_REPARSE_POINT)) return false;
#endif
          if (linked && !separate(source, file.path())) return false;
        }
      }
    }
  }
  if (!out.draw.empty()) {
    if (!separate(source, "screens.txt") || !separate(source, "times.txt") ||
        (out.windows && !separate(source, "windows.txt"))) return false;
  }
  const bool render = out.windowed_player || (!out.draw.empty() && out.draw != "cpu");
  if (render && out.cache && *out.cache && !separate(source, out.cache)) return false;
  if (render && out.shader_dump) {
    // Vulkan opens <folder>/<name>.spv through narrow fopen. The names
    // are only known while drawing, so check existing targets up front.
    if (!*out.shader_dump) return false;
    const fs::path folder(std::string(out.shader_dump) + "/");
    if (fs::exists(folder)) {
      for (const auto& file : fs::directory_iterator(folder)) {
        const auto ext = file.path().extension().native();
        if (ext.size() == 4 && (ext[1] == 's' || ext[1] == 'S') &&
            (ext[2] == 'p' || ext[2] == 'P') && (ext[3] == 'v' || ext[3] == 'V') &&
            !separate(source, file.path())) return false;
      }
    }
  }
  return true;
} catch (const fs::filesystem_error&) {
  return false;
}
} // namespace driver::movement_files
