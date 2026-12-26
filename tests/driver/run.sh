#!/bin/sh
# The frame-by-frame driver, the headless program and the CMake build, with a small made-up game.
# Linux, or WSL on Windows.   tests/driver/run.sh
set -eu
here=$(cd "$(dirname "$0")" && pwd); root=$(cd "$here/../.." && pwd); b=$root/build/driver; rm -rf "$b"; mkdir -p "$b"
gcc="powerpc-linux-gnu-gcc -mcpu=750 -mhard-float -fno-pic -fno-pie -fno-stack-protector -fno-jump-tables -fno-asynchronous-unwind-tables -ffp-contract=fast -fno-builtin -w"
python3 "$here/../os/imports.py" "$here/guest.c" > "$b/imports.S"
$gcc -O2 -ffreestanding -nostdlib -msdata=none -static -no-pie -Wl,--emit-relocs,--build-id=none -T "$here/../program/link.ld" -Wl,-e,entry \
  "$here/guest.c" "$b/imports.S" "$(powerpc-linux-gnu-gcc -mcpu=750 -print-libgcc-file-name)" -o "$b/guest.elf"
python3 "$here/../program/to_rpx.py" "$b/guest.elf" "$b/guest.rpx"
python3 "$root/recomp/recomp.py" "$b/guest.rpx" "$b/gen" > "$b/recomp.log" || { cat "$b/recomp.log"; exit 1; }
printf '# comment\ns4 input script 1\n0 1 gamecube none 0 0 0 0 0 0\n0 2 pro b+zl 0 0 0 0 50 0 # holds\n120 1 gamecube a+up -100 0 0 0 0 0\n130 1 gamecube none 0 0 0 0 0 0\n' > "$b/script.txt"
sed 's/$/\r/; s/ # holds//' "$b/script.txt" | grep -v '^#' > "$b/script-crlf.txt"

