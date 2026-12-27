// Runs every case in our C++ and in Dolphin's interpreter from the same random state, and compares all
// registers and memory bit for bit. SPDX-License-Identifier: GPL-3.0-or-later
#include "oracle.h"
#include "ppc.h"
#include "game.h"
#include <cfenv>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>
#include <sys/mman.h>

struct Case { const char* name; uint32_t word, addr; };
static const Case cases[] = {
#include "cases.inc"
};
struct Program { const char* name; uint32_t addr; std::vector<uint32_t> words; };
static const std::vector<Program> programs = {
#include "programs.inc"
};
struct Stopped {};
static std::map<uint32_t, ppc::Fn> table;
namespace ppc {
void fatal(Context&, const char*, uint32_t) { throw Stopped{}; }
void set_function(uint32_t a, Fn f) { table[a] = f; }
void call(Context& c, uint8_t* m, uint32_t a) { const auto f = table.find(a); if (f == table.end()) throw Stopped{}; f->second(c, m); }
void loop_poll(Context&) {}
uint32_t spr_read(Context&, uint32_t) { return 0; }
void spr_write(Context&, uint32_t, uint32_t) {}
uint8_t* region(uint32_t, uint32_t, bool) { return nullptr; }
}

static uint64_t seed = 88172645463325252ull;
static uint64_t next() { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return seed * 2685821657736338717ull; }

static uint64_t random_double() {
  static const uint64_t special[] = {
      0, 1ull << 63, 0x3FF0000000000000, 0xBFF0000000000000, 0x7FF0000000000000, 0xFFF0000000000000,   // 0 1 inf
      0x7FF8000000000000, 0xFFF8000000000001, 0x7FF0000000000001, 0xFFF4000000000000,                   // quiet and signalling NaN
      0x3810000000000000, 0x380FFFFFFFFFFFFF, 0x380FFFFFF0000000, 0x36A0000000000000, 0x3690000000000000, // around the smallest singles
      0x000FFFFFFFFFFFFF, 0x0010000000000000, 0x0000000000000001, 0x47EFFFFFE0000000, 0x47EFFFFFF0000000, // smallest doubles, largest single
      0x41DFFFFFFFC00000, 0x41E0000000000000, 0xC1E0000000000000, 0xC1E0000000200000, 0x3FE0000000000000}; // integer limits
  const uint64_t r = next();
  switch (r & 7) {
    case 0: return special[(r >> 8) % (sizeof special / sizeof *special)];
    case 1: return next();                                                            // any bits
    case 2: { float f; uint32_t u = (uint32_t)next(); std::memcpy(&f, &u, 4); return ppc::bits((double)f); }   // any single
    case 3: return ((r >> 8 & 1) << 63) | ((1023ull - 160 + (r >> 9) % 70) << 52) | (next() >> 12);             // tiny
    case 4: return ((r >> 8 & 1) << 63) | ((1023ull - 40 + (r >> 9) % 80) << 52) | ((next() >> 41) << 29);      // ordinary singles
    case 5: return ((r >> 8 & 1) << 63) | ((1023ull - 3 + (r >> 9) % 6) << 52) | ((next() >> 41) << 29) | (r >> 20 & 1 ? 0x10000000 : 0);
    case 6: return ppc::bits((double)(int32_t)next() / (1 << (r >> 8) % 20));
    default: return ((r >> 8 & 1) << 63) | ((1023ull - 12 + (r >> 9) % 24) << 52) | (next() >> 12);             // ordinary doubles
  }
}
static uint32_t random_int() {
  static const uint32_t special[] = {0, 1, 0xFFFFFFFF, 0x80000000, 0x7FFFFFFF, 31, 32, 63, 0xFFFF8000};
  const uint64_t r = next();
  return (r & 3) == 0 ? special[(r >> 8) % 9] : (r & 3) == 1 ? (uint32_t)(r >> 40) & 255 : (uint32_t)(r >> 32);
}

