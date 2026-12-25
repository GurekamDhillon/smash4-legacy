#!/bin/sh
# System functions: threads, locks, alarms, time, memory and messages. Linux, or WSL on Windows.
#     tests/os/run.sh [frames]
# Printf and the calendar are compared with a real PowerPC C library in qemu; the rest checks itself.
set -eu
here=$(cd "$(dirname "$0")" && pwd); root=$here/../..; b=$root/build/os; rm -rf "$b"; mkdir -p "$b"; n=${1:-1000}
flags="-O2 -ffp-contract=off -fno-strict-aliasing -Wno-unused-label -I$root/runtime/ppc"
run="$root/runtime/ppc/ppc_runtime.cpp $root/runtime/ppc/dispatch.cpp $root/runtime/sched/scheduler.cpp $root/runtime/sched/sync.cpp $root/runtime/state/save.cpp $root/runtime/platform/pages.cpp $root/runtime/os/os.cpp $root/runtime/os/threads.cpp $root/runtime/os/memory.cpp $root/runtime/os/system.cpp $root/runtime/sched/fiber_switch.S"
gcc="powerpc-linux-gnu-gcc -mcpu=750 -mhard-float -fno-pic -fno-pie -fno-stack-protector -fno-jump-tables -fno-asynchronous-unwind-tables -ffp-contract=fast -fno-builtin -w -D_GNU_SOURCE"
$gcc -O2 -DLINUX -static -no-pie "$here/guest.c" -o "$b/linux"
qemu-ppc "$b/linux" > "$b/expected.txt"
python3 "$here/imports.py" "$here/guest.c" > "$b/imports.S"
for level in -O2 -O0; do
  $gcc $level -ffreestanding -nostdlib -msdata=none -static -no-pie -Wl,--emit-relocs,--build-id=none -T "$here/../program/link.ld" -Wl,-e,entry \
    "$here/guest.c" "$b/imports.S" "$(powerpc-linux-gnu-gcc -mcpu=750 -print-libgcc-file-name)" -o "$b/guest.elf"
  at=$(powerpc-linux-gnu-nm "$b/guest.elf" | awk '$3=="pads"{p=$1} $3=="quit"{q=$1} $3=="canvas"{c=$1} END{print p, q, c}')
  python3 "$here/../program/to_rpx.py" "$b/guest.elf" "$b/guest.rpx"
  g=$b/gen$level
  python3 "$root/recomp/recomp.py" "$b/guest.rpx" "$g" > "$b/recomp.log" || { cat "$b/recomp.log"; exit 1; }
  clang++ -std=c++20 -march=x86-64-v3 $flags -DS4_CHECK_RETURNS -I"$g" $run "$g"/*.cpp "$here/host.cpp" -o "$g/run"
  "$g/run" "$g/image.bin" "$n" $at > "$g/output.txt" || { grep -v '^[-0-9]' "$g/output.txt" | tail -20; exit 1; }
  sed '/^== console only/,$d' "$g/output.txt" > "$g/first.txt"
  cmp "$b/expected.txt" "$g/first.txt"
  if grep BAD "$g/output.txt"; then exit 1; fi
  [ $level = -O2 ] && at2=$at
  echo "PASS $level: $(wc -l < "$b/expected.txt") lines as on PowerPC Linux"; sed '1,/^== console only/d' "$g/output.txt"
done
g=$b/gen-O2
"$g/run" "$g/image.bin" "$n" $at2 hashes > "$b/a.txt"
if command -v aarch64-linux-gnu-g++ > /dev/null && command -v qemu-aarch64 > /dev/null; then
  clang++ --target=aarch64-linux-gnu -std=c++20 $flags -static -I"$g" $run "$g"/*.cpp "$here/host.cpp" -o "$b/run-arm"
  qemu-aarch64 "$b/run-arm" "$g/image.bin" "$n" $at2 hashes > "$b/arm.txt"
  cmp "$b/a.txt" "$b/arm.txt" && echo "PASS: ARM64 (qemu) prints the same and has the same hash on $n frames"
fi
if command -v x86_64-w64-mingw32-g++-posix > /dev/null && command -v wine > /dev/null; then
  x86_64-w64-mingw32-g++-posix -std=c++20 -march=x86-64-v3 $flags -D__USE_MINGW_ANSI_STDIO=1 -static -I"$g" $run "$g"/*.cpp "$here/host.cpp" -o "$b/run.exe"
  mkdir -p "$b/wine"
  env -i PATH="$PATH" HOME="$b/wine" WINEDEBUG=-all WINEPREFIX="$b/wine/p" wine "$b/run.exe" "$g/image.bin" "$n" $at2 hashes 2>/dev/null | tr -d '\r' > "$b/win.txt"
  cmp "$b/a.txt" "$b/win.txt" && echo "PASS: Windows (Wine) prints the same and has the same hash on $n frames"
fi