cmake -S "$root" -B "$b/out" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DS4_GENERATED="$b/gen" -DS4_CHECK_RETURNS=ON -DS4_REVISION=test > "$b/cmake.log"
cmake --build "$b/out" > "$b/build.log" || { tail -30 "$b/build.log"; exit 1; }
r=$root/runtime
clang++ -std=c++20 -O2 -march=x86-64-v3 -ffp-contract=off -fno-strict-aliasing -Wno-unused-label -I"$r/ppc" -I"$b/gen" "$b"/gen/*.cpp "$r"/ppc/*.cpp "$r"/sched/*.cpp "$r"/sched/fiber_switch.S \
  "$r"/state/*.cpp "$r"/platform/*.cpp "$r"/os/*.cpp "$r"/gfx/*.cpp "$r"/files/*.cpp "$r"/driver/driver.cpp "$r"/driver/script.cpp "$here/test.cpp" "$b/out/libzstd_reader.a" -o "$b/test"
"$b/test" "$b/gen/image.bin" "$b/script.txt"
echo "PASS: driver"

h=$b/out/headless
log() { out=$1; shift; "$h" --image "$b/gen/image.bin" --frames 600 --log "$b/$out" "$@" 2> "$b/$out.err"; }
log a.txt --script "$b/script.txt"; log b.txt --script "$b/script.txt"
cmp "$b/a.txt" "$b/b.txt"; [ "$(grep -c '^[0-9]' "$b/a.txt")" = 600 ] && [ "$(tail -1 "$b/a.txt")" = complete ]
log crlf.txt --script "$b/script-crlf.txt"; cmp "$b/a.txt" "$b/crlf.txt"
log back.txt --script "$b/script.txt" --check-restore 7; grep -qx "restores 85 different 0" "$b/back.txt"
grep '^[0-9]' "$b/a.txt" > "$b/x"; grep '^[0-9]' "$b/back.txt" | cmp - "$b/x"
log late.txt --script "$b/script.txt" --from 500; tail -101 "$b/late.txt" > "$b/y"; tail -101 "$b/a.txt" | cmp - "$b/y"
sed 's/^120 1 gamecube a+up/120 1 gamecube b+up/' "$b/script.txt" > "$b/other.txt"
sed 's/^120 1 gamecube a+up -100/120 1 gamecube a+up -90/' "$b/script.txt" > "$b/other2.txt"
for k in other other2; do log $k.log --script "$b/$k.txt"; first=$(grep '^[0-9]' "$b/$k.log" | diff "$b/x" - | sed -n 2p | cut -d' ' -f2); [ "$first" = 120 ] || { echo "BAD: first difference in frame $first, not 120"; exit 1; }; done
echo "PASS: headless, two runs are the same, and a changed controller shows from its own frame on"
printf 's4 input script 1\n0 1 gamecube plus+a 0 0 0 0 0 0\n' > "$b/end.txt"
if log end.log --script "$b/end.txt"; then echo "BAD: an ended game counts as done"; exit 1; fi
grep -q "the game ended" "$b/end.log"; if grep -q complete "$b/end.log"; then exit 1; fi
for bad in '0 3 pro none 0 0 0 0 0 0' '0 1 pro jump 0 0 0 0 0 0' '0 1 pro none 0 0 0 0 0' '0 1 pro none 101 0 0 0 0 0' '-1 1 pro none 0 0 0 0 0 0' '0 1 wheel none 0 0 0 0 0 0'; do
  printf 's4 input script 1\n%s\n' "$bad" > "$b/bad.txt"; if log bad.log --script "$b/bad.txt"; then echo "BAD: accepted $bad"; exit 1; fi; done
printf 'hello\n' > "$b/bad.txt"; if log bad.log --script "$b/bad.txt"; then exit 1; fi
if log bad.log --script "$b/script.txt" --frames 0; then exit 1; fi
echo "PASS: wrong scripts and arguments are refused"

# The whole way from a .wua, with a made-up one: the update's program must win over the base game's
t=$b/tree; mkdir -p "$t/0005000010144f00_v0/code" "$t/0005000e10144f00_v304/code"
echo old > "$t/0005000010144f00_v0/code/cross_f.rpx"; cp "$b/guest.rpx" "$t/0005000e10144f00_v304/code/cross_f.rpx"
python3 "$here/../os/make_wua.py" "$t" "$b/mi juego ñ.wua" > /dev/null
make() { python3 "$root/tools/build_game.py" --game "$b/mi juego ñ.wua" --folder "$b/whole" --frames 300 "$@" > "$b/whole.txt" 2>&1; }
if make; then echo "BAD: accepted a program that is not the target"; exit 1; fi
grep -q "does not hold update v304" "$b/whole.txt"
make --other-file || { cat "$b/whole.txt"; exit 1; }
grep -qx "Two runs: the same on every frame" "$b/whole/evidence/report.txt" && grep -qx "Result: DONE" "$b/whole/evidence/report.txt"
if make --other-file --script "$b/end.txt"; then echo "BAD: a game that ends early counts as done"; exit 1; fi
grep -qx "Result: NOT DONE" "$b/whole/evidence/report.txt"
python3 - "$root" "$b" <<'EOF'
import pathlib, sys
sys.path.insert(0, sys.argv[1] + "/tools")
from build_game import compare
a, b = pathlib.Path(sys.argv[2], "a.txt"), pathlib.Path(sys.argv[2], "changed.txt")
text = a.read_text()
assert compare(a, a) is None
lines = text.splitlines(True)
at = next(i for i, l in enumerate(lines) if l.startswith("321 "))
f = lines[at].split(); f[3] = "0" * 16
b.write_text("".join(lines[:at] + [" ".join(f) + "\n"] + lines[at + 1:])); assert compare(a, b) == "frame 321 differs first: threads", compare(a, b)
b.write_text("".join(lines[:-1])); assert compare(a, b) and compare(b, b)
EOF
make --clean; [ ! -e "$b/whole/generated" ] && [ -e "$b/mi juego ñ.wua" ] && [ -e "$b/whole/evidence/report.txt" ]
echo "PASS: from a .wua to two equal runs in one command, and every wrong case is reported"

if command -v x86_64-w64-mingw32-g++-posix > /dev/null && command -v wine > /dev/null; then
  x86_64-w64-mingw32-gcc-posix -O2 -c "$root/third_party/zstd/zstddeclib.c" -o "$b/zstd-win.o"
  win="x86_64-w64-mingw32-g++-posix -std=c++20 -march=x86-64-v3 -O2 -ffp-contract=off -fno-strict-aliasing -Wno-unused-label -static -I$r/ppc -I$b/gen"
  $win "$b"/gen/*.cpp "$r"/ppc/*.cpp "$r"/sched/*.cpp "$r"/sched/fiber_switch.S "$r"/state/*.cpp "$r"/platform/*.cpp "$r"/os/*.cpp "$r"/gfx/*.cpp "$r"/files/*.cpp \
    "$r"/driver/*.cpp "$b/zstd-win.o" -lshell32 -o "$b/headless.exe"
  $win "$root/tools/wua_get.cpp" "$r/files/content.cpp" "$b/zstd-win.o" -lshell32 -o "$b/wua_get.exe"
  mkdir -p "$b/wine"; w="env -i PATH=$PATH HOME=$b/wine LC_ALL=C.UTF-8 WINEDEBUG=-all WINEPREFIX=$b/wine/p wine"
  (cd "$b" && $w ./wua_get.exe "mi juego ñ.wua" code/cross_f.rpx got.rpx 2> /dev/null && cmp got.rpx guest.rpx
   $w ./headless.exe --image gen/image.bin --game "mi juego ñ.wua" --script script-crlf.txt --frames 600 --log win.txt 2> /dev/null)
  grep '^[0-9]' "$b/win.txt" | cmp - "$b/x"
  echo "PASS: the Windows build, in Wine, gives the same log and opens names with accents"
fi
