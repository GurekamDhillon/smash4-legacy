#!/bin/sh
# Scheduler, locks and save states. Linux, or WSL on Windows.
#     tests/sched/run.sh [frames]
# Also runs the Windows build in Wine and the ARM build in qemu if the tools are there, and checks that all
# of them give the same hash on every frame.
set -eu
here=$(cd "$(dirname "$0")" && pwd); root=$here/../..; b=$root/build/sched; rm -rf "$b"; mkdir -p "$b"; n=${1:-10000}
flags="-O3 -ffp-contract=off -fno-strict-aliasing -Wno-unused-label -I$root/runtime/ppc -I$b/gen"
run="$root/runtime/ppc/ppc_runtime.cpp $root/runtime/ppc/dispatch.cpp $root/runtime/sched/scheduler.cpp $root/runtime/sched/sync.cpp $root/runtime/state/save.cpp $root/runtime/platform/pages.cpp"
gcc="powerpc-linux-gnu-gcc -mcpu=750 -mhard-float -fno-pic -fno-pie -fno-stack-protector -fno-jump-tables -fno-asynchronous-unwind-tables -ffp-contract=fast -ffreestanding -nostdlib -msdata=none -static -no-pie -w"
{ for s in $(python3 "$here/imports.py" "$here/game.c"); do
    printf '  .section .fimport_testlib, "ax", @progbits\n  .globl %s\n  .type %s, @function\n%s: .space 8\n  .size %s, 8\n' $s $s $s $s; done
  echo '  .section .note.GNU-stack, "", @progbits'; } > "$b/imports.S"
$gcc -O2 -Wl,--emit-relocs,--build-id=none -T "$here/../program/link.ld" -Wl,-e,entry "$here/game.c" "$here/../program/guest_asm.S" "$b/imports.S" "$(powerpc-linux-gnu-gcc -mcpu=750 -print-libgcc-file-name)" -o "$b/game.elf"
pads=$(powerpc-linux-gnu-nm "$b/game.elf" | awk '$3=="pads"{print $1}')
done_at=$(powerpc-linux-gnu-nm "$b/game.elf" | awk '$3=="frame_done"{print $1}')
python3 "$here/../program/to_rpx.py" "$b/game.elf" "$b/game.rpx"
python3 "$root/recomp/recomp.py" "$b/game.rpx" "$b/gen" > "$b/recomp.log" || { cat "$b/recomp.log"; exit 1; }

x86="clang++ -std=c++20 -march=x86-64-v3 $flags"
$x86 $run "$root/runtime/sched/fiber_switch.S" "$here/rules_test.cpp" -o "$b/rules"
$x86 $run "$root/runtime/sched/fiber_switch.S" "$b"/gen/*.cpp "$here/game_test.cpp" -o "$b/game"
echo "== rules"; "$b/rules"
echo "== two runs"
"$b/game" "$b/gen/image.bin" hashes 2000 "$pads" "$done_at" > "$b/a.txt"
"$b/game" "$b/gen/image.bin" hashes 2000 "$pads" "$done_at" > "$b/b.txt"
test "$(wc -l < "$b/a.txt")" -eq 2000
cmp "$b/a.txt" "$b/b.txt"
echo "PASS: 2000 frames, same hashes"
echo "== wrong inputs must be refused"
python3 - "$b/gen/image.bin" "$b" <<'EOF'
import pathlib, sys
data, folder = pathlib.Path(sys.argv[1]).read_bytes(), pathlib.Path(sys.argv[2])
(folder / "wrong-signature.bin").write_bytes(b"XXXX" + data[4:])
(folder / "cut.bin").write_bytes(data[:-5])
(folder / "cut-header.bin").write_bytes(data + b"\0\0\0")
(folder / "empty.bin").write_bytes(data[:4])
EOF
refused() { what=$1; shift; if "$@" > /dev/null 2> "$b/refused.txt"; then echo "BAD: accepted $what"; exit 1; fi; echo "refused $what: $(cat "$b/refused.txt")"; }
for k in wrong-signature cut cut-header empty; do refused "$k" "$b/game" "$b/$k.bin" rollback 15 "$pads" "$done_at"; done
refused "a controller address nobody reads" "$b/game" "$b/gen/image.bin" rollback 15 1F800000 "$done_at"
refused "a second controller nobody reads" "$b/game" "$b/gen/image.bin" rollback 15 "$(printf %X $((0x$pads + 4)))" "$done_at"
refused "a wrong frame counter" "$b/game" "$b/gen/image.bin" rollback 15 "$pads" "$pads"
echo PASS
echo "== rollback"; "$b/game" "$b/gen/image.bin" rollback "$n" "$pads" "$done_at"
if command -v aarch64-linux-gnu-g++ > /dev/null && command -v qemu-aarch64 > /dev/null; then
  arm="clang++ --target=aarch64-linux-gnu -std=c++20 $flags -static"
  $arm $run "$root/runtime/sched/fiber_switch.S" "$here/rules_test.cpp" -o "$b/rules-arm"
  $arm $run "$root/runtime/sched/fiber_switch.S" "$b"/gen/*.cpp "$here/game_test.cpp" -o "$b/game-arm"
  echo "== ARM64, in qemu"; qemu-aarch64 "$b/rules-arm"
  qemu-aarch64 "$b/game-arm" "$b/gen/image.bin" hashes 2000 "$pads" "$done_at" > "$b/arm.txt"
  cmp "$b/a.txt" "$b/arm.txt"
  echo "PASS: 2000 frames, same hashes as x86"
fi
if command -v x86_64-w64-mingw32-g++-posix > /dev/null && command -v wine > /dev/null; then
  win="x86_64-w64-mingw32-g++-posix -std=c++20 -march=x86-64-v3 $flags -static"
  $win $run "$root/runtime/sched/fiber_switch.S" "$here/rules_test.cpp" -o "$b/rules.exe"
  $win $run "$root/runtime/sched/fiber_switch.S" "$b"/gen/*.cpp "$here/game_test.cpp" -o "$b/game.exe"
  mkdir -p "$b/wine"   # Wine fails to start with some of the outer shell's memory settings, so it gets a clean set
  w="env -i PATH=$PATH HOME=$b/wine WINEDEBUG=-all WINEPREFIX=$b/wine/p wine"
  echo "== Windows build, in Wine"; $w "$b/rules.exe"
  $w "$b/game.exe" "$b/gen/image.bin" hashes 2000 "$pads" "$done_at" > "$b/win-raw.txt"
  tr -d '\r' < "$b/win-raw.txt" > "$b/win.txt"
  cmp "$b/a.txt" "$b/win.txt"
  echo "PASS: 2000 frames, same hashes as Linux"
fi
