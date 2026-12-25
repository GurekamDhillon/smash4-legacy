#!/bin/sh
# Compiles a test program for PowerPC, runs it in qemu and through our recompiler, compares the output.
# Linux, or WSL on Windows. Needs clang, python3, gcc-powerpc-linux-gnu and qemu-user.
set -eu
here=$(cd "$(dirname "$0")" && pwd); root=$here/../..; b=$root/build/program; rm -rf "$b"; mkdir -p "$b"
gcc="powerpc-linux-gnu-gcc -mcpu=750 -mhard-float -fno-pic -fno-pie -fno-stack-protector -fno-jump-tables -fno-asynchronous-unwind-tables -ffp-contract=fast -w"
libgcc=$(powerpc-linux-gnu-gcc -mcpu=750 -print-libgcc-file-name)
for level in -O0 -O2 -Os; do
  $gcc $level -static -no-pie "$here/guest.c" "$here/guest_asm.S" -o "$b/linux$level"
  qemu-ppc "$b/linux$level" > "$b/expected$level.txt"
  $gcc $level -DGUEST -ffreestanding -nostdlib -msdata=none -static -no-pie -Wl,--emit-relocs,--build-id=none -T "$here/link.ld" -Wl,-e,entry \
    "$here/guest.c" "$here/guest_asm.S" "$here/imports.S" "$libgcc" -o "$b/guest$level.elf"
  for kind in "" --stripped; do
    g=$b/gen$level$kind
    python3 "$here/to_rpx.py" "$b/guest$level.elf" "$b/guest.rpx" $kind
    python3 "$root/recomp/recomp.py" "$b/guest.rpx" "$g" --words-per-file 700 > "$b/recomp.log" || { cat "$b/recomp.log"; exit 1; }
    clang++ -std=c++20 -O3 -march=x86-64-v3 -ffp-contract=off -fno-strict-aliasing -DS4_CHECK_RETURNS -Wno-unused-label -I"$root/runtime/ppc" -I"$g" \
      "$g"/*.cpp "$root/runtime/ppc/ppc_runtime.cpp" "$here/host.cpp" -o "$g/run"
    "$g/run" "$g/image.bin" > "$g/output.txt"
    cmp "$b/expected$level.txt" "$g/output.txt"
    echo "PASS $level ${kind:-with symbols}: $(wc -l < "$g/output.txt") values identical; $(sed -n 2p "$b/recomp.log")"
  done
done
