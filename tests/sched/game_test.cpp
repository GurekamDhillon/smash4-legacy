// Runs the tiny game through the scheduler.
//     game_test <image.bin> hashes N pads_hex done_hex   prints a hash of every frame
//     game_test <image.bin> rollback N pads_hex done_hex   one run straight, then one that guesses the controllers wrong for
//                                      7 frames, goes back and plays them again, on every single frame
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../runtime/ppc/image.h"
#include "../../runtime/sched/sync.h"
#include "../../runtime/state/save.h"
#include "game.h"
#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
extern ppc::Fn imports[];
using ppc::Context;
static uint32_t pads_at, done_at;
static uint64_t start_tick;
constexpr uint32_t FRAME_KEY = 3, BOOT = 0x0FFFF000;

#define SYS(name) static void name(Context& c, uint8_t*)
SYS(s_make_thread) { sched::create(c.r[3], c.r[4], c.r[5], 0, c.r[6], (int)c.r[7], c.r[8]); sched::resume(c.r[3]); }
SYS(s_join_thread) { uint32_t v = 0; sched::join(c.r[3], &v); c.r[3] = v; }
SYS(s_end_thread) { sched::exit(c.r[3]); }
SYS(s_wait_frame) { sched::wait(FRAME_KEY); }
SYS(s_sleep_ticks) { sched::sleep(c.r[3]); }
SYS(s_my_core) { c.r[3] = c.core; }
SYS(s_init_lock) { guest_sync::mutex_init(c.r[3]); }
SYS(s_lock) { guest_sync::mutex_lock(c.r[3]); }
SYS(s_unlock) { guest_sync::mutex_unlock(c.r[3]); }
SYS(s_init_queue) { guest_sync::queue_init(c.r[3], c.r[4], c.r[5]); }
SYS(s_send) { guest_sync::queue_send(c.r[3], {{c.r[4], c.r[5], 0, 0}}, true, false); }
SYS(s_receive) { const uint32_t out = c.r[4]; guest_sync::Message m; guest_sync::queue_receive(c.r[3], m, true); ppc::st32(c, ppc::g_memory, out, m.v[1]); c.r[3] = m.v[0]; }
SYS(s_init_sem) { guest_sync::semaphore_init(c.r[3], (int32_t)c.r[4]); }
SYS(s_sem_wait) { guest_sync::semaphore_wait(c.r[3]); }
SYS(s_sem_signal) { guest_sync::semaphore_signal(c.r[3]); }
SYS(s_init_event) { guest_sync::event_init(c.r[3], false, c.r[4]); }
SYS(s_signal) { guest_sync::event_signal(c.r[3]); }
SYS(s_wait_event) { c.r[3] = guest_sync::event_wait(c.r[3], c.r[4]); }
SYS(s_init_cond) { guest_sync::cond_init(c.r[3]); }
SYS(s_cond_wait) { guest_sync::cond_wait(c.r[3], c.r[4]); }
SYS(s_cond_signal) { guest_sync::cond_signal(c.r[3]); }
static const struct { const char* name; ppc::Fn fn; } system_calls[] = {
#define S(n) {#n, s_##n}
  S(make_thread), S(join_thread), S(end_thread), S(wait_frame), S(sleep_ticks), S(my_core), S(init_lock), S(lock), S(unlock), S(init_queue), S(send),
  S(receive), S(init_sem), S(sem_wait), S(sem_signal), S(init_event), S(signal), S(wait_event), S(init_cond), S(cond_wait), S(cond_signal)};

static void boot(const char* path) {
  if (!state::init()) { puts("not enough memory"); exit(2); }
  if (const char* wrong = ppc::load_image(path)) { fprintf(stderr, "%s\n", wrong); exit(2); }
  game::register_functions();
  for (uint32_t i = 0; i < game::import_count; ++i) {
    bool found = false;
    for (auto& k : system_calls) if (!strcmp(k.name, game::import_list[i].name)) { imports[i] = k.fn; ppc::set_function(game::import_list[i].addr, k.fn); found = true; }
    if (!found) { printf("no system call named %s\n", game::import_list[i].name); exit(2); }
  }
  sched::create(BOOT, game::entry, 0, 0, 0x1F000000, 16, 2);
  sched::resume(BOOT);
  // Startup includes a long initialization loop. A wake before wait_frame is lost.
  while (!sched::waiting(FRAME_KEY)) {
    if (sched::now() >= sched::TICKS_PER_SECOND) { puts("no initial frame wait"); exit(1); }
    sched::run(sched::now() + 1);
  }
  start_tick = sched::now();
}
static uint64_t frame_end(uint64_t n) { return n * sched::TICKS_PER_SECOND * 1001 / 60000; }   // 59.94 a second
static uint32_t script(uint32_t frame, uint32_t player) {   // held for a while, as people do
  uint32_t v = (frame / 6 + 1) * 2654435761u ^ (player + 1) * 40503u * (frame / 9 + 7);
  v ^= v >> 15; v *= 0x2C1B3C6Du; v ^= v >> 12;
  return (v & 255) | ((v >> 9 & 3) == 0 ? 0x100 : 0) | ((v >> 13 & 1) ? 0x200 : 0);
}
static void play(uint64_t frame, uint32_t p0, uint32_t p1) {
  static Context h{};
  ppc::st32(h, ppc::g_memory, pads_at, p0); ppc::st32(h, ppc::g_memory, pads_at + 4, p1);
  if (sched::wake(FRAME_KEY) != 1) { puts("missing frame waiter"); exit(1); }
  sched::run(start_tick + frame_end(frame + 1));
  const uint32_t done = ppc::ld32(h, ppc::g_memory, done_at);
  if (done != frame + 1) {
    fprintf(stderr, "expected completed frame %llu, guest reports %u\n", (unsigned long long)frame + 1, done);
    exit(1);
  }
}
struct Hash { uint64_t memory, threads; bool operator==(const Hash&) const = default; };
static Hash hash() { return {state::hash_memory(), sched::hash()}; }
// Proof that the controllers reach the game. Plays the same frames twice; the second time one player's controller
// changes on the last frame only. Then both runs get the same, empty controllers in memory. If the hashes still
// match, nothing but the controller words differed: the game never looked at them.
static bool input_matters(const char* path, uint32_t player) {
  static Context h{};
  constexpr uint32_t FRAMES = 3;
  Hash end[2];
  for (uint32_t changed = 0; changed < 2; ++changed) {
    boot(path);
    for (uint32_t f = 0; f < FRAMES; ++f) {
      const uint32_t flip = changed && f == FRAMES - 1 ? 0x40 : 0;       // the stick, a quarter of its range
      play(f, script(f, 0) ^ (player == 0 ? flip : 0), script(f, 1) ^ (player == 1 ? flip : 0));
    }
    ppc::st32(h, ppc::g_memory, pads_at, 0); ppc::st32(h, ppc::g_memory, pads_at + 4, 0);
    end[changed] = hash();
  }
  return end[0].memory != end[1].memory;
}
static double ms(std::chrono::steady_clock::time_point a) { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count(); }

