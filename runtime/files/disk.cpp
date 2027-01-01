// SPDX-License-Identifier: GPL-3.0-or-later
#include "disk.h"
#include "content.h"
#include "../os/os.h"
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <vector>
namespace fs = std::filesystem;

namespace disk {
using os::rd32; using os::wr32;
static fs::path folder_on_pc;
static uint32_t stored;
static std::map<std::string, bool> on_pc;                  // files and directories from the active save folder only
static void detach() { folder_on_pc.clear(); on_pc.clear(); stored = 0; }
// Node: kind, folder it is in, size, room, data, then its name
constexpr uint32_t FLUSHES = BASE, TABLE = BASE + 0x1000, STEP = 0x120, HEAP = BASE + 0x100000;
constexpr uint32_t N_IN = 4, N_SIZE = 8, N_ROOM = 12, N_DATA = 16, N_NAME = 0x20, LONGEST = 0xFF;
static uint32_t at(uint32_t n) { return TABLE + n * STEP; }
// Guest-side per-quota undo records survive ordinary frame restores. Each
// record holds a quota root and either NEW_NODE or a saved node address.
// Initial writes share the original file allocation until bytes are changed.
constexpr uint32_t JOURNAL = TABLE + NODES * STEP, NEW_NODE = ~0u;
static_assert(JOURNAL + NODES * 8 <= HEAP);
static uint32_t undo(uint32_t n) { return JOURNAL + n * 8; }
static uint32_t saved(uint32_t n) { return rd32(undo(n) + 4); }

void format(ppc::Context& c) {
  detach();                                             // a new boot without saves must not reuse the previous directory
  wr32(FLUSHES, 0);
  os::fill(c, TABLE, 0, NODES * (STEP + 8));
  if (!os::heap_create(c, HEAP, BASE + SIZE - HEAP, 0)) os::stop(c, "no room for the save data");
  wr32(at(ROOT), FOLDER); wr32(at(ROOT) + N_IN, ~0u);
}
uint32_t kind(uint32_t n) { return rd32(at(n)); }
uint32_t size(uint32_t n) { return rd32(at(n) + N_SIZE); }
uint32_t data(uint32_t n) { return rd32(at(n) + N_DATA); }
uint32_t quota(uint32_t n) {
  while (n && rd32(at(n) + N_IN)) n = rd32(at(n) + N_IN);
  return n;
}
static bool remember(ppc::Context& c, uint32_t n) {
  if (saved(n) || !rd32(at(n) + N_IN)) return true;
  const uint32_t record = os::heap_alloc(c, HEAP, STEP, 8);
  if (!record) return false;
  os::copy(c, record, at(n), STEP);
  wr32(undo(n), quota(n)); wr32(undo(n) + 4, record);
  return true;
}
static bool shared(uint32_t n) {
  const uint32_t record = saved(n);
  return record && record != NEW_NODE && data(n) && data(n) == rd32(record + N_DATA);
}
std::string name(uint32_t n) { return reinterpret_cast<const char*>(ppc::span(at(n) + N_NAME, LONGEST + 1, false)); }
int next(uint32_t folder, uint32_t from) {
  for (uint32_t n = from; n < NODES; ++n) if (kind(n) && rd32(at(n) + N_IN) == folder) return (int)n;
  return -1;
}
int find(uint32_t folder, const std::string& s) {
  for (int n = next(folder, 0); n >= 0; n = next(folder, (uint32_t)n + 1)) if (content::same_name(name((uint32_t)n), s)) return n;
  return -1;
}
static void set_name(ppc::Context& c, uint32_t n, const std::string& s) {
  os::fill(c, at(n) + N_NAME, 0, LONGEST + 1);
  std::memcpy(ppc::span(at(n) + N_NAME, LONGEST + 1, true), s.data(), std::min<size_t>(s.size(), LONGEST));
}
int create(ppc::Context& c, uint32_t folder, const std::string& s, uint32_t k) {
  for (uint32_t n = 1; n < NODES; ++n) {
    if (kind(n) || saved(n)) continue;                   // a removed original may still come back
    os::fill(c, at(n), 0, STEP);
    wr32(at(n), k); wr32(at(n) + N_IN, folder); set_name(c, n, s);
    if (folder) { wr32(undo(n), quota(folder)); wr32(undo(n) + 4, NEW_NODE); }
    return (int)n;
  }
  return -1;
}
bool resize(ppc::Context& c, uint32_t n, uint32_t bytes) {
  if (bytes > SIZE || !remember(c, n)) return false;
  const uint32_t old = size(n), room = rd32(at(n) + N_ROOM);
  const bool keep = shared(n);
  if (bytes > room || keep) {
    uint32_t want = bytes <= room ? bytes : std::max(bytes, std::min(room * 2, room + 0x100000));
    uint32_t to = want ? os::heap_alloc(c, HEAP, want, 64) : 0;
    if (!to && want > bytes) to = os::heap_alloc(c, HEAP, want = bytes, 64);
    if (bytes && !to) return false;
    if (old && bytes) os::copy(c, to, data(n), std::min(old, bytes));
    if (!keep) os::heap_free(c, HEAP, data(n));
    wr32(at(n) + N_DATA, to); wr32(at(n) + N_ROOM, want);
  }
  if (bytes > old) os::fill(c, data(n) + old, 0, bytes - old);
  wr32(at(n) + N_SIZE, bytes);
  return true;
}
bool remove(ppc::Context& c, uint32_t n) {
  if (!remember(c, n)) return false;
  if (!shared(n)) os::heap_free(c, HEAP, data(n));
  if (saved(n) == NEW_NODE) os::wr64(undo(n), 0);
  os::fill(c, at(n), 0, STEP);
  return true;
}
bool move(ppc::Context& c, uint32_t n, uint32_t folder, const std::string& s) {
  if (!remember(c, n)) return false;
  wr32(at(n) + N_IN, folder); set_name(c, n, s);
  return true;
}
uint32_t room() {
  uint32_t n = 0;
  for (uint32_t b = rd32(HEAP + 0x40); b; b = rd32(b + 12)) n += rd32(b + 4);
  return n;
}
bool good_name(const std::string& s) {
  if (s.empty() || s.size() > LONGEST || s == "." || s == ".." || s.back() == '.' || s.back() == ' ') return false;
  for (const char ch : s) if ((unsigned char)ch < 32 || std::strchr("\\/:*?\"<>|", ch)) return false;
  // Names Windows keeps for devices, with any ending
  std::string stem = s.substr(0, s.find('.'));
  for (char& ch : stem) if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 32);
  if (stem == "CON" || stem == "PRN" || stem == "AUX" || stem == "NUL") return false;
  return !(stem.size() == 4 && (stem.starts_with("COM") || stem.starts_with("LPT")) && stem[3] >= '0' && stem[3] <= '9');
}

