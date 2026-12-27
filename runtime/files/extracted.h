// Read-only extracted titles. Includes only code, content and meta, never host saves.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "content.h"
#include <charconv>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string_view>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace content::extracted {
namespace fs = std::filesystem;
using Paths = std::vector<fs::path>;

static bool plain(const fs::path& path, bool dir) {
  std::error_code e;
  auto s = fs::symlink_status(path, e);
  if (e || !(dir ? fs::is_directory(s) : fs::is_regular_file(s))) return false;
#ifdef _WIN32
  const DWORD flags = GetFileAttributesW(path.c_str());
  if (flags == INVALID_FILE_ATTRIBUTES || (flags & FILE_ATTRIBUTE_REPARSE_POINT)) return false;
#endif
  return true;
}

static std::string filename(const fs::path& p) {
  const auto s = p.filename().u8string();
  return {reinterpret_cast<const char*>(s.data()), s.size()};
}
static std::string key(std::string s) {
  for (char& c : s) if (c >= 'A' && c <= 'Z') c = char(c + 32);
  return s;
}

// Read just the title id. Never interpret XML directives, load a DTD or use the directory's display name.
static uint64_t title_id(const fs::path& root, bool require_v304 = false) {
  const auto xml = root / "code" / "app.xml";
  if (!plain(root / "code", true) || !plain(xml, false)) return 0;
  std::error_code e;
  const auto size = fs::file_size(xml, e);
  if (e || !size || size > 65536) return 0;
  std::string s((size_t)size, '\0');
  if (!std::ifstream(xml, std::ios::binary).read(s.data(), (std::streamsize)size)) return 0;
  if (require_v304) {
    auto version = s.find("<title_version");
    if (version == s.npos || s.find_first_of(" \t\r\n>", version + 14) != version + 14 ||
        s.find("<title_version", version + 14) != s.npos) return 0;
    version = s.find('>', version);
    if (version == s.npos || !std::string_view(s).substr(version).starts_with(">0130</title_version>")) return 0;
  }
  auto tag = s.find("<title_id");
  if (tag == s.npos || s.find_first_of(" \t\r\n>", tag + 9) != tag + 9 || s.find("<title_id", tag + 9) != s.npos) return 0;
  auto first = s.find('>', tag);
  if (first == s.npos || first + 17 > s.size() || s.compare(first + 17, 11, "</title_id>") != 0) return 0;
  const char* begin = s.data() + first + 1;
  uint64_t id = 0;
  auto r = std::from_chars(begin, begin + 16, id, 16);
  return r.ec == std::errc{} && r.ptr == begin + 16 ? id : 0;
}

