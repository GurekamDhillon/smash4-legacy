// Connects the game to our system functions and starts it. SPDX-License-Identifier: GPL-3.0-or-later
#include "os.h"
#include "auto_landing.h"
#include "legacy_dash.h"
#include "../ppc/image.h"
#include "../state/save.h"
#include "../files/content.h"
#include "../files/disk.h"
#include "game.h"
#include <cstdio>
#include <array>
#include <cstdlib>
#include <utility>
#include <vector>
extern ppc::Fn imports[];

namespace os {
static Context host{};                                   // for memory access while no thread runs. Holds nothing
uint32_t rd32(uint32_t a) { return ppc::ld32(host, ppc::g_memory, a); }
void wr32(uint32_t a, uint32_t v) { ppc::st32(host, ppc::g_memory, a, v); }
uint64_t rd64(uint32_t a) { return (uint64_t)rd32(a) << 32 | rd32(a + 4); }
void wr64(uint32_t a, uint64_t v) { wr32(a, (uint32_t)(v >> 32)); wr32(a + 4, (uint32_t)v); }
std::string text(Context& c, uint32_t at) {
  std::string s;
  for (uint32_t i = 0; at && i < 65536; ++i) { const char ch = (char)ppc::ld8(c, ppc::g_memory, at + i); if (!ch) break; s += ch; }
  return s;
}
void stop(Context& c, const char* what) { ppc::fatal(c, what, c.lr); }
uint32_t call_guest(Context& c, uint32_t fn, uint32_t a, uint32_t b, uint32_t d) {
  const uint32_t lr = c.lr, sp = c.r[1];
  c.r[1] = (sp & ~15u) - 16;                             // the function saves its return address above its own frame
  c.r[3] = a; c.r[4] = b; c.r[5] = d; c.lr = NATIVE;
  ppc::call(c, ppc::g_memory, fn);
  c.r[1] = sp; c.lr = lr;
  return c.r[3];
}
uint32_t game_data_end() { return game::data_end; }

static const Module* const modules[] = {&threads_module, &memory_module, &system_module, &files_module, &saves_module, &gx2_module, &vpad_module, &padscore_module, &hpad_module, &proc_ui_module, &sound_module, &mixer_module,
  &act_module, &ac_module, &acp_module, &aoc_module, &fp_module, &ndm_module, &nfp_module, &temp_module, &uds_module, &sockets_module, &curl_module, &olv_module, &boss_module,
  &zlib_module, &dmae_module, &mic_module, &sysapp_module, &misc_module, &h264_module};
static ppc::Fn find(const char* module, const char* name) {
  for (const Module* m : modules)
    if (!std::strcmp(m->name, module)) for (int i = 0; i < m->count; ++i) if (!std::strcmp(m->list[i].name, name)) return m->list[i].fn;
  return nullptr;
}
ppc::Fn function(const char* module, const char* name) { return find(module, name); }
bool written(const char* module, const char* name) { return find(module, name) != nullptr; }
uint32_t native(ppc::Fn fn) {                            // registration order determines the guest address
  static std::vector<ppc::Fn> known;
  size_t i = 0;
  while (i < known.size() && known[i] != fn) ++i;
  const uint32_t at = NATIVE + 16 + (uint32_t)i * 4;
  if (i == known.size()) { known.push_back(fn); ppc::set_function(at, fn); }
  return at;
}
uint32_t variable(const char* name) {
  for (uint32_t i = 0; i < game::import_count; ++i)
    if (game::import_list[i].is_data && !std::strcmp(game::import_list[i].name, name) && !std::strcmp(game::import_list[i].module, "coreinit")) return game::import_list[i].addr;
  return 0;
}

// One small function per import, so a missing one can say its name
template <uint32_t I> static void missing(Context& c, uint8_t*) {
  std::fprintf(stderr, "Not written yet: %s.%s\n", game::import_list[I].module, game::import_list[I].name);
  stop(c, "a system function that is not written yet");
}
constexpr uint32_t MOST_IMPORTS = 1024;
template <uint32_t... I> static constexpr std::array<ppc::Fn, sizeof...(I)> make_missing(std::integer_sequence<uint32_t, I...>) { return {missing<I>...}; }
static constexpr auto not_written = make_missing(std::make_integer_sequence<uint32_t, MOST_IMPORTS>{});

static bool ours(const char* name) {                     // variables that init_system or the game itself fills
  for (const char* k : {"__atexit_cleanup", "__stdio_cleanup", "__cpp_exception_init_ptr", "__cpp_exception_cleanup_ptr", "__gh_FOPEN_MAX", "_iob", "environ"})
    if (!std::strcmp(k, name)) return true;
  return false;
}
int bind() {
  int left = 0;
  if (game::import_count > MOST_IMPORTS) { std::fputs("The game imports more functions than expected\n", stderr); std::exit(1); }
  for (uint32_t i = 0; i < game::import_count; ++i) {
    const game::Import& k = game::import_list[i];
    const ppc::Fn fn = find(k.module, k.name);
    if (k.is_data) { if (fn) wr32(k.addr, native(fn)); else left += !ours(k.name); continue; }
    left += !fn;
    imports[i] = fn ? fn : not_written[i];
    ppc::set_function(k.addr, imports[i]);
  }
  return left;
}

static bool allowed(uint32_t at, uint32_t size) { return at >= disk::BASE + disk::SIZE || (uint64_t)at + size <= disk::BASE; }

static void first_thread(Context& c, uint8_t* m) {       // on core 1, as on the console
  const uint32_t argc = c.r[3], argv = c.r[4];
  if (game::preinit) {                                   // the game may put its own heaps in place of ours
    const uint32_t order[3] = {0, 8, 4};                 // MEM1, foreground, MEM2
    for (int i = 0; i < 3; ++i) wr32(PREINIT_ARGS + i * 4, rd32(BASE_HEAPS + order[i]));
    call_guest(c, game::preinit, PREINIT_ARGS, PREINIT_ARGS + 4, PREINIT_ARGS + 8);
    for (int i = 0; i < 3; ++i) if (const uint32_t h = rd32(PREINIT_ARGS + i * 4)) wr32(BASE_HEAPS + order[i], h);
  }
  c.r[3] = argc; c.r[4] = argv;
  ppc::call(c, m, game::entry);
}

bool boot(const char* image, const Options& options) {
  auto_landing::enabled = false;
  legacy_dash::enabled = false;
  legacy_dash::active = {};
  if (!state::init()) return false;
  content::close();
  if (!options.valid_landing()) { std::fputs("invalid Legacy parameter request\n", stderr); return false; }
  const legacy_dash::Selection movement{.jump = options.legacy_jump_startup, .run = options.legacy_run,
                                        .walk = options.legacy_walk, .traction = options.legacy_traction,
                                        .air_drift = options.legacy_air_drift, .fall_speed = options.legacy_fall_speed,
                                        .gravity = options.legacy_gravity,
                                        .jump_momentum = options.legacy_jump_momentum};
  if (options.legacy_dash && !legacy_dash::active.load(options.legacy_dash, movement)) {
    std::fputs("invalid Legacy dash parameter file\n", stderr);
    return false;
  }
  if (!options.valid_outfits()) { std::fputs("invalid Legacy outfit request\n", stderr); return false; }
  if (const char* wrong = ppc::load_image(image, allowed)) { std::fprintf(stderr, "%s\n", wrong); return false; }
  game::register_functions();
  bind();
  wr64(BASE_TIME, options.start_time);
  init_memory(host);
  init_threads(host);
  init_system(host);
  init_files(host);
  init_gx2(host);
  init_pads(host);
  init_network(host);
  // This host table survives restore. A speculative constructor must never
  // change the addresses exposed by a later, unrelated sound or service call.
  register_sound_callbacks();
  register_online_callbacks();
  std::string problem;
  if ((options.game && !content::open(options.game, problem, options.probe_update_only,
                                     options.partial_archives, options.legacy_outfits)) ||
      (options.saves && !disk::load(host, options.saves, problem, options.read_only_saves))) {
    content::close();
    std::fprintf(stderr, "%s\n", problem.c_str());
    return false;
  }
  const char name[] = "cross_f.rpx";
  wr32(PROGRAM_ARGS, PROGRAM_ARGS + 8);
  for (uint32_t i = 0; i < sizeof name; ++i) ppc::st8(host, ppc::g_memory, PROGRAM_ARGS + 8 + i, (uint8_t)name[i]);
  for (uint32_t k = 0; k < 3; ++k)                       // the main threads of cores 0 and 2 exist but have nothing to do
    if (!make_thread(host, DEFAULT_THREADS + k * THREAD_STEP, native(first_thread), 1, PROGRAM_ARGS, STACKS + (k + 1) * STACK_STEP, game::stack_size, 16, 1u << k)) return false;
  for (uint32_t i = 0; i < sched::state().used; ++i) { Context& c = sched::state().threads[i].c; c.r[13] = game::sda; c.r[2] = game::sda2; }
  auto_landing::enabled = options.legacy_auto_landing;
  legacy_dash::enabled = options.legacy_dash != nullptr;
  sched::resume(DEFAULT_THREADS + THREAD_STEP);
  return true;
}
}  // namespace os