// ---- the folder on the PC ----
static const char* const MARK = "smash4-legacy-saves.txt";    // only a folder with this file in it is ever changed
static const char* const HALF = ".s4part";                    // a file not completely written yet
static fs::path path_of(const std::string& s) {
  fs::path path(std::u8string(reinterpret_cast<const char8_t*>(s.data()), s.size()));
  // Windows extended-length paths do not translate '/' in nested save names.
  path.make_preferred();
  return path;
}
static std::string text_of(const fs::path& p) { const std::u8string s = p.generic_u8string(); return std::string(reinterpret_cast<const char*>(s.data()), s.size()); }

static bool finish(ppc::Context& c, uint32_t folder, bool restore) {
  bool changed = false;
  for (uint32_t n = 1; n < NODES; ++n) {
    if (folder && rd32(undo(n)) != folder) continue;
    const uint32_t record = saved(n);
    if (!record) continue;
    changed = true;
    const uint32_t before = record == NEW_NODE ? 0 : rd32(record + N_DATA);
    if (before != data(n)) os::heap_free(c, HEAP, restore ? data(n) : before);
    if (restore) {
      if (record == NEW_NODE) os::fill(c, at(n), 0, STEP);
      else os::copy(c, at(n), record, STEP);
    }
    if (record != NEW_NODE) os::heap_free(c, HEAP, record);
    os::wr64(undo(n), 0);
  }
  return changed;
}
void flushed(ppc::Context& c, uint32_t folder) {
  finish(c, folder, false);
  wr32(FLUSHES, rd32(FLUSHES) + 1);
}
void rollback(ppc::Context& c, uint32_t folder) {
  if (finish(c, folder, true)) wr32(FLUSHES, rd32(FLUSHES) + 1);
}
bool pending() { return !folder_on_pc.empty() && rd32(FLUSHES) != stored; }

