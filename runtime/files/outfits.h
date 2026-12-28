// Private, read-only overlay for a single offline Legacy session.
// Mount once before the guest sees any node numbers. No pack paths are ever
// resolved against disk. The launcher validates the game's resource indices.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "extracted.h"
#include <cstring>
#include <string_view>

namespace content::outfits {
using Bytes = std::vector<uint8_t>;
using Frozen = std::map<size_t, Bytes>;
constexpr uint64_t us = 0x0005000010144f00ull;
constexpr uint64_t limit = 2ull << 30;

struct File {
  std::string name;
  std::map<std::string, size_t> children;
  Bytes data;
};

static bool component(const std::string& name) {
  return !name.empty() && name.front() != '.' && name.back() != '.' &&
    name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-()") == name.npos;
}

// Only allow outfit data and the corresponding catalogues inside /vol/content/patch.
static bool add(std::vector<File>& entries, const std::string& path, Bytes bytes) {
  size_t parent = 0, start = 0, depth = 0;
  while (true) {
    const auto end = path.find('/', start);
    const bool leaf = end == path.npos;
    const auto name = path.substr(start, end - start);
    const auto key = extracted::key(name);
    if (!component(name) || ++depth > 32) return false;
    if (depth == 1 && (key != "patch" || leaf)) return false;
    if (depth == 2) {
      if (leaf) {
        if (key != "resource" && key != "resource(us_en)" && key != "resource(us_fr)" &&
            key != "resource(us_sp)" && key != "patchlist") return false;
        if (key != "patchlist" && (bytes.size() < 128 || bytes[0] != 'R' || bytes[1] != 'F')) return false;
      } else if (key != "data" && key != "data(us_en)" && key != "data(us_fr)" && key != "data(us_sp)") {
        return false;
      }
    }
    const auto [it, fresh] = entries[parent].children.emplace(key, entries.size());
    parent = it->second;
    if (fresh) {
      if (entries.size() >= 1000000) return false;
      entries.push_back({name, {}, {}});
    } else if (leaf || !entries[parent].data.empty() || entries[parent].name != name) {
      return false;
    }
    if (leaf) {
      entries[parent].data = std::move(bytes);
      return true;
    }
    start = end + 1;
  }
}

// A version-two pack replaces complete containers. The launcher has already
// verified the manifest and the update it was made for. Restrict this
// additional format to installed extracted titles and its known namespaces.
struct Packages {
  std::set<std::string> listed, required, common;
  std::map<std::string, unsigned> models;
  bool pictures = false;

