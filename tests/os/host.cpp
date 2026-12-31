// Starts the guest with os::boot, lets it test everything, then goes back 7 frames on every frame with wrong
// guesses, and asks it to end.   host <image.bin> <frames> <pads address> <quit address> <canvas address> <hashes|check> [game.wua saves]
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../runtime/os/os.h"
#include "../../runtime/files/disk.h"
#include "../../runtime/state/save.h"
#include "../../runtime/gfx/commands.h"
#include "game.h"
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
static std::string out;
static void keep(const char* s, size_t n) { out.append(s, n); }
static uint32_t pads, canvas;
static uint64_t frame_end(uint64_t start, uint64_t f) { return start + (f + 1) * sched::TICKS_PER_SECOND * 1001 / 60000; }
static uint32_t script(uint32_t f, uint32_t p) { uint32_t v = (f / 6 + 1) * 2654435761u ^ (p + 1) * 40503u; v ^= v >> 15; return v * 0x2C1B3C6Du >> 8; }
// What would be drawn is not in the game's memory, so it gets a hash of its own
static uint64_t drawn;
static void draw(const uint32_t* w, size_t n) { for (size_t i = 0; i < n; ++i) { drawn = (drawn ^ w[i]) * 0x100000001B3ull; drawn ^= drawn >> 31; } }
static os::Pad pad_from(os::PadKind k, uint32_t v) {
  os::Pad p{k, v & 0x1FFFF, (float)(int)(v >> 8 & 63) / 32 - 1, (float)(int)(v >> 14 & 63) / 32 - 1, (float)(int)(v >> 20 & 63) / 32 - 1, 0, (float)(v >> 26 & 7) / 7, 0};
  return p;
}
struct Hash { uint64_t m, t; bool operator==(const Hash&) const = default; };
// Run after the synthetic guest exits. Nothing advances the sample clock here.
static bool hpad_reconnect(uint32_t to) {
  ppc::Fn read = nullptr;
  for (int i = 0; i < os::hpad_module.count; ++i) {
    const auto& entry = os::hpad_module.list[i];
    if (std::string(entry.name) == "HPADRead") read = entry.fn;
  }
  if (!read) return false;
  ppc::Context c{};
  const auto sample = [&](unsigned port) {
    c.r[3] = port; c.r[4] = to; c.r[5] = 1;
    read(c, ppc::g_memory);
    return c.r[3];
  };
  const auto fresh = [&](unsigned port, uint32_t mask) {
    return sample(port) == 1 && os::rd32(to) == mask && os::rd32(to + 4) == mask && !os::rd32(to + 8);
  };
  const os::Pad a{os::PadKind::GameCube, os::PAD_A}, b{os::PadKind::GameCube, os::PAD_B};
  os::set_pad(6, a); os::set_pad(7, b);
  if (!fresh(6, 1) || !fresh(7, 2)) return false;
  os::set_pad(6, a);
  if (sample(6) != 0) return false;                  // a held button never repeats in the same sample
  os::set_pad(6, {});
  if (sample(6) != ~0u || os::rd32(to + 20) != ~0u) return false;
  os::set_pad(6, a);
  if (!fresh(6, 1) || sample(7) != 0) return false;
  os::set_pad(7, {os::PadKind::Pro, os::PAD_X});    // no HPAD read while absent
  os::set_pad(7, {os::PadKind::GameCube});
  return fresh(7, 0) && sample(6) == 0;              // no stale B release from the old device
}
static Hash play(uint64_t start, uint32_t f, uint32_t a, uint32_t b) {
  os::wr32(pads, a); os::wr32(pads + 4, b);
  os::set_pad(0, pad_from(os::PadKind::GameCube, a)); os::set_pad(1, pad_from(b & 0x700000 ? os::PadKind::Pro : os::PadKind::None, b)); drawn = 0;
  sched::run(frame_end(start, f));
  // The memory hash skips pages nobody marked as written, so blocks written only by memset are also read directly
  uint64_t h = 0; const uint8_t* p = ppc::span(canvas, 120000, false);
  for (int i = 0; i < 120000; ++i) h = (h ^ p[i]) * 0x100000001B3ull;
  return {state::hash_memory() ^ h ^ drawn, sched::hash()};
}
int main(int argc, char** argv) {
  if (argc < 7) return 2;
  const bool hashes = std::string(argv[6]) == "hashes";
  os::Options options{123456789012345ull, argc > 8 ? argv[7] : nullptr, argc > 8 ? argv[8] : nullptr};
  std::string problem;
  constexpr uint32_t back = 7;
  uint32_t n = 0;
  const char* end = argv[2] + std::string(argv[2]).size();
  const auto parsed = std::from_chars(argv[2], end, n);
  if (parsed.ec != std::errc{} || parsed.ptr != end || !n || n > UINT32_MAX - back) return 2;
  pads = (uint32_t)strtoul(argv[3], nullptr, 16); const uint32_t quit = (uint32_t)strtoul(argv[4], nullptr, 16); canvas = (uint32_t)strtoul(argv[5], nullptr, 16);
  os::print = keep; gfx::sink = draw;
  std::vector<Hash> truth; uint64_t different = 0, compared = 0;
  for (int pass = 0; pass < 2; ++pass) {
    out.clear();
    if (!os::boot(argv[1], options)) { puts("could not start"); return 2; }
    os::set_pad(0, {os::PadKind::GameCube, os::PAD_A | os::PAD_ZR | os::PAD_PLUS, 1, -0.5f, 0, 1, 0.5f, 1});
    os::set_pad(1, {os::PadKind::Pro, os::PAD_B | os::PAD_MINUS, 0.25f, 0, -0.75f, 0});
    os::set_pad(2, {os::PadKind::GamePad, os::PAD_X | os::PAD_L});
    while (out.find(" bad\n") == std::string::npos) { sched::run(sched::now() + 1000000); if (sched::now() > sched::TICKS_PER_SECOND * 600) { fputs(out.c_str(), stdout); puts("BAD never finished"); return 1; } }
    const uint64_t start = sched::now();
    if (!pass) { for (uint32_t f = 0; f < n; ++f) truth.push_back(play(start, f, script(f, 0), script(f, 1))); }
    // Include the delayed confirmations for the last seven frames.
    else for (uint32_t f = 0; f < n + back; ++f) {
      const uint32_t from = f < back ? 0 : f - back;
      if (f && !state::load(from)) { puts("BAD no save"); return 1; }
      for (uint32_t k = from; k <= f; ++k) {
        const bool known = k == from && f >= back;
        state::save(k);
        const Hash h = play(start, k, script(k, 0), script(k, 1) ^ (known ? 0 : 0x5A5 + k));
        if (known) { ++compared; if (!(h == truth[k])) ++different; }
      }
    }
    if (hashes) { fputs(out.c_str(), stdout); for (const Hash& h : truth) printf("%016llX %016llX\n", (unsigned long long)h.m, (unsigned long long)h.t); return 0; }
  }
  // Everything is final now. Kept twice, so files the game deletes in between must go from the folder too
  if (options.saves && (!disk::pending() || !disk::store(problem) || disk::pending())) { printf("BAD saves not kept: %s\n", problem.c_str()); return 1; }
  os::wr32(quit, 1);
  uint32_t code = 0;
  for (int i = 0; i < 1000 && !os::finished(&code); ++i) sched::run(sched::now() + 1000000);
  if (!hpad_reconnect(canvas)) { puts("BAD GameCube reconnect edges"); return 1; }
  if (options.saves && !disk::store(problem)) { printf("BAD saves not kept: %s\n", problem.c_str()); return 1; }
  if (options.saves) {
    // A later boot without a save folder must detach the old destination.
    // Check two flush counts without ever attempting a write on failure.
    if (!os::boot(argv[1], {}) || disk::pending()) { puts("BAD save folder survived restart"); return 1; }
    ppc::Context scratch{};
    disk::flushed(scratch, disk::ROOT);
    if (disk::pending()) { puts("BAD guest flush touched the previous save session"); return 1; }
    puts("ok save folder detached on restart");
  }
  fputs(out.c_str(), stdout);
  const bool pass = compared == n && different == 0;
  printf("%s ended with code %u\n%s going back 7 frames: %llu compared, %llu different\n",
         code == 7 ? "ok" : "BAD", code, pass ? "ok" : "BAD",
         (unsigned long long)compared, (unsigned long long)different);
  return code != 7 || !pass || out.find("BAD") != std::string::npos;
}