static bool mount(const fs::path& input, bool probe, const char* archives, uint64_t& title, std::vector<Node>& nodes,
                  Paths& files, std::string& problem, bool outfits = false) {
  auto fail = [&](const char* why) { problem = why; return false; };
  std::error_code e;
  const auto root = fs::absolute(input, e);
  if (e || !plain(root, true)) return fail("expected a regular extracted game directory");
  fs::path base, update;
  uint64_t base_id = 0, update_id = 0;
  auto add = [&](const fs::path& p, uint64_t id) {
    if ((id >> 32) == 0x00050000) {
      if (base_id) return fail("multiple base games in the dump folder");
      base = p; base_id = id;
    } else if ((id >> 32) == 0x0005000E) {
      if (update_id) return fail("multiple updates in the dump folder");
      update = p; update_id = id;
    }
    return true; // other titles, including DLC, are never mapped over the game
  };
  if (auto id = title_id(root)) {
    if (!add(root, id)) return false;
  } else {
    for (fs::directory_iterator it(root, e), end; !e && it != end; it.increment(e))
      if (plain(it->path(), true) && !add(it->path(), title_id(it->path()))) return false;
    if (e) return fail("cannot list the dump folder");
  }
  if (!base_id && !update_id) return fail("no base game or update found with a valid code/app.xml");
  if (archives && !probe) return fail("partial archives are for update diagnostics only");
  if (!base_id && !probe) return fail("the dump has the update but no base game");
  if (outfits && (!base_id || update_id != 0x0005000e10144f00ull || title_id(update,true) != update_id))
    return fail("Legacy outfits require the US base game and update v304");
  if (base_id && probe) return fail("use a normal run with a complete dump");
  if (base_id && update_id && (uint32_t)base_id != (uint32_t)update_id)
    return fail("the extracted update is for another game");
  if ((base_id && !plain(base / "content", true)) || (update_id && !plain(update / "content", true)))
    return fail("missing extracted content folder");
  title = base_id ? base_id : (0x0005000000000000ull | (uint32_t)update_id);
  Paths layers;
  if (update_id) layers.push_back(update);
  if (base_id) layers.push_back(base);
  std::vector<Paths> folders{layers};
  nodes.push_back({"", true, 0, 0, 0, 0});
  files.emplace_back();
  uint32_t content_index = 0;
  for (size_t i = 0; i < nodes.size(); ++i) {
    if (!nodes[i].dir) continue;
    struct Entry { bool dir = false; Paths paths; };
    std::map<std::string, Entry> here;
    for (const auto& folder : folders[i]) {
      std::set<std::string> seen;
      for (fs::directory_iterator it(folder, e), end; !e && it != end; it.increment(e)) {
        const auto& path = it->path();
        const auto name = key(filename(path));
        if (!i && name != "code" && name != "content" && name != "meta") continue;
        if (!seen.insert(name).second) return fail("ambiguous file names in one layer");
        bool dir = plain(path, true);
        if ((!dir && !plain(path, false)) || name.find_first_of("\\:") != name.npos)
          return fail("unsupported entry or link in extracted game");
        auto& entry = here[name];
        if (entry.paths.empty()) entry.dir = dir;
        else if (!(entry.dir && dir)) continue;
        entry.paths.push_back(path);
      }
      if (e) return fail("cannot enumerate extracted files");
    }
    // A legacy extraction may contain unrelated developer files. Never expose
    // the directory to the guest. Only the four explicit archives are mounted.
    if (archives && i && i == content_index) {
      const fs::path dir{std::u8string(reinterpret_cast<const char8_t*>(archives))};
      if (!plain(dir, true)) return fail("invalid partial archive folder");
      for (const char* key : {"dt00", "dt01", "ls", "resource"}) {
        const auto path = dir / key;
        if (!plain(path, false) || !fs::file_size(path,e) || e)
          return fail("partial boot needs dt00, dt01, ls and resource");
        if (!here.count(key)) here[key].paths.push_back(path);
      }
    }
    if (nodes.size() + here.size() > 1000000) return fail("too many extracted entries");
    nodes[i].first = (uint32_t)nodes.size();
    nodes[i].count = (uint32_t)here.size();
    folders[i].clear();
    for (auto& [name, entry] : here) {
      if (!i && name == "content" && entry.dir) content_index = (uint32_t)nodes.size();
      const auto& path = entry.paths.front();
      const uint64_t size = entry.dir ? 0 : fs::file_size(path, e);
      if (e || size > UINT32_MAX) return fail("missing or oversized extracted game file");
      nodes.push_back({filename(path), entry.dir, 0, 0, 0, size});
      files.push_back(entry.dir ? fs::path{} : path);
      folders.push_back(entry.dir ? std::move(entry.paths) : Paths{});
    }
  }
  return true;
}

static bool read(const fs::path& path, uint64_t size, uint64_t pos, void* to, uint32_t bytes) {
  std::error_code e;
  if (!plain(path, false) || fs::file_size(path, e) != size || e) return false;
  std::ifstream in(path, std::ios::binary);
  return in.seekg((std::streamoff)pos) && (!bytes || in.read(static_cast<char*>(to), bytes));
}
}  // namespace content::extracted
