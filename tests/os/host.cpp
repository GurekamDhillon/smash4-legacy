// Starts the guest with os::boot, lets it test everything, then goes back 7 frames on every frame with wrong
// guesses, and asks it to end.   host <image.bin> <frames> <pads address> <quit address> <canvas address> <hashes|check> [game.wua saves]
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../runtime/os/os.h"
#include "../../runtime/files/disk.h"
#include "../../runtime/state/save.h"
#include "game.h"
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
static std::string out;
static void keep(const char* s, size_t n) { out.append(s, n); }
static uint32_t pads, canvas;
static uint64_t frame_end(uint64_t start, uint64_t f) { return start + (f + 1) * sched::TICKS_PER_SECOND * 1001 / 60000; }
static uint32_t script(uint32_t f, uint32_t p) { uint32_t v = (f / 6 + 1) * 2654435761u ^ (p + 1) * 40503u; v ^= v >> 15; return v * 0x2C1B3C6Du >> 8; }
struct Hash { uint64_t m, t; bool operator==(const Hash&) const = default; };
static Hash play(uint64_t start, uint32_t f, uint32_t a, uint32_t b) {
  os::wr32(pads, a); os::wr32(pads + 4, b); sched::run(frame_end(start, f));
  // The memory hash skips pages nobody marked as written, so blocks written only by memset are also read directly
  uint64_t h = 0; const uint8_t* p = ppc::span(canvas, 120000, false);
  for (int i = 0; i < 120000; ++i) h = (h ^ p[i]) * 0x100000001B3ull;
  return {state::hash_memory() ^ h, sched::hash()};
}
int main(int argc, char** argv) {
  if (argc < 7) return 2;
  const bool hashes = std::string(argv[6]) == "hashes";
  os::Options options{123456789012345ull, argc > 8 ? argv[7] : nullptr, argc > 8 ? argv[8] : nullptr};
  std::string problem;
  const uint32_t n = (uint32_t)atoi(argv[2]); pads = (uint32_t)strtoul(argv[3], nullptr, 16); const uint32_t quit = (uint32_t)strtoul(argv[4], nullptr, 16); canvas = (uint32_t)strtoul(argv[5], nullptr, 16);
  os::print = keep;
  std::vector<Hash> truth; uint64_t different = 0;
  for (int pass = 0; pass < 2; ++pass) {
    out.clear();
    if (!os::boot(argv[1], options)) { puts("could not start"); return 2; }
    while (out.find(" bad\n") == std::string::npos) { sched::run(sched::now() + 1000000); if (sched::now() > sched::TICKS_PER_SECOND * 600) { fputs(out.c_str(), stdout); puts("BAD never finished"); return 1; } }
    const uint64_t start = sched::now();
    if (!pass) { for (uint32_t f = 0; f < n; ++f) truth.push_back(play(start, f, script(f, 0), script(f, 1))); }
    else for (uint32_t f = 0; f < n; ++f) {
      const uint32_t from = f < 7 ? 0 : f - 7;
      if (f && !state::load(from)) { puts("BAD no save"); return 1; }
      for (uint32_t k = from; k <= f; ++k) {
        const bool known = k == from && f >= 7;
        state::save(k);
        const Hash h = play(start, k, script(k, 0), script(k, 1) ^ (known ? 0 : 0x5A5 + k));
        if (known && !(h == truth[k])) ++different;
      }
    }
    if (hashes) { fputs(out.c_str(), stdout); for (const Hash& h : truth) printf("%016llX %016llX\n", (unsigned long long)h.m, (unsigned long long)h.t); return 0; }
  }
  // Everything is final now. Kept twice, so files the game deletes in between must go from the folder too
  if (options.saves && (!disk::pending() || !disk::store(problem) || disk::pending())) { printf("BAD saves not kept: %s\n", problem.c_str()); return 1; }
  os::wr32(quit, 1);
  uint32_t code = 0;
  for (int i = 0; i < 1000 && !os::finished(&code); ++i) sched::run(sched::now() + 1000000);
  if (options.saves && !disk::store(problem)) { printf("BAD saves not kept: %s\n", problem.c_str()); return 1; }
  fputs(out.c_str(), stdout);
  printf("%s ended with code %u\n%s going back 7 frames on each of %u frames: %llu different\n", code == 7 ? "ok" : "BAD", code, different ? "BAD" : "ok", n, (unsigned long long)different);
  return code != 7 || different;
}
