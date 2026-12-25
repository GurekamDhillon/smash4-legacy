#!/bin/sh
# Builds analyzer.js for the web page, from the same check_game.cpp.   build_page.sh <zlib source> <zstd source>
# Plain JavaScript instead of WebAssembly, because a page's security rules may refuse WebAssembly.
set -eu
here=$(cd "$(dirname "$0")" && pwd); z=$1; s=$2
t=$(mktemp -d); objs=
for f in "$z"/adler32.c "$z"/crc32.c "$z"/inflate.c "$z"/inffast.c "$z"/inftrees.c "$z"/uncompr.c "$z"/zutil.c "$s"/lib/common/*.c "$s"/lib/decompress/*.c; do
  o=$t/$(basename "$(dirname "$f")")_$(basename "$f" .c).o; emcc -O2 -w -DZSTD_DISABLE_ASM -c "$f" -o "$o"; objs="$objs $o"
done
em++ -std=c++20 -O2 -fexceptions -w -I"$z" -I"$s/lib" "$here/check_game.cpp" $objs \
  -sWASM=0 -sMODULARIZE=1 -sEXPORT_NAME=loadAnalyzer -sENVIRONMENT=web,node -sALLOW_MEMORY_GROWTH=1 -sMAXIMUM_MEMORY=2GB -sINITIAL_MEMORY=64MB \
  -sEXPORTED_FUNCTIONS=_analyze,_malloc,_free -sEXPORTED_RUNTIME_METHODS=UTF8ToString,HEAPU8 --memory-init-file 0 --no-entry -o "$here/page/analyzer.js"
rm -r "$t"
