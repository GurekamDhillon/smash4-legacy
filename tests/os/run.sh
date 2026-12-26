#!/bin/sh
# System functions. Linux, or WSL on Windows.
#     tests/os/run.sh [frames]
# Set S4_ZLIB_SOURCE to an existing zlib source directory for the independent
# compression comparison. The runtime's own implementation is in misc.cpp.
# sound_guest.c: voices, mixing and the 3 ms clock. screen_guest.c: the screen's clock, display lists and controllers.
# network_guest.c: the account, and everything that finds the console offline. online_guest.c: Miiverse and
# background downloads without a network.
# guest.c: threads, locks, alarms, time, memory and messages. Printf and the calendar are compared with a real
# PowerPC C library in qemu; the rest checks itself. files_guest.c: a made-up .wua and save data.
set -eu
here=$(cd "$(dirname "$0")" && pwd); root=$(cd "$here/../.." && pwd); b=$root/build/os; rm -rf "$b"; mkdir -p "$b"; n=${1:-1000}
flags="-DS4_BLOCKS_KEPT=5 -O2 -ffp-contract=off -fno-strict-aliasing -Wno-unused-label -I$root/runtime/ppc"
r=$root/runtime
run="$r/ppc/ppc_runtime.cpp $r/ppc/dispatch.cpp $r/sched/scheduler.cpp $r/sched/sync.cpp $r/state/save.cpp $r/platform/pages.cpp $r/os/os.cpp $r/os/threads.cpp $r/os/memory.cpp $r/os/system.cpp $r/os/files.cpp $r/os/gx2.cpp $r/os/pads.cpp $r/os/sound.cpp $r/os/network.cpp $r/os/online.cpp $r/os/misc.cpp $r/gfx/surface.cpp $r/files/content.cpp $r/files/disk.cpp $r/sched/fiber_switch.S"
gcc="powerpc-linux-gnu-gcc -mcpu=750 -mhard-float -fno-pic -fno-pie -fno-stack-protector -fno-jump-tables -fno-asynchronous-unwind-tables -ffp-contract=fast -fno-builtin -w -D_GNU_SOURCE"
zstd=$root/third_party/zstd/zstddeclib.c
clang -O2 -c "$zstd" -o "$b/zstd.o"