constexpr uint32_t WINDOW = 0x10001000, SIZE = 8192;
int main(int argc, char** argv) {
  const int rounds = argc > 1 ? atoi(argv[1]) : 400;
  auto space = [] { return (uint8_t*)mmap(nullptr, 1ull << 32, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0); };
  uint8_t *ours = space(), *theirs = space();
  game::register_functions();
  std::map<std::string, std::pair<uint64_t, uint64_t>> result;
  uint64_t compared = 0, stopped = 0, failures = 0;
  for (const Case& k : cases) {
    const uint32_t op = k.word >> 26, ra = k.word >> 16 & 31, rb = k.word >> 11 & 31, rd = k.word >> 21 & 31;
    const bool memory = (op >= 32 && op <= 57) || op == 60 || op == 61 || (op == 4 && (k.word >> 1 & 31) <= 7 && std::string(k.name).rfind("psq", 0) == 0) ||
                        (op == 31 && (std::string(k.name)[0] == 'l' || std::string(k.name).rfind("st", 0) == 0 || std::string(k.name).rfind("dcb", 0) == 0));
    for (int n = 0; n < rounds; ++n) {
      OracleState s{};
      for (int i = 0; i < 32; ++i) { s.gpr[i] = random_int(); s.ps0[i] = random_double(); s.ps1[i] = random_double(); }
      for (int i = 0; i < 8; ++i) {
        s.cr[i] = next() & 15;
        static const uint32_t types[] = {0, 4, 5, 6, 7};
        s.gqr[i] = types[next() % 5] | (next() & 63) << 8 | types[next() % 5] << 16 | (next() & 63) << 24;
      }
      s.so = next() & 1; s.ov = next() & 1; s.ca = next() & 1; s.bc = next() & 31;
      s.lr = random_int(); s.ctr = random_int();
      s.fpscr = (n & 1) ? 4 : 0;                       // half the runs with NI on
      if (n % 8 >= 6) s.fpscr |= 1 + next() % 3;       // a quarter with another rounding mode
      if (memory) {
        const std::string name = k.name;
        const bool aligned = name == "lmw" || name == "stmw" || name == "lwarx" || name == "stwcx" || name[1] == 'f' || name[2] == 'f';
        const uint32_t mask = aligned ? ~3u : ~0u;
        s.gpr[ra] = (WINDOW + 1024 + (uint32_t)next() % 4096) & mask;
        if (op == 31 || op == 4) {
          if (name != "lswi" && name != "stswi") s.gpr[rb] = (ra == 0 ? 64 + (uint32_t)next() % 4000 : (uint32_t)next() % 512) & mask;
          if (ra == 0 && (name == "lswi" || name == "stswi")) s.gpr[0] = 0;
        }
      }
      for (uint32_t at : {0u, WINDOW})
        for (uint32_t i = 0; i < SIZE; i += 8) { const uint64_t v = next(); std::memcpy(ours + at + i, &v, 8); std::memcpy(theirs + at + i, &v, 8); }
      ppc::Context c{};
      std::memcpy(c.r, s.gpr, sizeof c.r);
      for (int i = 0; i < 32; ++i) { c.f[i].u0 = s.ps0[i]; c.f[i].u1 = s.ps1[i]; }
      std::memcpy(c.cr, s.cr, 8); std::memcpy(c.gqr, s.gqr, sizeof c.gqr);
      c.so = s.so; c.ov = s.ov; c.ca = s.ca; c.string_bytes = s.bc; c.lr = s.lr; c.ctr = s.ctr; c.fpscr = s.fpscr;
      static const int modes[] = {FE_TONEAREST, FE_TOWARDZERO, FE_UPWARD, FE_DOWNWARD};
      std::fesetround(modes[s.fpscr & 3]);
      const OracleState before = s;
      const bool ran = oracle_execute(s, theirs, k.word);
      std::fesetround(modes[before.fpscr & 3]);
      bool did = true;
      try { table.at(k.addr)(c, ours); } catch (Stopped) { did = false; }
      std::fesetround(FE_TONEAREST);
      auto& r = result[k.name];
      const char* why = nullptr; uint64_t a = 0, b = 0; int at = 0;
      if (ran != did) why = "one of the two stopped", a = did, b = ran;
      else if (!ran) ++stopped;
      else {
        for (int i = 0; i < 32 && !why; ++i) {
          if (c.r[i] != s.gpr[i]) why = "r", a = c.r[i], b = s.gpr[i], at = i;
          else if (c.f[i].u0 != s.ps0[i]) why = "ps0", a = c.f[i].u0, b = s.ps0[i], at = i;
          else if (c.f[i].u1 != s.ps1[i]) why = "ps1", a = c.f[i].u1, b = s.ps1[i], at = i;
        }
        for (int i = 0; i < 8 && !why; ++i) {
          if (c.cr[i] != s.cr[i]) why = "cr", a = c.cr[i], b = s.cr[i], at = i;
          else if (c.gqr[i] != s.gqr[i]) why = "gqr", a = c.gqr[i], b = s.gqr[i], at = i;
        }
        if (!why && (c.so != s.so || c.ov != s.ov || c.ca != s.ca || c.string_bytes != s.bc)) why = "xer", a = c.so * 4 + c.ov * 2 + c.ca, b = s.so * 4 + s.ov * 2 + s.ca;
        if (!why && c.lr != s.lr) why = "lr", a = c.lr, b = s.lr;
        if (!why && c.ctr != s.ctr) why = "ctr", a = c.ctr, b = s.ctr;
        if (!why && (c.fpscr & 0xFF) != (s.fpscr & 0xFF)) why = "fpscr", a = c.fpscr, b = s.fpscr;
        if (!why && (std::memcmp(ours, theirs, SIZE) || std::memcmp(ours + WINDOW, theirs + WINDOW, SIZE))) why = "memory";
      }
      ++r.first; ++compared;
      if (why) {
        ++failures;
        if (++r.second <= 2)
          printf("  %s %08X  %s%d  ours %llX  Dolphin %llX   fpscr %X  A %016llX B %016llX C %016llX\n", k.name, k.word, why, at, (unsigned long long)a, (unsigned long long)b,
                 before.fpscr, (unsigned long long)before.ps0[ra], (unsigned long long)before.ps0[rb], (unsigned long long)before.ps0[k.word >> 6 & 31]);
      }
      (void)rd;
    }
  }
  // Branches and small programs, instruction by instruction in Dolphin's interpreter
  uint64_t went[2] = {}, steps = 0;
  const size_t alone = result.size();
  for (const Program& k : programs)
    for (size_t i = 0; i < k.words.size(); ++i) { const uint32_t v = __builtin_bswap32(k.words[i]); std::memcpy(theirs + k.addr + 4 * i, &v, 4); }
  for (const Program& k : programs) for (int n = 0; n < rounds; ++n) {
    if (!std::strcmp(k.name, "helper")) break;
    OracleState s{};
    for (int i = 0; i < 32; ++i) s.gpr[i] = random_int();
    for (int i = 0; i < 8; ++i) s.cr[i] = next() & 15;
    s.so = next() & 1; s.ov = next() & 1; s.ca = next() & 1;
    const uint32_t few = next() % 4;
    s.ctr = few < 3 ? few : random_int();
    const uint32_t stop = s.lr = 0x03000000 + ((uint32_t)next() & 0xFFFFFC);
    ppc::Context c{};
    std::memcpy(c.r, s.gpr, sizeof c.r); std::memcpy(c.cr, s.cr, 8);
    c.so = s.so; c.ov = s.ov; c.ca = s.ca; c.lr = s.lr; c.ctr = s.ctr;
    const uint32_t before = s.gpr[31];
    const OracleRun ran = oracle_run(s, theirs, k.addr, stop, 100000);
    bool did = true;
    try { table.at(k.addr)(c, ours); } catch (Stopped) { did = false; }
    auto& r = result[k.name];
    std::string why;
    if (ran != OracleRun::returned || !did) why = "did not return";
    else {
      for (int i = 0; i < 32; ++i) if (c.r[i] != s.gpr[i]) why = "r" + std::to_string(i);
      if (std::memcmp(c.cr, s.cr, 8)) why = "cr";
      if (c.so != s.so || c.ov != s.ov || c.ca != s.ca) why = "xer";
      if (c.lr != s.lr) why = "lr";
      if (c.ctr != s.ctr) why = "ctr";
    }
    if (std::strcmp(k.name, "program")) ++went[s.gpr[31] - before != 1 && s.gpr[31] != before];
    ++r.first; ++compared; ++steps;
    if (!why.empty()) { ++failures; if (++r.second <= 2) printf("  %s at %08X, first word %08X: %s\n", k.name, k.addr, k.words[0], why.c_str()); }
  }
  printf("branches: %llu runs, %llu taken, %llu not\n", (unsigned long long)steps, (unsigned long long)went[1], (unsigned long long)went[0]);
  int wrong = 0;
  for (auto& [name, r] : result) if (r.second) { ++wrong; printf("DIFFERENT %-10s %llu of %llu\n", name.c_str(), (unsigned long long)r.second, (unsigned long long)r.first); }
  printf("%zu instructions and %zu kinds of branches and programs, %llu comparisons (%llu of them stopped in both), %llu different\n", alone, result.size() - alone, (unsigned long long)compared,
         (unsigned long long)stopped, (unsigned long long)failures);
  puts(wrong ? "FAILED" : "PASS: identical to Dolphin's interpreter");
  return wrong != 0;
}
