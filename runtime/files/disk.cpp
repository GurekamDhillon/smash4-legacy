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
// Node: kind, folder it is in, size, room, data, then its name
constexpr uint32_t FLUSHES = BASE, TABLE = BASE + 0x1000, STEP = 0x120, HEAP = BASE + 0x100000;
constexpr uint32_t N_IN = 4, N_SIZE = 8, N_ROOM = 12, N_DATA = 16, N_NAME = 0x20, LONGEST = 0xFF;
static uint32_t at(uint32_t n) { return TABLE + n * STEP; }

void format(ppc::Context& c) {
  wr32(FLUSHES, 0);
  os::fill(c, TABLE, 0, NODES * STEP);
  if (!os::heap_create(c, HEAP, BASE + SIZE - HEAP, 0)) os::stop(c, "no room for the save data");
  wr32(at(ROOT), FOLDER); wr32(at(ROOT) + N_IN, ~0u);
}
uint32_t kind(uint32_t n) { return rd32(at(n)); }
uint32_t size(uint32_t n) { return rd32(at(n) + N_SIZE); }
uint32_t data(uint32_t n) { return rd32(at(n) + N_DATA); }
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
    if (kind(n)) continue;
    os::fill(c, at(n), 0, STEP);
    wr32(at(n), k); wr32(at(n) + N_IN, folder); set_name(c, n, s);
    return (int)n;
  }
  return -1;
}
bool resize(ppc::Context& c, uint32_t n, uint32_t bytes) {
  const uint32_t old = size(n), room = rd32(at(n) + N_ROOM);
  if (bytes > room) {
    if (bytes > SIZE) return false;
    uint32_t want = std::max(bytes, std::min(room * 2, room + 0x100000));   // room to grow, if there is any
    uint32_t to = os::heap_alloc(c, HEAP, want, 64);
    if (!to) to = os::heap_alloc(c, HEAP, want = bytes, 64);
    if (!to) return false;
    os::copy(c, to, data(n), old);
    os::heap_free(c, HEAP, data(n));
    wr32(at(n) + N_DATA, to); wr32(at(n) + N_ROOM, want);
  }
  if (bytes > old) os::fill(c, data(n) + old, 0, bytes - old);
  wr32(at(n) + N_SIZE, bytes);
  return true;
}
void remove(ppc::Context& c, uint32_t n) { os::heap_free(c, HEAP, data(n)); os::fill(c, at(n), 0, STEP); }
void move(ppc::Context& c, uint32_t n, uint32_t folder, const std::string& s) { wr32(at(n) + N_IN, folder); set_name(c, n, s); }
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
static fs::path folder_on_pc;
static uint32_t stored;
static std::map<std::string, bool> on_pc;                     // what we put there or found there; true for folders
static fs::path path_of(const std::string& s) {
  fs::path path(std::u8string(reinterpret_cast<const char8_t*>(s.data()), s.size()));
  // Windows extended-length paths do not translate '/' in nested save names.
  path.make_preferred();
  return path;
}
static std::string text_of(const fs::path& p) { const std::u8string s = p.generic_u8string(); return std::string(reinterpret_cast<const char*>(s.data()), s.size()); }

void flushed() { wr32(FLUSHES, rd32(FLUSHES) + 1); }
bool pending() { return !folder_on_pc.empty() && rd32(FLUSHES) != stored; }

bool load(ppc::Context& c, const char* folder, std::string& problem) {
  folder_on_pc.clear(); on_pc.clear(); stored = 0;
  const fs::path root = path_of(folder);
  std::error_code e;
  fs::create_directories(root, e);
  if (!fs::is_directory(root, e)) { problem = "cannot make the folder for saves"; return false; }
  if (!fs::exists(root / MARK, e)) {
    if (!fs::is_empty(root, e) || e) { problem = "the folder for saves has other files in it. Choose an empty one"; return false; }
    std::ofstream(root / MARK) << "Save data of Smash 4 Legacy. The game may change or delete the files it wrote in this folder.\n";
    if (!fs::exists(root / MARK, e)) { problem = "cannot write in the folder for saves"; return false; }
  }
  std::vector<std::string> list;
  for (fs::recursive_directory_iterator i(root, e), end; !e && i != end; i.increment(e))
    if (!i->is_symlink() && (i->is_directory() || i->is_regular_file())) list.push_back(text_of(i->path().lexically_relative(root)));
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
  folder_on_pc = root;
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
