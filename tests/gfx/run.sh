#!/bin/sh
# Compares our picture layouts and chip state with Cemu's own code.   tests/gfx/run.sh <Cemu source folder> [rounds]
# Nothing of Cemu is copied into the repository.
set -eu
here=$(cd "$(dirname "$0")" && pwd); root=$(cd "$here/../.." && pwd); cemu=$(cd "$1" && pwd)/src; r=$root/runtime
rounds=${2:-100000}
case "$rounds" in ''|0*|*[!0-9]*) echo "Expected positive rounds" >&2; exit 2;; esac
if [ "${#rounds}" -gt 9 ]; then echo "Too many rounds" >&2; exit 2; fi
mkdir -p "$root/build/gfx"
b=$(mktemp -d "$root/build/gfx/trial-XXXXXXXX")
mkdir "$b/gen"
echo "Working directory: $b"
cxx=${CXX:-clang++}
cat > "$b/gen/game.h" <<'G'
#pragma once
#include <cstdint>
namespace game { struct Import { const char* module; const char* name; uint32_t addr; bool is_data; };
extern const uint32_t entry, function_count, import_count, sda, sda2, stack_size, data_end, preinit; extern const Import import_list[]; void register_functions(); }
G
cat > "$b/gen/game.cpp" <<'G'
#include "ppc.h"
#include "game.h"
namespace game { const uint32_t entry = 0, function_count = 0, import_count = 0, sda = 0, sda2 = 0, stack_size = 0, data_end = 0x11000000, preinit = 0; const Import import_list[] = {{nullptr, nullptr, 0, false}}; void register_functions() {} }
ppc::Fn imports[1];
G
ref() {
  "$cxx" -std=c++20 -O2 -w -include "$here/shim/shim.h" -I"$here/shim" -I"$cemu" -I"$here" "$@"
}
for f in Cafe/HW/Latte/LatteAddrLib/LatteAddrLib Cafe/HW/Latte/LatteAddrLib/LatteAddrLib_Coord Cafe/OS/libs/gx2/GX2_Surface Cafe/OS/libs/gx2/GX2_State Cafe/OS/libs/gx2/GX2_Texture Cafe/OS/libs/gx2/GX2_RenderTarget; do ref -c "$cemu/$f.cpp" -o "$b/$(basename "$f").o"; done
ref -c "$here/reference.cpp" -o "$b/reference.o"
"${CC:-clang}" -O2 -c "$root/third_party/zstd/zstddeclib.c" -o "$b/zstd.o"
"$cxx" -std=c++20 -g -O2 -march=x86-64-v3 -ffp-contract=off -fno-strict-aliasing -Wno-unused-label -I"$r/ppc" -I"$b/gen" "$r"/ppc/*.cpp "$r"/sched/*.cpp "$r"/sched/fiber_switch.S "$r"/state/*.cpp "$r"/platform/*.cpp "$r"/os/*.cpp "$r"/files/*.cpp "$r"/gfx/*.cpp \
  "$b/gen/game.cpp" "$here/compare.cpp" "$b"/*.o -o "$b/compare"
"$b/compare" "$rounds"