bool load(ppc::Context& c, const char* folder, std::string& problem, bool read_only) {
  detach();
  const fs::path root = path_of(folder);
  std::error_code e;
  if (read_only) {
    if (!fs::is_directory(fs::symlink_status(root, e)) || e) {
      problem = "cannot open the existing save folder"; return false;
    }
    // A new empty profile is valid for a headless control. A nonempty
    // directory must already be a complete host-managed save tree.
    if (fs::is_empty(root, e) && !e) return true;
    if (e || !fs::is_regular_file(fs::symlink_status(root / MARK, e)) || e) {
      problem = "missing save folder marker"; return false;
    }
  } else {
    fs::create_directories(root, e);
    if (e || !fs::is_directory(root, e)) { problem = "cannot make the folder for saves"; return false; }
  }
  if (!read_only && !fs::exists(root / MARK, e)) {
    if (!fs::is_empty(root, e) || e) { problem = "the folder for saves has other files in it. Choose an empty one"; return false; }
    std::ofstream(root / MARK) << "Save data of Smash 4 Legacy. The game may change or delete the files it wrote in this folder.\n";
    if (!fs::exists(root / MARK, e)) { problem = "cannot write in the folder for saves"; return false; }
  }
  std::vector<std::string> list;
  for (fs::recursive_directory_iterator i(root, e), end; !e && i != end; i.increment(e)) {
    const auto status = i->symlink_status(e);
    if (e) break;
    if (!fs::is_directory(status) && !fs::is_regular_file(status)) {
      if (read_only) { problem = "unsupported save snapshot entry"; return false; }
      continue;
    }
    const auto path = text_of(i->path().lexically_relative(root));
    if (read_only && path.ends_with(HALF)) { problem = "incomplete save snapshot"; return false; }
    list.push_back(path);
  }
  if (e) { problem = "cannot read the folder for saves"; return false; }
  std::sort(list.begin(), list.end());                        // the order decides the node numbers
  for (const std::string& s : list) {
    if (s == MARK || s.ends_with(HALF)) continue;
    const size_t cut = s.rfind('/');
    uint32_t in = ROOT;
    bool ok = true;
    for (size_t a = 0; cut != std::string::npos && ok && a < cut;) {
      const size_t b = std::min(s.find('/', a), cut);
      const int k = find(in, s.substr(a, b - a));
      ok = k >= 0 && kind((uint32_t)k) == FOLDER; in = (uint32_t)k; a = b + 1;
    }
    const std::string leaf = cut == std::string::npos ? s : s.substr(cut + 1);
    if (!ok || !good_name(leaf) || find(in, leaf) >= 0) { problem = "a file in the saves folder has a name that cannot be used: " + s; return false; }
    const bool dir = fs::is_directory(root / path_of(s), e);
    const int n = create(c, in, leaf, dir ? FOLDER : FILE_);
    if (n < 0) { problem = "too many files in the saves folder"; return false; }
    if (!dir) {
      const uint64_t bytes = fs::file_size(root / path_of(s), e);
      std::ifstream f(root / path_of(s), std::ios::binary);
      if (e || bytes > SIZE || !resize(c, (uint32_t)n, (uint32_t)bytes) || (bytes && !f.read(reinterpret_cast<char*>(ppc::span(data((uint32_t)n), (uint32_t)bytes, true)), (std::streamsize)bytes))) {
        problem = "cannot read the save file " + s; return false;
      }
    }
    on_pc[s] = dir;
  }
  finish(c, ROOT, false);                                  // the loaded files are the initial committed view
  if (read_only) detach();
  else folder_on_pc = root;
  return true;
}

static bool same_bytes(const fs::path& p, const uint8_t* bytes, uint32_t n) {
  std::error_code e;
  if (fs::file_size(p, e) != n || e) return false;
  std::vector<char> old(n);
  std::ifstream f(p, std::ios::binary);
  return (!n || f.read(old.data(), n)) && (!n || !std::memcmp(old.data(), bytes, n));
}
bool store(std::string& problem) {
  if (folder_on_pc.empty()) return true;
  const uint32_t now = rd32(FLUSHES);
  std::map<std::string, bool> wanted;
  std::error_code e;
  std::vector<std::pair<uint32_t, std::string>> todo{{ROOT, ""}};
  for (size_t i = 0; i < todo.size(); ++i) {
    const auto [in, before] = todo[i];
    for (int n = next(in, 0); n >= 0; n = next(in, (uint32_t)n + 1)) {
      const std::string s = before + name((uint32_t)n);
      const fs::path p = folder_on_pc / path_of(s);
      const bool dir = kind((uint32_t)n) == FOLDER;
      wanted[s] = dir;
      if (const auto old = on_pc.find(s); old != on_pc.end() && old->second != dir) { if (dir) fs::remove(p, e); else fs::remove_all(p, e); }
      if (dir) {
        fs::create_directory(p, e);
        if (!fs::is_directory(p, e)) { problem = "cannot make the save folder " + s; return false; }
        todo.push_back({(uint32_t)n, s + "/"});
        continue;
      }
      const uint32_t bytes = size((uint32_t)n);
      static const uint8_t none = 0;
      const uint8_t* d = bytes ? ppc::span(data((uint32_t)n), bytes, false) : &none;
      if (same_bytes(p, d, bytes)) continue;
      fs::path half = p; half += HALF;                        // the old file stays until the new one is complete
      { std::ofstream f(half, std::ios::binary | std::ios::trunc); f.write(reinterpret_cast<const char*>(d), bytes); f.close(); if (!f) { problem = "cannot write the save file " + s; return false; } }
      fs::rename(half, p, e);
      if (e) { problem = "cannot replace the save file " + s; return false; }
    }
  }
  for (auto i = on_pc.rbegin(); i != on_pc.rend(); ++i)       // files before the folder they are in
    if (!wanted.contains(i->first)) fs::remove(folder_on_pc / path_of(i->first), e);
  on_pc.swap(wanted);
  stored = now;
  return true;
}
}  // namespace disk
