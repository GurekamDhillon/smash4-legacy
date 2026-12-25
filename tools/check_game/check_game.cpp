// Reads cross_f.rpx straight from the .wua and writes a report for Tasks 5 and 6: does every instruction
// decode, where the functions are, and which of the console's system functions the game asks for.
//
// It only reads the game. It uses no network and writes one text file with counts, addresses and the names
// of system functions: no game code or data. Same rules as recomp/functions.py; test.py compares the two.
// SPDX-License-Identifier: GPL-3.0-or-later
#define _FILE_OFFSET_BITS 64
#include "table.h"
#include "zlib.h"
#include "zstd.h"
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commdlg.h>
#include <shlobj.h>
#define SEEK _fseeki64
#define TELL _ftelli64
#else
#define SEEK fseeko
#define TELL ftello
#endif
using u8 = uint8_t; using u32 = uint32_t; using u64 = uint64_t; using Bytes = std::vector<u8>;
static const char* TARGET = "a4cc56d89726c480637c20bea992a9afe8ee9ad9";
struct Problem : std::runtime_error { using std::runtime_error::runtime_error; };

static u32 b16(const u8* p) { return (u32)p[0] << 8 | p[1]; }
static u32 b32(const u8* p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
static u64 b64(const u8* p) { return (u64)b32(p) << 32 | b32(p + 4); }

// ---- the .wua (ZArchive: 64 KB blocks packed with zstd) ----
struct Wua {
  FILE* f; u64 size, data; Bytes names, tree, blocks;
  explicit Wua(FILE* file) : f(file) {
    SEEK(f, 0, SEEK_END); size = (u64)TELL(f);
    if (size < 144) throw Problem("el archivo es demasiado chico");
    const Bytes t = read(size - 144, 144);
    if (b32(&t[140]) != 0x169f52d6 || b32(&t[136]) != 0x61bf3a01 || b64(&t[128]) != size) throw Problem("no es un .wua valido o esta incompleto");
    data = b64(&t[0]);
    blocks = read(b64(&t[16]), b64(&t[24])); names = read(b64(&t[32]), b64(&t[40])); tree = read(b64(&t[48]), b64(&t[56]));
  }
  Bytes read(u64 at, u64 n) {
    if (at > size || n > size - at || n > 1u << 30) throw Problem("el archivo esta cortado o danado");
    Bytes b(n);
    if (n && (SEEK(f, (long long)at, SEEK_SET) || fread(b.data(), 1, n, f) != n)) throw Problem("no se pudo leer el archivo");
    return b;
  }
  const u8* node(u64 i) { if (i >= tree.size() / 16) throw Problem("indice danado"); return &tree[i * 16]; }
  std::string name(const u8* n) {
    u64 o = b32(n) & 0x7fffffff;
    if (o == 0x7fffffff) return "";
    if (o + 2 > names.size()) throw Problem("nombre danado");
    u64 l = names[o] & 0x7f;
    if (names[o] & 0x80) { l |= (u64)names[o + 1] << 7; o += 2; } else o++;
    if (o + l > names.size()) throw Problem("nombre danado");
    return std::string((const char*)&names[o], l);
  }
  const u8* child(const u8* d, const std::string& want, bool prefix) {
    const u8* found = nullptr; int count = 0;
    if (b32(d) >> 31) throw Problem("se esperaba una carpeta");
    for (u32 i = 0; i < b32(d + 8); ++i) {
      const u8* k = node((u64)b32(d + 4) + i);
      std::string s = name(k);
      for (char& c : s) c = (char)tolower((u8)c);
      if (prefix ? s.compare(0, want.size(), want) == 0 : s == want) { found = k; ++count; }
    }
    if (count != 1) throw Problem("buscaba " + want + " y hay " + std::to_string(count));
    return found;
  }
  Bytes extract(const u8* n) {
    const u32 h = b32(n + 12);
    const u64 off = b32(n + 4) | (u64)(h & 0xffff) << 32, sz = b32(n + 8) | (u64)(h >> 16) << 32;
    if (sz > 1u << 30) throw Problem("tamano invalido");
    Bytes out(sz); std::vector<u8> block(65536);
    for (u64 b = off / 65536; b * 65536 < off + sz; ++b) {
      const u64 r = b / 16 * 40;
      if (r + 40 > blocks.size()) throw Problem("tabla danada");
      u64 at = b64(&blocks[r]);
      for (u32 i = 0; i < b % 16; ++i) at += b16(&blocks[r + 8 + i * 2]) + 1;
      const u32 l = b16(&blocks[r + 8 + b % 16 * 2]) + 1;
      const Bytes p = read(data + at, l);
      if (l == 65536) memcpy(block.data(), p.data(), l);
      else { const size_t z = ZSTD_decompress(block.data(), 65536, p.data(), l); if (ZSTD_isError(z) || z != 65536) throw Problem("bloque danado"); }
      const u64 s = b * 65536, a = off > s ? off - s : 0, e = std::min<u64>(65536, off + sz - s);
      memcpy(&out[s + a - off], &block[a], e - a);
    }
    return out;
  }
};

static std::string sha1(const Bytes& d) {
  u32 h[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
  auto rol = [](u32 x, int n) { return x << n | x >> (32 - n); };
  const u64 n = d.size(), total = (n + 8) / 64 * 64 + 64;
  for (u64 o = 0; o < total; o += 64) {
    u8 b[64]; u32 w[80];
    for (u64 i = 0; i < 64; ++i) { const u64 k = o + i; b[i] = k < n ? d[k] : k == n ? 0x80 : k >= total - 8 ? (u8)((n * 8) >> (8 * (total - 1 - k))) : 0; }
    for (int i = 0; i < 16; ++i) w[i] = b32(b + i * 4);
    for (int i = 16; i < 80; ++i) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    u32 a = h[0], B = h[1], c = h[2], e = h[3], f = h[4];
    for (int i = 0; i < 80; ++i) {
      const u32 t = rol(a, 5) + f + w[i] + (i < 20 ? ((B & c) | (~B & e)) + 0x5A827999 : i < 40 ? (B ^ c ^ e) + 0x6ED9EBA1 : i < 60 ? ((B & c) | (B & e) | (c & e)) + 0x8F1BBCDC : (B ^ c ^ e) + 0xCA62C1D6);
      f = e; e = c; c = rol(B, 30); B = a; a = t;
    }
    h[0] += a; h[1] += B; h[2] += c; h[3] += e; h[4] += f;
  }
  char s[41];
  snprintf(s, sizeof s, "%08x%08x%08x%08x%08x", h[0], h[1], h[2], h[3], h[4]);
  return s;
}

// ---- the RPX, as recomp/rpx.py ----
struct Section { std::string name; u32 type, flags, addr, size, link, info; Bytes data; bool code() const { return (flags & 4) && type == 1 && size; } bool has(u32 a) const { return a - addr < size && a >= addr; } };
struct Import { std::string module, name; bool data; u32 stub; u32 calls = 0, taken = 0; };
struct Rpx {
  u32 entry; std::string hash; std::vector<Section> sec; std::vector<Section*> code;
  std::map<u32, u32> functions; std::vector<Import> imports; std::unordered_map<u32, int> import_at;
  std::unordered_map<u32, u32> rel24; std::vector<std::pair<u32, u32>> refs; std::map<int, u64> kinds;
  std::unordered_map<u32, int> low_only; u64 symbols = 0, named = 0; std::vector<std::pair<std::string, u32>> exports;

  explicit Rpx(const Bytes& raw) : hash(sha1(raw)) {
    if (raw.size() < 52 || memcmp(&raw[0], "\x7f" "ELF\x01\x02", 6) || b16(&raw[18]) != 20) throw Problem("cross_f.rpx no es un RPX");
    entry = b32(&raw[24]);
    const u64 table = b32(&raw[32]); const u32 count = b16(&raw[48]), names = b16(&raw[50]);
    if (b16(&raw[46]) != 40 || table + count * 40ull > raw.size() || names >= count) throw Problem("cabecera danada");
    std::vector<u32> off(count);
    sec.resize(count);
    for (u32 i = 0; i < count; ++i) {
      const u8* h = &raw[table + i * 40]; Section& s = sec[i];
      off[i] = b32(h); s.type = b32(h + 4); s.flags = b32(h + 8); s.addr = b32(h + 12); s.size = b32(h + 20); s.link = b32(h + 24); s.info = b32(h + 28);
      const u64 at = b32(h + 16);
      if (s.type == 0 || s.type == 8) continue;
      if (at + s.size > raw.size()) throw Problem("seccion danada");
      if (s.flags & 0x08000000) {
        if (s.size < 4) throw Problem("seccion danada");
        uLongf z = b32(&raw[at]);
        s.data.resize(z);
        if (uncompress(s.data.data(), &z, &raw[at + 4], s.size - 4) != Z_OK || z != s.data.size()) throw Problem("seccion comprimida danada");
      } else s.data.assign(raw.begin() + (long long)at, raw.begin() + (long long)(at + s.size));
      s.size = (u32)s.data.size();
    }
    for (u32 i = 0; i < count; ++i) sec[i].name = text(sec[names], off[i]);
    for (Section& s : sec) if (s.code()) code.push_back(&s);
    std::sort(code.begin(), code.end(), [](auto* a, auto* b) { return a->addr < b->addr; });
    read_symbols(); read_relocations(); read_exports();
  }
  static std::string text(const Section& t, u32 o) {
    if (o >= t.data.size()) throw Problem("texto danado");
    const u8* a = &t.data[o]; const void* z = memchr(a, 0, t.data.size() - o);
    if (!z) throw Problem("texto danado");
    return std::string((const char*)a, (const char*)z);
  }
  Section* at(u32 a) { for (Section* s : code) if (s->has(a)) return s; return nullptr; }
  u32 word(u32 a) { Section* s = at(a); return b32(&s->data[a - s->addr]); }

  std::vector<u32> values; int symtab = -1;
  void read_symbols() {
    for (size_t i = 0; i < sec.size(); ++i) if (sec[i].type == 2) { if (symtab >= 0) throw Problem("dos tablas de simbolos"); symtab = (int)i; }
    if (symtab < 0) return;
    const Section& t = sec[symtab]; const Section& names = sec.at(t.link);
    symbols = t.data.size() / 16;
    std::unordered_map<u32, u32> slots; u32 vars = 0;
    for (u64 i = 0; i < symbols; ++i) {
      const u8* e = &t.data[i * 16]; const u32 value = b32(e + 4), size = b32(e + 8), kind = e[12] & 15, x = b16(e + 14);
      if (!x || x >= sec.size()) continue;
      const Section& s = sec[x];
      if (s.type == 0x80000002) {
        if (b32(e) && kind != 3 && !slots.count(value)) {
          Import m; m.module = s.name.substr(s.name.find('_') + 1); m.name = text(names, b32(e)); m.data = s.name.compare(0, 9, ".dimport_") == 0;
          if (m.module.size() > 4 && m.module.compare(m.module.size() - 4, 4, ".rpl") == 0) m.module.resize(m.module.size() - 4);
          m.stub = m.data ? 0x01000000 + vars++ * 0x1000 : value;
          slots[value] = m.stub; import_at[m.stub] = (int)imports.size(); imports.push_back(m);
        }
      } else if (kind == 2 && s.code() && s.has(value) && size) { u32& f = functions[value]; f = std::max(f, size); named += b32(e) != 0; }
    }
    values.resize(symbols);
    for (u64 i = 0; i < symbols; ++i) {
      const u8* e = &t.data[i * 16]; const u32 x = b16(e + 14); values[i] = b32(e + 4);
      if (x && x < sec.size() && sec[x].type == 0x80000002) { auto k = slots.find(values[i]); if (k != slots.end()) values[i] = k->second; }
    }
  }
  void read_relocations() {
    for (Section& r : sec) {
      if (r.type != 4) continue;
      if ((int)r.link != symtab || r.info >= sec.size() || r.data.size() % 12) throw Problem("tabla de reubicacion danada");
      Section& t = sec[r.info];
      if (!(t.flags & 2)) continue;
      for (size_t o = 0; o < r.data.size(); o += 12) {
        const u32 site = b32(&r.data[o]), info = b32(&r.data[o + 4]), kind = info & 255;
        if (!kind) continue;
        ++kinds[(int)kind];
        const u32 v = values.at(info >> 8) + b32(&r.data[o + 8]), p = site - t.addr, width = kind == 1 || kind == 10 || kind == 11 ? 4 : 2;
        if (site < t.addr || (u64)p + width > t.data.size()) throw Problem("reubicacion fuera de su seccion");
        u8* d = &t.data[p];
        auto put = [&](u32 x, u32 n) { for (u32 i = 0; i < n; ++i) d[i] = (u8)(x >> (8 * (n - 1 - i))); };
        switch (kind) {
          case 1: put(v, 4); break;
          case 4: put(v & 0xFFFF, 2); break;
          case 5: put(v >> 16, 2); break;
          case 6: put((v + 0x8000) >> 16, 2); break;
          case 10: case 11: {
            rel24[site] = v;
            const long long away = (long long)v - site, limit = kind == 10 ? 0x2000000 : 0x8000; const u32 mask = kind == 10 ? 0x03FFFFFC : 0xFFFC;
            if (away >= -limit && away < limit) put((b32(d) & ~mask) | ((u32)away & mask), 4);
            break; }
          default: throw Problem("tipo de reubicacion no previsto: " + std::to_string(kind));
        }
        if (kind == 10 || kind == 11) continue;
        auto m = import_at.find(v);
        if (m != import_at.end() && kind != 4) ++imports[m->second].taken;
        if (kind == 4 && at(v)) ++low_only[v]; else if (at(v)) low_only[v] -= 1000000;
        if (at(v)) refs.push_back({site & ~3u, v});
      }
    }
  }
  void read_exports() {
    for (const Section& s : sec) {
      if (s.type != 0x80000001 || s.data.size() < 8) continue;
      const u32 n = b32(&s.data[0]);
      for (u32 i = 0; i < n && 16 + i * 8ull <= s.data.size(); ++i) {
        const u32 o = b32(&s.data[12 + i * 8]) & 0x7FFFFFFF;
        if (o < s.data.size()) exports.push_back({text(s, o), b32(&s.data[8 + i * 8])});
      }
    }
  }
};

// ---- instructions and functions, as recomp/gekko.py and recomp/functions.py ----
static int decode(u32 w) {
  const u32 x10 = w >> 1 & 1023, x5 = w >> 1 & 31;
  switch (w >> 26) {
    case 19: return t_19[x10];
    case 31: return t_31[x10];
    case 59: return t_59[x5];
    case 63: return t_63s[x5] ? t_63s[x5] : t_63[x10];
    case 4: return t_4q[w >> 1 & 63] ? t_4q[w >> 1 & 63] : t_4s[x5] ? t_4s[x5] : t_4[x10];
    default: return t_main[w >> 26];
  }
}
static u32 branch(u32 a, u32 w) {
  int32_t d = w >> 26 == 18 ? (int32_t)((w & 0x03FFFFFC) << 6) >> 6 : (int32_t)(int16_t)(w & 0xFFFC);
  return w & 2 ? (u32)d : a + (u32)d;
}
struct Program {
  Rpx& r; std::vector<u32> start, end; std::vector<bool> guessed; std::vector<u32> bad_symbols, no_table;
  std::map<u32, std::set<u32>> entries, switches; std::set<u32> stray; u32 absent = 0;
  int index(u32 a) const { const auto i = std::upper_bound(start.begin(), start.end(), a) - start.begin() - 1; return i >= 0 && a < end[(size_t)i] ? (int)i : -1; }
  u32 target(u32 a, u32 w) { const auto i = r.rel24.find(a); return i != r.rel24.end() ? i->second : branch(a, w); }

  explicit Program(Rpx& rpx) : r(rpx) {
    std::set<u32> starts{r.entry};
    for (const auto& e : r.exports) for (Section* s : r.code) if (e.second - s->addr < s->size) starts.insert(e.second);
    for (Section* s : r.code) for (u32 o = 0; o + 4 <= s->size; o += 4) {
      const u32 w = b32(&s->data[o]), a = s->addr + o;
      if ((w & 0xFC000001) == 0x48000001) { const u32 t = target(a, w); if (t != a + 4) starts.insert(t); }
    }
    for (auto [site, t] : r.refs) if (!r.at(site)) starts.insert(t);
    std::erase_if(starts, [&](u32 a) { return a & 3 || !r.at(a); });
    split(starts);
    const size_t before = starts.size();
    std::vector<u32> extra;
    for (auto [site, t] : r.refs) {
      const int i = index(t);
      if (i < 0 || !guessed[i] || start[i] == t) continue;
      const u32 w = r.word(t);
      if (!(index(site) == i && w >> 26 == 18 && !(w & 1))) extra.push_back(t);
    }
    starts.insert(extra.begin(), extra.end());
    (void)before;
    if (!extra.empty()) split(starts);
    link();
  }
  void split(const std::set<u32>& starts) {
    start.clear(); end.clear(); guessed.clear(); bad_symbols.clear();
    const std::vector<u32> ordered(starts.begin(), starts.end());
    auto add = [&](u32 a, u32 b, bool g) { start.push_back(a); end.push_back(b); guessed.push_back(g); };
    auto fill = [&](u32 lo, u32 hi) {
      size_t i = (size_t)(std::upper_bound(ordered.begin(), ordered.end(), lo) - ordered.begin());
      while (lo < hi) {
        const u32 next = i < ordered.size() && ordered[i] < hi ? ordered[i] : hi; ++i;
        u32 a = lo, b = next;
        while (a < b && !decode(r.word(a))) a += 4;
        while (b > a && !decode(r.word(b - 4))) b -= 4;
        if (a < b) add(a, b, true);
        lo = next;
      }
    };
    auto known = r.functions.begin();
    for (Section* s : r.code) {
      u32 at = s->addr; const u32 stop = s->addr + (s->size & ~3u);
      for (; known != r.functions.end() && known->first < stop; ++known) {
        const auto [a, size] = *known;
        if (!end.empty() && start.back() <= a && (u64)a + size <= end.back() && !(a & 3)) continue;
        if (a < at || a & 3 || size & 3 || (u64)a + size > stop) { bad_symbols.push_back(a); continue; }
        fill(at, a); add(a, a + size, false); at = a + size;
      }
      fill(at, stop);
    }
  }
  void enter(u32 t) {
    if (!t) { ++absent; return; }                 // an optional function the game was built without
    if (std::binary_search(start.begin(), start.end(), t) || r.import_at.count(t)) return;
    const int i = index(t);
    if (i < 0 || t & 3) stray.insert(t); else entries[(u32)i].insert(t);
  }
  void link() {
    std::vector<std::pair<u32, u32>> jumps; std::set<u32> jumping;
    for (u32 i = 0; i < start.size(); ++i) {
      const Section* s = r.at(start[i]);
      for (u32 a = start[i]; a < end[i]; a += 4) {
        const u32 w = b32(&s->data[a - s->addr]), op = w >> 26;
        if (op == 18 || op == 16) {
          const u32 t = target(a, w);
          auto m = r.import_at.find(t);
          if (m != r.import_at.end()) ++r.imports[m->second].calls;
          if (w & 1) { if (t != a + 4) enter(t); } else if (t < start[i] || t >= end[i]) enter(t);
        } else if ((w & 0xFC0007FF) == 0x4C000420) { jumps.push_back({i, a}); jumping.insert(i); }
      }
    }
    for (auto [site, t] : r.refs) {
      const int i = index(t);
      if (i < 0) { stray.insert(t); continue; }
      if (t == start[i]) continue;
      if (jumping.count((u32)i))
        for (u32 a = t; a < end[i]; a += 4) { switches[(u32)i].insert(a); const u32 w = r.word(a); if (w >> 26 != 18 || w & 1) break; }
      if (index(site) != i) enter(t);
    }
    for (auto [i, a] : jumps) if (!switches.count(i)) no_table.push_back(a);
  }
};

// ---- the report ----
static void list(FILE* o, const char* name, const std::vector<u32>& v) {
  fprintf(o, "%-34s %zu", name, v.size());
  for (size_t i = 0; i < v.size() && i < 24; ++i) fprintf(o, " %08X", v[i]);
  fprintf(o, "%s\n", v.size() > 24 ? " ..." : "");
}
static bool report(Rpx& r, FILE* o, bool dump) {
  Program p(r);
  u64 words = 0, guessed = 0, inner = 0, float_records = 0, list_hash = 1469598103934665603ull;
  std::vector<u32> bad, sp_saves, sp_loads, fcr_reads; std::vector<u64> ops(256); std::map<u32, u64> spr_r, spr_w; u64 blrl = 0, cond_blr = 0;
  std::vector<std::pair<u32, u32>> biggest;
  auto mix = [&](u32 x) { list_hash = (list_hash ^ x) * 1099511628211ull; };
  for (u32 i = 0; i < p.start.size(); ++i) {
    const u32 lo = p.start[i], hi = p.end[i]; const Section* s = r.at(lo);
    words += (hi - lo) / 4; guessed += p.guessed[i]; mix(lo); mix(hi); biggest.push_back({(hi - lo) / 4, lo});
    for (u32 a = lo; a < hi; a += 4) {
      const u32 w = b32(&s->data[a - s->addr]), op = w >> 26; const int d = decode(w);
      ++ops[(size_t)d];
      if (!d) { bad.push_back(a); continue; }
      const char* name = op_names[d];
      if ((op == 59 || op == 63 || op == 4) && w & 1 && strncmp(name, "psq", 3) && strcmp(name, "dcbz_l")) ++float_records;
      if (!strcmp(name, "mcrfs") || !strcmp(name, "mffs")) fcr_reads.push_back(a);
      if (!strcmp(name, "mfspr")) ++spr_r[(w >> 16 & 31) | (w >> 11 & 31) << 5];
      if (!strcmp(name, "mtspr")) ++spr_w[(w >> 16 & 31) | (w >> 11 & 31) << 5];
      if (!strcmp(name, "bclr")) { blrl += w & 1; cond_blr += (w >> 21 & 0x14) != 0x14; }
      if (op == 36 && (w >> 21 & 31) == 1 && (w >> 16 & 31) != 1) sp_saves.push_back(a);   // r1 kept somewhere else:
      if (op == 32 && (w >> 21 & 31) == 1 && (w >> 16 & 31) != 1) sp_loads.push_back(a);   // setjmp and longjmp look like this
    }
  }
  for (auto& [i, s] : p.entries) { inner += s.size(); for (u32 a : s) mix(a); }
  for (auto& [i, s] : p.switches) for (u32 a : s) mix(a);
  // ---- what the first report on the real game left open ----
  std::string more;
  auto say = [&](const char* f, auto... a) { char b[512]; snprintf(b, sizeof b, f, a...); more += b; };
  auto text_word = [&](u32 a) { return r.word(a); };
  more += "\nDETAILS\nundecodable, by kind (main number / second number):";
  for (u32 a : bad) { const u32 w = text_word(a); if (w) say(" %08X:%u/%u", a, w >> 26, w >> 1 & 1023); else say(" %08X:zero", a); }
  // Computed jumps without a table: where does the address come from?
  std::map<std::string, u32> how; std::vector<u32> look;
  for (u32 at : p.no_table) {
    const u32 lo = p.start[(size_t)p.index(at)]; int reg = -1; std::string kind = "ctr set elsewhere"; u32 a = at;
    while (a > lo && at - a < 200) {
      a -= 4; const u32 w = text_word(a), op = w >> 26, d = w >> 21 & 31, x = w >> 1 & 1023;
      if (reg < 0) { if (op == 31 && x == 467 && ((w >> 16 & 31) | (w >> 11 & 31) << 5) == 9) { reg = (int)d; kind = "argument"; } continue; }
      if (op == 32 && (int)d == reg) { kind = "loaded pointer"; break; }
      if (op == 31 && x == 23 && (int)d == reg) { kind = "loaded with an index"; look.push_back(at); break; }
      if ((op == 14 || op == 15) && (int)d == reg) { kind = "built from parts"; look.push_back(at); break; }
      if (op == 31 && (x & 511) == 266 && (int)d == reg) { kind = "added"; look.push_back(at); break; }
      if (op == 31 && x == 444 && (w >> 16 & 31) == (u32)reg) { reg = (int)d; continue; }
    }
    ++how[kind];
  }
  more += "\njumps without a table:"; for (auto& [k, n] : how) say(" [%s] %u", k.c_str(), n);
  more += "\njumps to look at:"; for (size_t i = 0; i < look.size() && i < 40; ++i) say(" %08X", look[i]);
  say("\ncalls to optional functions that are absent: %u", p.absent);
  // Who uses the function that keeps the stack pointer (setjmp) and the one that puts it back (longjmp)
  for (auto* v : {&sp_saves, &sp_loads}) for (size_t q = 0; q < v->size() && q < 4; ++q) {
    const u32 a = (*v)[q];
    const int f = p.index(a); if (f < 0) continue;
    u32 at = p.start[(size_t)f]; std::set<int> who; u32 n = 0, taken = 0;
    if (p.entries.count((u32)f)) for (u32 e : p.entries[(u32)f]) if (e <= a) at = e;   // the nearest way in
    for (u32 i = 0; i < p.start.size(); ++i) { const Section* s = r.at(p.start[i]);
      for (u32 b = p.start[i]; b < p.end[i]; b += 4) { const u32 w = b32(&s->data[b - s->addr]); if (w >> 26 == 18 && p.target(b, w) == at) { ++n; who.insert((int)i); } } }
    for (auto [site, t] : r.refs) taken += t == at;
    u32 lr = 0; for (u32 b = p.start[(size_t)f]; b < p.end[(size_t)f]; b += 4) lr += (text_word(b) & 0xFC1FFFFF) == (v == &sp_saves ? 0x7C0802A6u : 0x7C0803A6u);
    say("\n%s %08X (%u instructions, touches LR %u times): called %u times by %zu functions, address taken %u times:", v == &sp_saves ? "setjmp?" : "longjmp?", at, (p.end[(size_t)f] - at) / 4, lr, n, who.size(), taken);
    int k = 0; for (int i : who) { if (k++ == 12) break; say(" %08X", p.start[(size_t)i]); }
  }
  // A word that is not an instruction does no harm if nothing can run into it: it is data between functions.
  u32 can = 0;
  { more += "\nundecodable words that code can run into:";
    std::set<u32> aimed, reached;
    for (u32 a : bad) { const u32 f = (u32)p.index(a), lo = p.start[f], hi = p.end[f]; const Section* s = r.at(lo);
      for (u32 b = lo; b < hi; b += 4) { const u32 w = b32(&s->data[b - s->addr]), op = w >> 26; if (op == 16 || op == 18) aimed.insert(p.target(b, w)); }
      if (p.entries.count(f)) for (u32 e : p.entries[f]) aimed.insert(e);
      if (p.switches.count(f)) for (u32 e : p.switches[f]) aimed.insert(e); }
    for (u32 a : bad) { const u32 before = a > p.start[(size_t)p.index(a)] ? text_word(a - 4) : 0, op = before >> 26, bo = before >> 21 & 31;
      const bool ends = (op == 18 && !(before & 1)) || (op == 19 && ((before >> 1 & 1023) == 16 || (before >> 1 & 1023) == 528) && !(before & 1) && (bo & 0x14) == 0x14);
      if (((!ends || a == p.start[(size_t)p.index(a)]) && !(a > p.start[(size_t)p.index(a)] && !decode(before) && !reached.count(a - 4))) || aimed.count(a)) { reached.insert(a); ++can; say(" %08X", a); } }
    if (!can) more += " none"; }
  { u32 n = 0; for (auto& [v, k] : r.low_only) n += k > 0; say("\ncode addresses found only through their low half: %u", n); }
  more += "\nlibraries named in the data:"; std::set<std::string> libs;
  for (const Section& s : r.sec) if ((s.name == ".rodata" || s.name == ".data") && s.data.size() > 4)
    for (size_t i = 3; i + 1 < s.data.size(); ++i) if (!memcmp(&s.data[i - 3], ".rpl", 4) && !s.data[i + 1]) {
      size_t b = i - 3; while (b && i - b < 40 && (isalnum(s.data[b - 1]) || s.data[b - 1] == '_')) --b; libs.insert(std::string((const char*)&s.data[b], i + 1 - b)); }
  for (auto& l : libs) say(" %s", l.c_str());
  // Exports asked for by name: the text whose address is built just before each call to FindExport
  more += "\nfunctions looked up by name:"; std::set<std::string> asked;
  for (size_t m = 0; m < r.imports.size(); ++m) if (r.imports[m].name == "OSDynLoad_FindExport")
    for (auto [site, t] : r.rel24) if (t == r.imports[m].stub && p.index(site) >= 0) {
      const u32 lo = p.start[(size_t)p.index(site)]; std::map<u32, u32> high;
      for (u32 a = std::max(lo, site - std::min(site, 80u)); a < site; a += 4) {
        const u32 w = text_word(a), op = w >> 26, d = w >> 21 & 31, b = w >> 16 & 31;
        if (op == 15 && !b) high[d] = w << 16;
        if (op == 14 && high.count(b)) { const u32 v = high[b] + (u32)(int32_t)(int16_t)w;
          for (const Section& s : r.sec) if (s.type == 1 && !s.code() && s.has(v)) { size_t o = v - s.addr, e = o; while (e < s.data.size() && e - o < 80 && (isalnum(s.data[e]) || s.data[e] == '_')) ++e;
            if (e - o > 3 && e < s.data.size() && !s.data[e]) asked.insert(std::string((const char*)&s.data[o], e - o)); } }
      }
    }
  for (auto& a : asked) say(" %s", a.c_str());
  more += "\n";
  const bool right = r.hash == TARGET, ok = !can && p.bad_symbols.empty() && p.stray.empty();
  fprintf(o, "Smash 4 Legacy, informe de la Tarea 5 (version 3)\n\nsha1 %s  %s\nentry %08X\n\n", r.hash.c_str(), right ? "matches the target file" : "DIFFERENT from the target file: stop and ask", r.entry);
  fprintf(o, "RESULT: %s\n\n", ok ? "every instruction that can run decodes" : "NOT CLEAN, see the lists below");
  fprintf(o, "%-34s %llu (%llu with a name)\n", "symbols", (unsigned long long)r.symbols, (unsigned long long)r.named);
  fprintf(o, "%-34s %zu\n%-34s %llu\n%-34s %llu\n%-34s %llu\n", "functions", p.start.size(), "functions_from_symbols", (unsigned long long)(p.start.size() - guessed), "functions_from_analysis",
          (unsigned long long)guessed, "instructions", (unsigned long long)words);
  fprintf(o, "%-34s %llu\n%-34s %zu\n%-34s %llu\n", "entries_inside_functions", (unsigned long long)inner, "functions_with_a_switch", p.switches.size(), "float_record_instructions", (unsigned long long)float_records);
  list(o, "undecodable_instructions", bad); list(o, "bad_symbols", p.bad_symbols); list(o, "branches_to_unknown_code", {p.stray.begin(), p.stray.end()});
  list(o, "computed_jumps_without_a_table", p.no_table); list(o, "reads_of_float_status", fcr_reads); list(o, "stack_pointer_saved_elsewhere", sp_saves); list(o, "stack_pointer_loaded_elsewhere", sp_loads);
  fprintf(o, "%-34s %llu\n%-34s %llu\n%-34s %016llX\n", "calls_through_lr", (unsigned long long)blrl, "conditional_returns", (unsigned long long)cond_blr, "function_list_hash", (unsigned long long)list_hash);
  std::sort(biggest.rbegin(), biggest.rend());
  fprintf(o, "%-34s", "biggest_functions"); for (size_t i = 0; i < biggest.size() && i < 10; ++i) fprintf(o, " %08X:%u", biggest[i].second, biggest[i].first);
  fprintf(o, "\n%s", more.c_str());
  fprintf(o, "\nRELOCATIONS"); for (auto [k, n] : r.kinds) fprintf(o, " %d:%llu", k, (unsigned long long)n);
  fprintf(o, "\n\nSECTIONS\n");
  for (const Section& s : r.sec) {
    fprintf(o, "%-24s %08X %10u type %X\n", s.name.c_str(), s.addr, s.size, s.type);
    if (s.type == 0x80000004 && s.data.size() >= 0x40) { fprintf(o, "  file info:"); for (u32 i = 4; i < 0x40; i += 4) fprintf(o, " %X", b32(&s.data[i])); fprintf(o, "\n"); }
  }
  fprintf(o, "\nINSTRUCTIONS\n");
  int col = 0; for (int i = 1; i < 256; ++i) if (ops[(size_t)i]) fprintf(o, "%s:%llu%s", op_names[i], (unsigned long long)ops[(size_t)i], ++col % 10 ? " " : "\n");
  fprintf(o, "\n\nSPECIAL REGISTERS (number:reads/writes)\n");
  std::set<u32> sprs; for (auto& k : spr_r) sprs.insert(k.first); for (auto& k : spr_w) sprs.insert(k.first);
  for (u32 n : sprs) fprintf(o, "%u:%llu/%llu ", n, (unsigned long long)spr_r[n], (unsigned long long)spr_w[n]);
  fprintf(o, "\n\nEXPORTS %zu\n", r.exports.size()); for (size_t i = 0; i < r.exports.size() && i < 40; ++i) fprintf(o, "%s %08X\n", r.exports[i].first.c_str(), r.exports[i].second);
  fprintf(o, "\nIMPORTS %zu (name, direct calls, times its address is taken; * = variable)\n", r.imports.size());
  std::map<std::string, std::vector<const Import*>> by; for (const Import& m : r.imports) by[m.module].push_back(&m);
  for (auto& [module, v] : by) {
    std::sort(v.begin(), v.end(), [](auto* a, auto* b) { return a->name < b->name; });
    fprintf(o, "[%s] %zu\n", module.c_str(), v.size());
    for (const Import* m : v) fprintf(o, "%s%s %u %u\n", m->data ? "*" : "", m->name.c_str(), m->calls, m->taken);
  }
  fprintf(o, "\nFIN\n");
  if (dump) for (size_t i = 0; i < p.start.size(); ++i) printf("%08X %08X\n", p.start[i], p.end[i]);
  return ok && right;
}

static Bytes load(FILE* f) {                       // a .wua, or a cross_f.rpx on its own
  // The end says which. The start does not: a .wua may begin with an unpacked block of an RPX.
  char magic[4] = {}; u8 tail[8] = {};
  SEEK(f, -8, SEEK_END);
  const bool wua = fread(tail, 1, 8, f) == 8 && b32(tail + 4) == 0x169f52d6 && b32(tail) == 0x61bf3a01;
  SEEK(f, 0, SEEK_SET);
  if (!wua && fread(magic, 1, 4, f) == 4 && !memcmp(magic, "\x7f" "ELF", 4)) {
    SEEK(f, 0, SEEK_END); Bytes b((size_t)TELL(f)); SEEK(f, 0, SEEK_SET);
    if (fread(b.data(), 1, b.size(), f) != b.size()) throw Problem("no se pudo leer el archivo");
    return b;
  }
  Wua w(f);
  return w.extract(w.child(w.child(w.child(w.node(0), "0005000e10144f00", true), "code", false), "cross_f.rpx", false));
}

#ifdef __EMSCRIPTEN__
// For the web page: it reads the .wua itself and hands over cross_f.rpx.
extern "C" const char* analyze(const u8* data, u32 size) {
  static char* text = nullptr; static size_t length = 0;
  free(text); text = nullptr;
  FILE* o = open_memstream(&text, &length);
  try { Rpx r(Bytes(data, data + size)); report(r, o, false); }
  catch (const std::bad_alloc&) { fprintf(o, "\nERROR: falta memoria\n"); }
  catch (const std::exception& e) { fprintf(o, "\nERROR: %s\n", e.what()); }
  fclose(o);
  return text;
}
#elif defined(_WIN32)
static std::wstring folder_of_program() { wchar_t p[4096]; DWORD n = GetModuleFileNameW(nullptr, p, 4096); while (n && p[n - 1] != L'\\') --n; return {p, n}; }
static bool exists(const std::wstring& p) { const DWORD a = GetFileAttributesW(p.c_str()); return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY); }
static std::wstring find_game() {
  const std::wstring name = L"Smash4-USA-v304.wua", here = folder_of_program();
  if (exists(here + name)) return here + name;
  PWSTR docs = nullptr; std::wstring found;
  if (SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &docs) == S_OK) { const std::wstring p = std::wstring(docs) + L"\\wiiu\\" + name; if (exists(p)) found = p; }
  CoTaskMemFree(docs);
  if (!found.empty()) return found;
  wchar_t pick[4096] = L""; OPENFILENAMEW o{}; o.lStructSize = sizeof o; o.lpstrFile = pick; o.nMaxFile = 4096;
  o.lpstrFilter = L"Smash 4 (*.wua)\0*.wua\0"; o.lpstrTitle = L"Elige tu Smash4-USA-v304.wua"; o.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
  return GetOpenFileNameW(&o) ? pick : L"";
}
// Windows may refuse to write next to the program or in Documents (ransomware protection, a synced or
// read-only folder), so there are several places to try. The last ones are always the user's own.
static FILE* open_result(std::wstring& at, std::string& tried) {
  std::vector<std::wstring> places{folder_of_program()};
  for (const KNOWNFOLDERID* id : {&FOLDERID_Downloads, &FOLDERID_Desktop, &FOLDERID_Documents, &FOLDERID_LocalAppData}) {
    PWSTR p = nullptr;
    if (SHGetKnownFolderPath(*id, 0, nullptr, &p) == S_OK) places.push_back(std::wstring(p) + L"\\");
    CoTaskMemFree(p);
  }
  wchar_t temp[MAX_PATH + 1]; const DWORD n = GetTempPathW(MAX_PATH + 1, temp);
  if (n && n <= MAX_PATH) places.push_back(temp);
  for (const std::wstring& p : places) {
    at = p + L"resultado-tarea5.txt";
    SetLastError(0);
    if (FILE* f = _wfopen(at.c_str(), L"wb")) return f;
    tried += (tried.empty() ? "" : " ") + std::to_string(GetLastError());
  }
  return nullptr;
}
static void show_in_folder(const std::wstring& at) {
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  if (PIDLIST_ABSOLUTE id = ILCreateFromPathW(at.c_str())) { SHOpenFolderAndSelectItems(id, 0, nullptr, 0); ILFree(id); }
}
int wmain(int argc, wchar_t** argv) {
  const bool quiet = argc > 1;                     // with a file name: no windows, for the tests
  std::wstring at, message; std::string why, tried; bool clean = false, done = false;
  FILE* o = open_result(at, tried);
  if (!o) {
    message = L"Windows no me deja guardar en ninguna carpeta. Dile a Claude estos n\u00fameros: " + std::wstring(tried.begin(), tried.end());
    if (!quiet) MessageBoxW(nullptr, message.c_str(), L"Tarea 5", MB_ICONERROR);
    printf("no se pudo guardar: %s\n", tried.c_str());
    return 2;
  }
  if (!tried.empty()) fprintf(o, "(guardado aqui porque otras carpetas fallaron: %s)\n", tried.c_str());
  puts("Leyendo Smash 4. Solo leo, no cambio nada. Tarda menos de un minuto...");
  try {
    const std::wstring game = quiet ? argv[1] : find_game();
    if (game.empty()) throw Problem("no se eligio ningun juego");
    FILE* f = _wfopen(game.c_str(), L"rb");
    if (!f) throw Problem("no puedo abrir el juego");
    Rpx r(load(f)); fclose(f);
    puts("Analizando las funciones...");
    clean = report(r, o, false); done = true;
  } catch (const std::bad_alloc&) { why = "falta memoria: cierra otros programas y prueba otra vez"; }
  catch (const std::exception& e) { why = e.what(); }
  if (!done) fprintf(o, "\nERROR: %s\n", why.c_str());
  if (fflush(o) || ferror(o)) { done = false; why = "no se pudo escribir el informe entero (disco lleno?)"; }
  fclose(o);
  puts(done ? "Listo." : why.c_str());
  message = done ? L"Listo. Al cerrar este aviso se abre la carpeta con el archivo marcado. Arr\u00e1stralo al chat de Claude:\n\n" + at : L"No se pudo terminar: " + std::wstring(why.begin(), why.end()) + L"\n\nP\u00e1sale a Claude este archivo:\n\n" + at;
  if (!quiet) MessageBoxW(nullptr, message.c_str(), L"Tarea 5", done ? MB_ICONINFORMATION : MB_ICONWARNING);
  if (!quiet) show_in_folder(at);
  return done ? (clean ? 0 : 1) : 2;
}
#else
int main(int argc, char** argv) {                  // check_game <file> [--list]
  FILE* f = argc > 1 ? fopen(argv[1], "rb") : nullptr;
  if (!f) { fputs("usage: check_game <.wua or cross_f.rpx> [--list]\n", stderr); return 2; }
  try { Rpx r(load(f)); return report(r, stderr, argc > 2) ? 0 : 1; } catch (const std::exception& e) { fprintf(stderr, "ERROR: %s\n", e.what()); return 2; }
}
#endif