static bool number(const char* text, uint32_t& value, int base) {
  const char* end = text + strlen(text);
  auto result = std::from_chars(text, end, value, base);
  return result.ec == std::errc{} && result.ptr == end && value != 0;
}

int main(int argc, char** argv) {
  constexpr uint32_t BACK = 7;
  uint32_t n;
  if (argc != 6 || (strcmp(argv[2], "hashes") && strcmp(argv[2], "rollback")) ||
      !number(argv[3], n, 10) || n > UINT32_MAX - BACK ||
      !number(argv[4], pads_at, 16) || !number(argv[5], done_at, 16)) {
    fputs("expected image.bin hashes|rollback frames pads_hex frame_done_hex\n", stderr);
    return 2;
  }
  for (uint32_t player = 0; player < 2; ++player)
    if (!input_matters(argv[1], player)) { fprintf(stderr, "player %u's controller does not change the game: wrong address?\n", player + 1); return 1; }
  boot(argv[1]);
  if (!strcmp(argv[2], "hashes")) {
    for (uint32_t f = 0; f < n; ++f) { play(f, script(f, 0), script(f, 1)); const Hash h = hash(); printf("%u %016llX %016llX\n", f, (unsigned long long)h.memory, (unsigned long long)h.threads); }
    fprintf(stderr, "%llu thread switches\n", (unsigned long long)sched::state().switches);
    return 0;
  }
  std::vector<Hash> truth;
  for (uint32_t f = 0; f < n; ++f) { play(f, script(f, 0), script(f, 1)); truth.push_back(hash()); }
  const uint64_t switches = sched::state().switches;
  boot(argv[1]);
  uint64_t different = 0, guessed_wrong = 0, compared = 0, pages = 0, most_pages = 0, stack = 0;
  std::vector<double> times;
  // At frame f the true controllers are known only up to f - BACK. Player 2 after that is a guess.
  // Warm up seven guesses before measuring. The final requested frame is
  // confirmed only at f == n - 1 + BACK. Keep the full window on every replay.
  for (uint32_t f = 0; f < n + BACK; ++f) {
    const uint32_t from = f < BACK ? 0 : f - BACK;
    const auto t0 = std::chrono::steady_clock::now();
    if (f && !state::load(from)) { puts("no save to go back to"); return 1; }
    for (uint32_t k = from; k <= f; ++k) {
      const bool known = k == from && f >= BACK;      // this one just arrived
      state::save(k);
      pages += state::stats.pages_saved; most_pages = std::max(most_pages, state::stats.pages_saved); stack = std::max(stack, state::stats.stack_bytes);
      const uint32_t wrong = known ? 0 : 0x300 ^ (k * 37 & 255);
      guessed_wrong += !known;
      play(k, script(k, 0), script(k, 1) ^ wrong);
      if (known) { ++compared; const Hash h = hash(); if (!(h == truth[k])) { if (++different <= 3) printf("frame %u differs: %s\n", k, h.memory == truth[k].memory ? "threads" : "memory"); } }
    }
    if (f >= BACK) times.push_back(ms(t0));
  }
  std::sort(times.begin(), times.end());
  printf("%u frames, back %u on every one with wrong guesses in between: %llu compared, %llu different\n", n, BACK, (unsigned long long)compared, (unsigned long long)different);
  printf("%llu switches in the straight run, %llu frames played on guesses, %.0f pages changed a frame (at most %llu), %llu KB of stacks\n", (unsigned long long)switches,
         (unsigned long long)guessed_wrong, (double)pages / (double)(guessed_wrong + compared), (unsigned long long)most_pages, (unsigned long long)stack / 1024);
  printf("load, 8 saves and 8 frames, with one hash: median %.2f ms, slowest 1%% over %.2f ms\n", times[times.size() / 2], times[times.size() * 99 / 100]);
  const bool pass = compared == n && different == 0;
  puts(pass ? "PASS" : "FAILED");
  return !pass;
}
