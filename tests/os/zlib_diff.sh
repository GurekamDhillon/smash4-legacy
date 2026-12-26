#!/bin/sh
# Our zlib125 against the real zlib: random data, settings, damage and splits. No game file is needed.
#     tests/os/zlib_diff.sh <zlib source folder> [rounds]
set -eu
[ $# -ge 1 ] || { echo "zlib_diff.sh <zlib source folder> [rounds]"; exit 2; }
z=$1; n=${2:-3000}; root=$(cd "$(dirname "$0")/../.." && pwd); r=$root/runtime; b=$root/build/zlib; rm -rf "$b"; mkdir -p "$b"
cat > "$b/game.h" <<'EOF'
#pragma once
#include <cstdint>
namespace game {
struct Import { const char* module; const char* name; uint32_t addr; bool is_data; };
extern const uint32_t entry, function_count, import_count, sda, sda2, stack_size, data_end, preinit;
extern const Import import_list[];
void register_functions();
}
EOF
cat > "$b/stub.cpp" <<'EOF'
#include "ppc.h"
#include "game.h"
ppc::Fn imports[1];
namespace game { const uint32_t entry = 0, function_count = 0, import_count = 0, sda = 0, sda2 = 0, stack_size = 0, data_end = 0x10000000, preinit = 0; const Import import_list[] = {{nullptr, nullptr, 0, false}}; void register_functions() {} }
EOF
for f in adler32 crc32 deflate inflate inffast inftrees trees zutil compress uncompr; do clang -O2 -w -c "$z/$f.c" -o "$b/$f.o"; done
clang -O2 -c "$root/third_party/zstd/zstddeclib.c" -o "$b/zstd.o"
clang++ -std=c++20 -march=x86-64-v3 -O2 -ffp-contract=off -fno-strict-aliasing -Wno-unused-label -I"$r/ppc" -I"$b" -I"$z" "$r"/ppc/*.cpp "$r"/sched/*.cpp "$r"/sched/fiber_switch.S "$r"/state/*.cpp "$r"/platform/*.cpp \
  "$r"/os/*.cpp "$r"/gfx/*.cpp "$r"/files/*.cpp "$b/stub.cpp" "$root/tests/os/zlib_diff.cpp" "$b"/*.o -o "$b/run"
"$b/run" "$n"