  bool record(const std::string& path, const Bytes& data) {
    if (path == "patch/patchlist") {
      if (data.size() < 128 || data.size() % 128 || data[2] != 'P' || data[3] != 'L') return false;
      const uint32_t count = data[4] | uint32_t(data[5]) << 8 | uint32_t(data[6]) << 16 | uint32_t(data[7]) << 24;
      if (count != data.size()/128 - 1 || count > 1000000) return false;
      for (size_t i = 128; i < data.size(); i += 128) {
        const auto* name = reinterpret_cast<const char*>(data.data()+i);
        const auto* end = static_cast<const char*>(std::memchr(name, 0, 128));
        if (!end || end == name) return false;
        listed.insert("patch/" + extracted::key(std::string(name, end)));
      }
      return true;
    }
    if (path.starts_with("patch/resource")) return true; // add() checks suffix and RF tag.
    std::vector<std::string> part;
    for (size_t at = 0;;) {
      const auto slash = path.find('/', at);
      part.push_back(path.substr(at, slash-at));
      if (part.size() > 10) return false;
      if (slash == path.npos) break;
      at = slash+1;
    }
    if (part.size() < 4 || part.back() != "packed") return false;
    required.insert(path);
    if (part[2] == "param") return part.size() == 4;
    if (part[2] == "ui" && part[3] == "replace") {
      // The append portrait bundle itself is only localized in French and Spanish.
      if (part.size()==7 && part[4]=="append" && part[5]=="chr" &&
          (part[1]=="data" || part[1]=="data(us_fr)" || part[1]=="data(us_sp)")) {
        common.insert("patch/data/ui/replace/append/chr/packed");
        pictures = true;
        return true;
      }
      const size_t k = part.size() == 8 && part[4] == "append" ? 5 : 4;
      if (part.size() != k+3 || part[k] != "chr") return false;
      const auto& category = part[k+1];
      if (category.size() < 6 || category.find_last_not_of("0123456789") != category.size()-3) return false;
      const auto prefix = category.substr(0,category.size()-2);
      if (prefix != "chr_" && prefix != "chrn_" && prefix != "stock_") return false;
      pictures = true;
      return true;
    }
    // R.O.B.'s gyro packages have regional siblings alongside the common models.
    if (part.size()==7 && (part[1]=="data(us_en)" || part[1]=="data(us_fr)" || part[1]=="data(us_sp)") &&
        part[2]=="fighter" && part[3]=="robot" && part[4]=="model" &&
        (part[5]=="gyro" || part[5]=="gyroholder")) {
      common.insert("patch/data/fighter/robot/model/"+part[5]+"/packed");
      return true;
    }
    if (part[1] != "data" || (part.size()!=7 && part.size()!=8) ||
        part[2] != "fighter" || part[4] != "model") return false;
    if (part.size()==7) {
      models.try_emplace(part[3]+"/body", 0);
      return part[5] != "body";
    }
    if (part[5] != "body" && part[6] != "c08" && part[6] != "c09") return false;
    if (part[6] == "c08" || part[6] == "c09")
      models[part[3]+"/"+part[5]] |= part[6] == "c08" ? 1u : 2u;
    else if (part[5]=="body" && (part[6]=="l08" || part[6]=="l09"))
      models[part[3]+"/body"] |= part[6]=="l08" ? 4u : 8u;
    else return false;
    return true;
  }

