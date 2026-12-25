#!/bin/sh
# Builds Tarea5.exe (Windows) and check_game (Linux).   build.sh <zlib source> <zstd source> <output folder>
set -eu
here=$(cd "$(dirname "$0")" && pwd); z=$1; s=$2; out=$3; t=$(mktemp -d)
python3 "$here/make_table.py" > "$here/table.h"
for k in lin win; do
  if [ $k = win ]; then cc=x86_64-w64-mingw32-gcc-posix; cxx=x86_64-w64-mingw32-g++-posix; name=Tarea5.exe; end="-static -municode -lcomdlg32 -lole32 -lshell32 -luuid -s"; else cc=clang; cxx=clang++; name=check_game; end=; fi
  mkdir -p "$t/$k"
  for f in adler32 crc32 inflate inffast inftrees uncompr zutil; do $cc -O2 -c "$z/$f.c" -o "$t/$k/z_$f.o"; done
  for f in "$s"/lib/common/*.c "$s"/lib/decompress/*.c; do $cc -O2 -DZSTD_DISABLE_ASM -c "$f" -o "$t/$k/s_$(basename "$f" .c).o"; done
  $cxx -std=c++20 -O2 -Wall -Wno-unknown-pragmas -I"$z" -I"$s/lib" "$here/check_game.cpp" "$t/$k"/*.o $end -o "$out/$name"
done
rm -r "$t"
