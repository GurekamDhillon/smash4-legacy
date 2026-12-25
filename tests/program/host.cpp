// Runs the recompiled test program: loads its memory, answers its two imports, prints what it prints.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ppc.h"
#include "game.h"
#include <cstdio>
#include <cstdlib>
#include <string>
#include <sys/mman.h>
#include <unordered_map>
#include <vector>
extern ppc::Fn imports[];
static std::unordered_map<uint32_t, ppc::Fn> table;
namespace ppc {
void fatal(Context& c, const char* what, uint32_t a) { fprintf(stderr, "STOPPED: %s %08X (lr %08X)\n", what, a, c.lr); exit(3); }
void set_function(uint32_t a, Fn f) { table[a] = f; }
Fn lookup(uint32_t a) { auto i = table.find(a); return i == table.end() ? nullptr : i->second; }
void call(Context& c, uint8_t* m, uint32_t a) { Fn f = lookup(a); if (!f) fatal(c, "call to unknown code", a); f(c, m); }
void loop_poll(Context&) {}
uint32_t spr_read(Context& c, uint32_t n) { fatal(c, "special register", n); }
void spr_write(Context& c, uint32_t n, uint32_t) { fatal(c, "special register", n); }
uint8_t* region(uint32_t, uint32_t, bool) { return nullptr; }
}
static void put(ppc::Context& c, uint8_t*) { printf("%08X\n", c.r[3]); }
int main(int, char** argv) {
  auto* m = (uint8_t*)mmap(nullptr, ppc::RAM_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
  FILE* f = fopen(argv[1], "rb"); char magic[4]; if (!f || fread(magic, 1, 4, f) != 4) return 2;
  uint32_t h[3];
  while (fread(h, 4, 3, f) == 3) { for (auto& x : h) x = __builtin_bswap32(x); if (h[2] && fread(m + h[0], 1, h[2], f) != h[2]) return 2; }
  fclose(f);
  game::register_functions();
  static ppc::Context c{};
  for (uint32_t i = 0; i < game::import_count; ++i) {
    const std::string n = game::import_list[i].name;
    if (n == "put") { imports[i] = put; ppc::set_function(game::import_list[i].addr, put); }
    else if (n == "shared_value") ppc::st32(c, m, game::import_list[i].addr, 0x1234);
    else { fprintf(stderr, "unknown import %s\n", n.c_str()); return 2; }
  }
  c.r[1] = 0x40000000; c.lr = 0xFFFFFFF0;
  ppc::call(c, m, game::entry);
  if (c.r[1] != 0x40000000) { fprintf(stderr, "stack not restored\n"); return 4; }
}