build() {   # name, source, level: makes $b/<name>/gen and $b/<name>/at
  d=$b/$1; mkdir -p "$d"
  python3 "$here/imports.py" "$here/$2" > "$d/imports.S"
  $gcc $3 -ffreestanding -nostdlib -msdata=none -static -no-pie -Wl,--emit-relocs,--build-id=none -T "$here/../program/link.ld" -Wl,-e,entry \
    "$here/$2" "$d/imports.S" "$(powerpc-linux-gnu-gcc -mcpu=750 -print-libgcc-file-name)" -o "$d/guest.elf"
  powerpc-linux-gnu-nm "$d/guest.elf" | awk '$3=="pads"{p=$1} $3=="quit"{q=$1} $3~/^(canvas|own|list2$)/{c=$1} END{print p, q, c}' > "$d/at"
  python3 "$here/../program/to_rpx.py" "$d/guest.elf" "$d/guest.rpx"
  python3 "$root/recomp/recomp.py" "$d/guest.rpx" "$d/gen" > "$d/recomp.log" || { cat "$d/recomp.log"; exit 1; }
  clang++ -std=c++20 -march=x86-64-v3 $flags -DS4_CHECK_RETURNS -I"$d/gen" $run "$d"/gen/*.cpp "$here/host.cpp" "$b/zstd.o" -o "$d/run"
}
check() {   # name, then more arguments for the host
  d=$b/$1; shift
  "$d/run" "$d/gen/image.bin" "$n" $(cat "$d/at") check "$@" > "$d/output.txt" || { grep -v '^[-0-9]' "$d/output.txt" | tail -20; exit 1; }
  if grep BAD "$d/output.txt"; then exit 1; fi
}

$gcc -O2 -DLINUX -static -no-pie "$here/guest.c" -o "$b/linux"
qemu-ppc "$b/linux" > "$b/expected.txt"
for level in -O0 -O2; do
  build system$level guest.c $level
  check system$level
  d=$b/system$level
  sed '/^== console only/,$d' "$d/output.txt" > "$d/first.txt"
  cmp "$b/expected.txt" "$d/first.txt"
  echo "PASS system $level: $(wc -l < "$b/expected.txt") lines as on PowerPC Linux"; sed '1,/^== console only/d' "$d/output.txt"
done
build sound sound_guest.c -O2
check sound
echo "PASS sound"; cat "$b/sound/output.txt"
build network network_guest.c -O2
check network
echo "PASS accounts and network"; cat "$b/network/output.txt"
build online online_guest.c -O2
check online
echo "PASS Miiverse and background downloads"; cat "$b/online/output.txt"
build compat compat_guest.c -O2
check compat
echo "PASS peripheral and save compatibility"; cat "$b/compat/output.txt"
if [ -n "${S4_ZLIB_SOURCE:-}" ]; then
  sh "$here/zlib_diff.sh" "$S4_ZLIB_SOURCE" "${S4_ZLIB_ROUNDS:-3000}"
fi
build screen screen_guest.c -O2
check screen
echo "PASS screen and controllers"; cat "$b/screen/output.txt"
python3 "$here/make_files.py" "$b/tree"
python3 "$here/make_wua.py" "$b/tree" "$b/game.wua"
build files files_guest.c -O2
for time in first second; do
  check files "$b/game.wua" "$b/saves"
  echo "PASS files, $time time"; cat "$b/files/output.txt"
  left=$(cd "$b/saves" && find . -mindepth 1 | LC_ALL=C sort | tr '\n' ' ')
  [ "$left" = "./80000001 ./80000001/empty ./80000001/folder ./common ./common/system ./common/system/data.bin ./smash4-legacy-saves.txt " ] || { echo "BAD saves folder: $left"; exit 1; }
done
sh "$here/damage.sh" "$b/files/run" "$b/files/gen/image.bin" $(cat "$b/files/at") "$b/game.wua"
mkdir -p "$b/other"; echo mine > "$b/other/photo.txt"
if "$b/files/run" "$b/files/gen/image.bin" 1 $(cat "$b/files/at") check "$b/game.wua" "$b/other" > "$b/other.txt" 2>&1; then echo "BAD: used a folder that is not ours"; exit 1; fi
grep -q "Choose an empty one" "$b/other.txt" && [ "$(ls "$b/other")" = photo.txt ] && [ "$(cat "$b/other/photo.txt")" = mine ] || { echo "BAD: changed a folder that is not ours"; exit 1; }
echo "PASS: a folder with other files in it is refused and left alone"

arm=no; win=no
if command -v aarch64-linux-gnu-g++ > /dev/null && command -v qemu-aarch64 > /dev/null; then arm=yes; clang --target=aarch64-linux-gnu -O2 -c "$zstd" -o "$b/zstd-arm.o"; fi
if command -v x86_64-w64-mingw32-g++-posix > /dev/null && command -v wine > /dev/null; then win=yes; x86_64-w64-mingw32-gcc-posix -O2 -c "$zstd" -o "$b/zstd-win.o"; mkdir -p "$b/wine"; fi
wine_="env -i PATH=$PATH HOME=$b/wine WINEDEBUG=-all WINEPREFIX=$b/wine/p wine"
for k in system-O2 screen sound network online compat files; do
  d=$b/$k; g=$d/gen; at=$(cat "$d/at")
  more() { [ $k = files ] && { rm -rf "$b/saves-$1"; echo "$2$b/game.wua $2$b/saves-$1"; } || true; }
  "$d/run" "$g/image.bin" "$n" $at hashes $(more a "") > "$d/a.txt"
  if [ $arm = yes ]; then
    clang++ --target=aarch64-linux-gnu -std=c++20 $flags -static -I"$g" $run "$g"/*.cpp "$here/host.cpp" "$b/zstd-arm.o" -o "$d/run-arm"
    qemu-aarch64 "$d/run-arm" "$g/image.bin" "$n" $at hashes $(more b "") > "$d/arm.txt"
    cmp "$d/a.txt" "$d/arm.txt"
    echo "PASS $k: ARM64 (qemu) prints the same and has the same hash on $n frames"
  fi
  if [ $win = yes ]; then
    x86_64-w64-mingw32-g++-posix -std=c++20 -march=x86-64-v3 $flags -D__USE_MINGW_ANSI_STDIO=1 -static -I"$g" $run "$g"/*.cpp "$here/host.cpp" "$b/zstd-win.o" -o "$d/run.exe"
    $wine_ "$d/run.exe" "$g/image.bin" "$n" $at hashes $(more c "Z:") > "$d/win-raw.txt"
    tr -d '\r' < "$d/win-raw.txt" > "$d/win.txt"
    cmp "$d/a.txt" "$d/win.txt"
    echo "PASS $k: Windows (Wine) prints the same and has the same hash on $n frames"
  fi
done