  bool complete() const {
    if (!pictures || models.empty()) return false;
    for (const auto& [key,mask] : models) {
      // Cloud's odd-numbered source outfit alone carries a low-detail model.
      if (mask != 3 && mask != 15 && !(key == "cloud/body" && mask == 11)) return false;
      if (!models.count(key.substr(0,key.find('/'))+"/body")) return false;
    }
    for (const auto& path : common) if (!required.count(path)) return false;
    for (const auto& path : required) if (!listed.count(path)) return false;
    return true;
  }
};

static bool decode(const std::filesystem::path& path, std::vector<File>& entries, bool extracted_title) {
  std::error_code error;
  if (!extracted::plain(path, false)) return false;
  uint64_t remaining = std::filesystem::file_size(path, error);
  if (error || remaining < 12 || remaining > limit) return false;
  std::ifstream input(path, std::ios::binary);
  auto take = [&](void* p, size_t n) {
    if (n > remaining || !input.read(static_cast<char*>(p), (std::streamsize)n)) return false;
    remaining -= n;
    return true;
  };
  auto be = [](const uint8_t* p) {
    return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
  };
  uint8_t header[12];
  if (!take(header, 12)) return false;
  const bool packed = !std::memcmp(header, "S4OUTF2\n", 8);
  if (packed ? !extracted_title : std::memcmp(header, "S4OUTF1\n", 8) != 0) return false;
  Packages packages;
  const uint32_t count = be(header + 8);
  if (count == 0 || count > 65535) return false;
  entries.push_back({"content", {}, {}});
  std::string last;
  std::set<std::string> paths;
  std::map<std::string, unsigned> fighters;
  for (uint32_t i = 0; i < count; ++i) {
    if (!take(header, 6)) return false;
    const size_t n = size_t(header[0]) * 256 + header[1], size = be(header + 2);
    if (!n || n > 512 || !size || uint64_t(size) + n > remaining) return false;
    std::string name(n, '\0');
    if (!take(name.data(), n)) return false;
    const auto key = extracted::key(name);
    if (key <= last) return false;
    last = key;
    Bytes data(size);
    if (!take(data.data(), size) || (packed && !packages.record(key,data)) ||
        !add(entries, name, std::move(data))) return false;
    paths.insert(key);
    if (packed) continue;
    constexpr std::string_view prefix = "patch/data/fighter/";
    if (key.starts_with(prefix)) {
      const auto slash = key.find('/', prefix.size());
      if (slash == key.npos) return false;
      const auto part = key.substr(slash);
      constexpr const char* bodies[] = {"/model/body/c08/model.nud", "/model/body/c08/model.nut",
                                       "/model/body/c09/model.nud", "/model/body/c09/model.nut"};
      for (unsigned j = 0; j < 4; ++j)
        if (part == bodies[j]) fighters[key.substr(prefix.size(), slash-prefix.size())] |= 1u << j;
    }
  }
  if (remaining || input.peek() != EOF || input.bad()) return false;
  if (packed ? !packages.complete() : fighters.empty()) return false;
  for (const auto& pair : fighters) if (pair.second != 15) return false;
  for (const char* suffix : {"", "(us_en)", "(us_fr)", "(us_sp)"}) {
    const std::string table = std::string("patch/data") + suffix +
      (packed ? "/param/packed" : "/param/ui/ui_character_db.bin");
    if (!paths.count(table) || !paths.count(std::string("patch/resource") + suffix)) return false;
  }
  return true;
}

// Rebuild contiguous sibling ranges breadth-first. Preserve archive offsets and
// loose source paths unchanged for all non-overridden files.
static bool merge(const char* pack, std::vector<Node>& base, extracted::Paths& loose, Frozen& frozen) {
  std::vector<File> layer;
  if (!decode(std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(pack))), layer, !loose.empty())) return false;
  struct Sources { size_t old = SIZE_MAX, extra = SIZE_MAX; };
  std::vector<Sources> pending{{0, SIZE_MAX}};
  std::vector<Node> merged{base[0]};
  extracted::Paths files;
  if (!loose.empty()) files.emplace_back();
  for (size_t i = 0; i < merged.size(); ++i) {
    if (!merged[i].dir) continue;
    const auto [old, extra] = pending[i];
    std::map<std::string, Sources> children;
    if (old != SIZE_MAX) {
      const auto& dir = base[old];
      for (size_t k = dir.first; k < size_t(dir.first) + dir.count; ++k)
        children[extracted::key(base[k].name)].old = k;
    }
    if (!i) {
      const auto it = children.find("content");
      if (it == children.end() || !base[it->second.old].dir) return false;
      it->second.extra = 0;
    } else if (extra != SIZE_MAX) {
      if (!extra) {
        const auto it = children.find("patch");
        if (it == children.end() || it->second.old == SIZE_MAX || !base[it->second.old].dir) return false;
      }
      for (const auto& [key, id] : layer[extra].children) children[key].extra = id;
    }
    if (merged.size() + children.size() > 1000000) return false;
    merged[i].first = (uint32_t)merged.size();
    merged[i].count = (uint32_t)children.size();
    for (const auto& [key, src] : children) {
      const Node* lower = src.old == SIZE_MAX ? nullptr : &base[src.old];
      File* upper = src.extra == SIZE_MAX ? nullptr : &layer[src.extra];
      if (lower && upper && lower->dir != upper->data.empty()) return false;
      const size_t id = merged.size();
      if (upper && !upper->data.empty()) {
        merged.push_back({lower ? lower->name : upper->name, false, 0, 0, 0, upper->data.size()});
        frozen.emplace(id, std::move(upper->data));
      } else if (lower) {
        merged.push_back(*lower);
      } else {
        merged.push_back({upper->name, true, 0, 0, 0, 0});
      }
      if (!loose.empty()) files.push_back(lower ? loose[src.old] : std::filesystem::path{});
      pending.push_back(src);
    }
  }
  base.swap(merged);
  loose.swap(files);
  return true;
}
}  // namespace content::outfits
