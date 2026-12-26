// Our zlib125 against the real zlib, on random data, settings, damage and splits of input and output.
//     Built and run by zlib_diff.sh. SPDX-License-Identifier: GPL-3.0-or-later
#include "../../runtime/os/os.h"
#include "../../runtime/state/save.h"
#define sync sync_                                       // <unistd.h> has one too
#include "zlib.h"
#undef sync
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
static uint64_t seed = 1;
static uint32_t rnd() { seed = seed * 6364136223846793005ull + 1442695040888963407ull; return (uint32_t)(seed >> 33); }
static uint32_t below(uint32_t n) { return rnd() % n; }
constexpr uint32_t Z = 0x20000000, VERSION = 0x20000100, IN = 0x21000000, OUT = 0x23000000, STACK = 0x20010000;
static ppc::Context c;
static uint32_t top = 0x30000000, live, asked;
static uint8_t* host(uint32_t a) { return ppc::g_memory + a; }
static void zalloc_(ppc::Context& k, uint8_t*) { const uint32_t n = k.r[4] * k.r[5]; asked += n; k.r[3] = top; memset(host(top), 0xA5, n); top += (n + 63) & ~63u; ++live; }
static void zfree_(ppc::Context&, uint8_t*) { if (!--live) top = 0x30000000; }
static int call(const char* name, std::vector<uint32_t> a) { for (size_t i = 0; i < a.size(); ++i) c.r[3 + i] = a[i]; c.r[1] = STACK; os::function("zlib125", name)(c, ppc::g_memory); return (int)c.r[3]; }
static uint32_t w(int i) { return os::rd32(Z + i * 4); }
static void set(int i, uint32_t v) { os::wr32(Z + i * 4, v); }
using Bytes = std::vector<uint8_t>;
static Bytes data(uint32_t n) {
  Bytes d(n); const uint32_t kind = below(6), letters = 1 + below(40), near = 1 + below(70000);
  for (uint32_t i = 0; i < n;) switch (kind) {
    case 0: d[i++] = (uint8_t)rnd(); break;
    case 1: d[i++] = (uint8_t)(32 + below(letters) * below(letters) / letters); break;
    case 2: d[i++] = 7; break;
    default: { if (i < 4 || !below(4)) { d[i++] = (uint8_t)(kind == 5 ? i >> 3 : rnd()); break; } const uint32_t back = 1 + below(i < near ? i : near); uint32_t k = 3 + below(below(8) ? 20 : 600); for (; k-- && i < n; ++i) d[i] = d[i - back]; }
  }
  return d;
}
static bool wrong(const char* what, uint32_t round, int a, int b) { printf("BAD round %u %s: ours %d, zlib %d\n", round, what, a, b); return true; }
static Bytes pack_zlib(const Bytes& d, int level, int bits, int mem, int strategy, bool pieces) {
  z_stream s{}; if (deflateInit2(&s, level, 8, bits, mem, strategy)) abort();
  Bytes o(deflateBound(&s, d.size()) + 100000 + d.size()); s.next_out = o.data(); s.avail_out = (uInt)o.size(); s.next_in = (Bytef*)d.data();
  uint32_t left = (uint32_t)d.size();
  while (pieces && left > 10 && below(4)) { const uint32_t n = below(left); s.avail_in = n; left -= n; if (deflate(&s, 1 + below(3)) < 0) break; }
  s.avail_in += left; if (deflate(&s, Z_FINISH) != Z_STREAM_END) abort();
  o.resize(s.total_out); deflateEnd(&s); return o;
}
static bool inflate_round(uint32_t round) {
  const Bytes d = data(below(4) ? below(3000) : below(300000)); const int kind = below(3), wb = 9 + below(7);
  Bytes z = pack_zlib(d, below(10), kind == 0 ? -wb : kind == 1 ? wb : wb + 16, 1 + below(9), below(5), below(2));
  const bool harm = below(2);
  if (harm) for (uint32_t k = 1 + below(3); k--;) { const uint32_t at = below(3) ? below((uint32_t)z.size()) : below(z.size() < 40 ? (uint32_t)z.size() : 40); if (below(6)) z[at] ^= 1 << below(8); else z[at] = (uint8_t)rnd(); }
  if (harm && !below(6)) z.resize(below((uint32_t)z.size()) + 1);
  if (!below(4)) for (int i = 0; i < 9; ++i) z.push_back((uint8_t)rnd());
  int open = kind == 0 ? -wb : kind == 1 ? wb : wb + 16; if (kind && !below(2)) open = 32 + (below(2) ? 15 : 0); if (!below(12)) open = kind == 1 ? 15 + 16 : 15; if (!below(30)) open = kind ? 0 : -9;
  z_stream t{}; t.adler = 1; memset(host(Z), 0, 0x38); set(8, 0x10040); set(9, 0x10044); memcpy(host(IN), z.data(), z.size());
  const int ra = call("inflateInit2_", {Z, (uint32_t)open, VERSION, 0x38}), rb = inflateInit2(&t, open); if (ra != rb) return wrong("inflateInit2_", round, ra, rb);
  const bool whole = !below(3); const uint32_t step = 1 + below(below(2) && d.size() < 20000 ? 20 : 40000); const uint32_t room = (uint32_t)d.size() + 70000; Bytes o(room);
  t.next_in = z.data(); t.next_out = o.data(); set(0, IN); set(3, OUT); memset(host(OUT), 0, room + 64);
  uint32_t given = 0, wide = 0; int stuck = 0;
  for (;;) {
    uint32_t a = whole ? (uint32_t)z.size() : 1 + below(step), b = whole ? room : 1 + below(step); if (a > z.size() - given) a = (uint32_t)z.size() - given; if (b > room - wide) b = room - wide;
    given += a; wide += b; t.avail_in += a; t.avail_out += b; set(1, w(1) + a); set(4, w(4) + b);
    const int flush = below(8) ? below(3) : below(7), x = call("inflate", {Z, (uint32_t)flush}), y = inflate(&t, flush);
    if (x != y && !(harm && (x == Z_DATA_ERROR || y == Z_DATA_ERROR))) return wrong("inflate", round, x, y);
    if (x != y) {                                        // one of the two may need a byte more to see the damage
      const int late = x == Z_DATA_ERROR ? 0 : 1; int r = 0; if (late) return wrong("damage seen late", round, x, y);
      for (int i = 0; i < 100; ++i) { t.avail_in += (uint32_t)z.size() - given; given = (uint32_t)z.size(); t.avail_out = room - (uint32_t)t.total_out; r = inflate(&t, 0); if (r) break; }
      if (r == Z_STREAM_END) return wrong("not damaged", round, x, r);
      break;
    }
    if (x == Z_DATA_ERROR) { if (!w(6)) return wrong("msg", round, 0, 1); break; }
    if (w(1) != t.avail_in) return wrong("avail_in", round, w(1), t.avail_in);
    if (w(4) != t.avail_out) return wrong("avail_out", round, w(4), t.avail_out);
    if (w(2) != t.total_in || w(5) != t.total_out) return wrong("totals", round, w(2), (int)t.total_in);
    if (w(12) != t.adler && t.total_out) return wrong("adler", round, w(12), (int)t.adler);
    if (t.total_out && w(11) != (uint32_t)t.data_type) return wrong("data_type", round, w(11), t.data_type);
    if (x == Z_STREAM_END || x == Z_STREAM_ERROR || x == Z_NEED_DICT) break;
    if (given == z.size() && wide == room && ++stuck > 3) break;
  }
  if (w(5) != t.total_out && !harm) return wrong("total_out", round, w(5), (int)t.total_out);
  if (memcmp(host(OUT), o.data(), std::min<size_t>(w(5), t.total_out))) return wrong("bytes", round, 0, 0);
  for (int i = 0; i < 64; ++i) if (host(OUT + w(5))[i] && w(5) < room) return wrong("wrote past the end", round, i, 0);
  if (!harm && w(5) == d.size() && memcmp(host(OUT), d.data(), d.size())) return wrong("not the data", round, 0, 0);
  if (below(2)) { call("inflateReset", {Z}); if (w(5) || w(2)) return wrong("reset", round, 0, 0); }
  inflateEnd(&t); if (call("inflateEnd", {Z}) || w(7) || live) return wrong("inflateEnd", round, live, 0);
  if (call("inflateEnd", {Z}) != -2) return wrong("inflateEnd twice", round, 0, -2);
  return false;
}
static uint64_t same, others;
static bool deflate_round(uint32_t round) {
  const Bytes d = data(below(4) ? below(3000) : below(300000)); const int kind = below(3), wb = 9 + below(7), level = (int)below(11) - 1, mem = 1 + below(9), strategy = below(3) ? 0 : below(5);
  const int bits = kind == 0 ? -wb : kind == 1 ? wb : wb + 16;
  z_stream t{}; deflateInit2(&t, level, 8, bits, mem, strategy); memset(host(Z), 0, 0x38); set(8, 0x10040); set(9, 0x10044); memcpy(host(IN), d.data(), d.size());
  const int r = call("deflateInit2_", {Z, (uint32_t)level, 8, (uint32_t)bits, (uint32_t)mem, (uint32_t)strategy, VERSION, 0x38}); if (r) return wrong("deflateInit2_", round, r, 0);
  const uint32_t bound = (uint32_t)call("deflateBound", {Z, (uint32_t)d.size()}); const bool whole = below(2), flushes = !whole && below(2);
  const uint32_t room = whole ? bound : (uint32_t)d.size() * 2 + 4000000; Bytes o(room + 100); t.next_in = (Bytef*)d.data(); t.next_out = o.data(); set(0, IN); set(3, OUT); memset(host(OUT), 0, room + 64);
  uint32_t given = 0, wide = 0; const uint32_t step = 1 + below(below(2) && d.size() < 20000 ? 50 : 60000); int x = 0;
  if (whole) { set(1, (uint32_t)d.size()); set(4, bound); x = call("deflate", {Z, Z_FINISH}); if (x != 1) return wrong("deflate in deflateBound's room", round, x, 1); t.avail_in = (uInt)d.size(); t.avail_out = room + 100; if (deflate(&t, 4) != 1) abort(); }
  else for (int calls = 0; x != 1; ++calls) {
    uint32_t a = 1 + below(step), b = 1 + below(step) + (below(3) ? 40 : 0); if (a > d.size() - given) a = (uint32_t)d.size() - given; if (b > room - wide) b = room - wide; given += a; wide += b;
    set(1, w(1) + a); set(4, w(4) + b); t.avail_in += a; t.avail_out = room;
    const int flush = given == d.size() ? 4 : flushes && !below(4) ? (const int[]){1, 2, 3, 5}[below(4)] : 0; x = call("deflate", {Z, (uint32_t)flush}); if (x < 0 && x != -5) return wrong("deflate", round, x, 0);
    if (flush == 4 && w(1)) { while (x == 0 || x == -5) { set(4, w(4) + 100000); x = call("deflate", {Z, 4}); } }
    if (!flushes) while (t.avail_in && deflate(&t, 0) >= 0); if (calls > 5000000) return wrong("endless", round, x, 0);
  }
  if (!whole && !flushes) { t.avail_out = room; if (deflate(&t, 4) != 1) abort(); }
  const uint32_t n = w(5); for (int i = 0; i < 64; ++i) if (n < room && host(OUT + n)[i]) return wrong("deflate wrote past the end", round, i, 0);
  if (!flushes && level) { if (n == t.total_out && !memcmp(host(OUT), o.data(), n)) ++same; else { ++others; if (others < 4) printf("differs: round %u level %d wb %d mem %d strategy %d size %zu ours %u zlib %lu\n", round, level, wb, mem, strategy, d.size(), n, t.total_out); } }
  if (w(2) != d.size()) return wrong("total_in", round, w(2), (int)d.size());
  z_stream u{}; Bytes back(d.size() + 10); inflateInit2(&u, bits); u.next_in = host(OUT); u.avail_in = n; u.next_out = back.data(); u.avail_out = (uInt)back.size();
  const int y = inflate(&u, 4); if (y != 1 || u.total_out != d.size() || memcmp(back.data(), d.data(), d.size())) return wrong("zlib cannot read it", round, y, 1); inflateEnd(&u);
  if (w(12) != t.adler && whole) return wrong("deflate's adler", round, w(12), (int)t.adler);
  deflateEnd(&t); if (call("deflateEnd", {Z}) || live) return wrong("deflateEnd", round, live, 0);
  return false;
}
int main(int argc, char** argv) {
  if (!state::init()) return 2;
  ppc::set_function(0x10040, zalloc_); ppc::set_function(0x10044, zfree_); memcpy(host(VERSION), "1.2.5", 6);
  const uint32_t n = argc > 1 ? (uint32_t)atoi(argv[1]) : 2000; if (argc > 2) seed = strtoull(argv[2], nullptr, 0);
  uint32_t failed = 0;
  for (uint32_t i = 0; i < n && failed < 5; ++i) {
    top = 0x30000000; live = 0; const uint32_t k = below(5000), s = rnd(); Bytes d = data(k); d.push_back(0); memcpy(host(IN + 3), d.data(), k);
    if ((uint32_t)call("adler32", {s % 65521, IN + 3, k}) != adler32(s % 65521, d.data(), k) || (uint32_t)call("crc32", {s, IN + 3, k}) != crc32(s, d.data(), k)) failed += wrong("checksum", i, 0, 0);
    failed += inflate_round(i); top = 0x30000000; live = 0; if (failed) break; failed += deflate_round(i);
  }
  seed = 5; Bytes d; for (int i = 0; i < 64; ++i) { Bytes e = data(500000); d.insert(d.end(), e.begin(), e.end()); } Bytes z = pack_zlib(d, 6, 15, 8, 0, false); memcpy(host(IN), z.data(), z.size());
  top = 0x30000000; memset(host(Z), 0, 0x38); set(8, 0x10040); set(9, 0x10044); call("inflateInit_", {Z, VERSION, 0x38}); set(0, IN); set(1, (uint32_t)z.size()); set(3, 0x40000000); set(4, 0x8000000);
  auto t0 = std::chrono::steady_clock::now(); const int r = call("inflate", {Z, 4}); auto t1 = std::chrono::steady_clock::now(); Bytes o(d.size()); uLongf len = o.size(); uncompress(o.data(), &len, z.data(), z.size()); auto t2 = std::chrono::steady_clock::now();
  const double ms = std::chrono::duration<double, std::milli>(t1 - t0).count(), zs = std::chrono::duration<double, std::milli>(t2 - t1).count();
  if (r != 1 || memcmp(host(0x40000000), d.data(), d.size())) failed += wrong("the big one", 0, r, 1);
  printf("%u rounds, %u bad. Compressed the same as zlib %llu times, differently %llu. Unpacking %.0f MB/s, zlib %.0f MB/s\n", n, failed, (unsigned long long)same, (unsigned long long)others, d.size() / ms / 1000, d.size() / zs / 1000);
  return failed != 0;
}
