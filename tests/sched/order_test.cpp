// Writes down every system call of the tiny game, on the way in and on the way out: when, on which core, which thread, and
// all of its registers. tests/sched/order.py builds this, runs it several times and compares the files byte for byte.
//     order_test <image.bin> straight|back|nudge|flip N pads_hex done_hex <out.bin>
// back: goes back 7 frames on every frame after guessing the controllers wrong, and writes only the frames that count.
// nudge, flip: one tick more, or another controller, halfway. The file must then differ from there on.
// SPDX-License-Identifier: GPL-3.0-or-later
#define main frames_main                                 // the workload, its system calls and its controllers
#include "game_test.cpp"
#undef main
#include <iterator>

namespace {
struct Entry { uint32_t frame; uint8_t call, out, core, zero; uint32_t thread, first; uint64_t now, registers; };
static_assert(sizeof(Entry) == 32);
FILE* file = nullptr;
bool writing = false;
uint32_t frame_now = 0;
thread_local char mark;                                  // each host thread has its own
const char* only_one = nullptr;
uint64_t entries, bad;
enum Seen { LockHeld, QueueFull, QueueEmpty, SemaphoreZero, EventLate, EventInTime, Slept, Joined, Condition, Core0, Core1, Core2, SEEN };
const char* const seen_names[] = {"waits for a held lock", "waits on a full queue", "waits on an empty queue", "waits on a semaphore at zero", "event waits that ran out of time",
                                  "event waits that were signalled", "timers", "joins", "condition waits", "calls on core 0", "calls on core 1", "calls on core 2"};
uint64_t seen[SEEN];

uint32_t word(uint32_t at) { static Context h{}; return ppc::ld32(h, ppc::g_memory, at); }
void write_down(unsigned call, bool out, const Context& c) {
  // Every fiber runs on the same host thread, and the one that runs is the one the scheduler says
  if (&mark != only_one || &sched::self().c != &c || c.core > 2) ++bad;
  if (!writing) return;
  uint64_t h = 0xCBF29CE484222325ull;
  const auto* p = reinterpret_cast<const uint8_t*>(&c);
  for (size_t i = 0; i < sizeof c; i += 4) { uint32_t v; memcpy(&v, p + i, 4); h = (h ^ v) * 0x100000001B3ull; h ^= h >> 29; }
  const Entry e{frame_now, (uint8_t)call, out, (uint8_t)c.core, 0, sched::self().handle, c.r[3], sched::now(), h};
  if (fwrite(&e, sizeof e, 1, file) != 1) ++bad;
  ++entries;
}
void count(const char* name, const Context& c, bool out) {
  if (!writing) return;
  auto is = [&](const char* n) { return !strcmp(name, n); };
  if (out) { if (is("wait_event")) ++seen[c.r[3] ? EventInTime : EventLate]; return; }
  if (c.core <= 2) ++seen[Core0 + c.core];
  if (is("lock")) { const uint32_t owner = word(c.r[3] + 0x1C); seen[LockHeld] += owner && owner != sched::self().handle; }
  if (is("send")) seen[QueueFull] += word(c.r[3] + 0x38) >= word(c.r[3] + 0x30);
  if (is("receive")) seen[QueueEmpty] += !word(c.r[3] + 0x38);
  if (is("sleep_ticks")) ++seen[Slept];
  if (is("join_thread")) ++seen[Joined];
  if (is("cond_wait")) ++seen[Condition];
}
template <size_t N> void watched(Context& c, uint8_t* m) {
  const uint32_t object = c.r[3];
  const uint64_t switches = sched::state().switches;
  count(system_calls[N].name, c, false); write_down(N, false, c);
  system_calls[N].fn(c, m);
  if (writing && !strcmp(system_calls[N].name, "sem_wait") && object) seen[SemaphoreZero] += sched::state().switches != switches;
  count(system_calls[N].name, c, true); write_down(N, true, c);
}
template <size_t... N> void watch(std::index_sequence<N...>) {
  static const ppc::Fn all[] = {watched<N>...};
  for (uint32_t i = 0; i < game::import_count; ++i)
    for (size_t k = 0; k < std::size(system_calls); ++k)
      if (!strcmp(system_calls[k].name, game::import_list[i].name)) { imports[i] = all[k]; ppc::set_function(game::import_list[i].addr, all[k]); }
}
// The whole of every thread, not a sum of it
void threads_of(uint32_t frame) {
  for (uint32_t i = 0; i < sched::state().used; ++i) {
    const auto& t = sched::state().threads[i];
    if (t.status == sched::Status::Free) continue;
    const Entry e{frame, 0xFF, (uint8_t)t.status, (uint8_t)t.c.core, 0, t.handle, t.wait_key, t.order, t.deadline};
    if (fwrite(&e, sizeof e, 1, file) != 1 || fwrite(&t.c, sizeof t.c, 1, file) != 1) ++bad;
  }
}
}  // namespace

int main(int argc, char** argv) {
  constexpr uint32_t BACK = 7;
  uint32_t n;
  if (argc != 7 || !number(argv[3], n, 10) || !number(argv[4], pads_at, 16) || !number(argv[5], done_at, 16)) { fputs("see the top of order_test.cpp\n", stderr); return 2; }
  const std::string how = argv[2];
  if (how != "straight" && how != "back" && how != "nudge" && how != "flip") return 2;
  if (!(file = fopen(argv[6], "wb"))) return 2;
  only_one = &mark;
  boot(argv[1]);
  watch(std::make_index_sequence<std::size(system_calls)>());
  auto one = [&](uint32_t f, bool counts, uint32_t wrong) {
    writing = counts; frame_now = f;
    if (how == "nudge" && f == n / 2) ++sched::state().now;
    play(f, script(f, 0) ^ (how == "flip" && f == n / 2 ? 0x40 : 0), script(f, 1) ^ wrong);
    writing = false;
    if (counts && f % 50 == 49) threads_of(f);
  };
  if (how == "back") {
    for (uint32_t f = 0; f < n + BACK; ++f) {
      const uint32_t from = f < BACK ? 0 : f - BACK;
      if (f && !state::load(from)) { puts("no save to go back to"); return 1; }
      for (uint32_t k = from; k <= f; ++k) {
        const bool known = k == from && f >= BACK;
        state::save(k);
        one(k, known, known ? 0 : 0x300 ^ (k * 37 & 255));
      }
    }
  } else for (uint32_t f = 0; f < n; ++f) one(f, true, 0);
  if (fclose(file)) ++bad;
  printf("%llu entries, %llu bad, %zu context bytes\n", (unsigned long long)entries, (unsigned long long)bad, sizeof(Context));
  for (int i = 0; i < SEEN; ++i) printf("%llu %s\n", (unsigned long long)seen[i], seen_names[i]);
  return bad != 0;
}
