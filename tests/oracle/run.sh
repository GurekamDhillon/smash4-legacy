#!/bin/sh
# Compares the instructions listed by make_cases.py with Dolphin's interpreter.
#     tests/oracle/run.sh <dolphin source folder> [rounds]
# Linux/WSL. Defaults to clang++, python3 and libfmt-dev. Set CXX=g++ and
# ORACLE_FMT_INCLUDE=/path/to/fmt/include for GCC with header-only fmt.
set -eu
rounds=${2:-400}
case "$rounds" in ''|0*|*[!0-9]*) echo "Expected positive rounds" >&2; exit 2;; esac
if [ "${#rounds}" -gt 9 ]; then echo "Too many rounds" >&2; exit 2; fi
here=$(cd "$(dirname "$0")" && pwd); root=$here/../..; dolphin=$(cd "$1" && pwd)/Source/Core
mkdir -p "$root/build/oracle"
b=$(mktemp -d "$root/build/oracle/trial-XXXXXXXX")
mkdir -p "$b/shim/Core/PowerPC/Interpreter"
echo "Working directory: $b"
cxx=${CXX:-clang++}
oracle_cxx=${ORACLE_CXX:-$cxx}
python3 "$here/prepare_shim.py" "$dolphin" "$here" "$b/shim"
python3 "$here/make_cases.py" "$b/cases.rpx" "$b/cases.inc" "$b/programs.inc"
python3 "$root/recomp/recomp.py" "$b/cases.rpx" "$b/gen" --jobs 1 > "$b/recomp.log" || { cat "$b/recomp.log"; exit 1; }
flags="-O2 -march=x86-64-v3 -ffp-contract=off -fno-strict-aliasing"
i=$dolphin/Core/PowerPC/Interpreter
set --
if [ -n "${ORACLE_FMT_INCLUDE:-}" ]; then
  test -f "$ORACLE_FMT_INCLUDE/fmt/format.h"
  set -- -DFMT_HEADER_ONLY "-I$ORACLE_FMT_INCLUDE"
fi
for f in "$here/oracle.cpp" $i/Interpreter_Tables.cpp $i/Interpreter_Integer.cpp $i/Interpreter_LoadStore.cpp $i/Interpreter_FloatingPoint.cpp \
         $i/Interpreter_Paired.cpp $i/Interpreter_LoadStorePaired.cpp $i/Interpreter_SystemRegisters.cpp $i/Interpreter_Branch.cpp \
         $dolphin/Core/PowerPC/ConditionRegister.cpp $dolphin/Common/FloatUtils.cpp; do
  "$oracle_cxx" -std=c++2b $flags -w "$@" -I"$b/shim" -I"$here/shim" -I"$here" -I"$dolphin" -c "$f" -o "$b/$(basename "$f" .cpp).o"
done
for f in "$b"/gen/*.cpp "$root/runtime/ppc/ppc_runtime.cpp" "$here/instruction_test.cpp"; do
  "$cxx" -std=c++20 $flags -Wno-unused-label -I"$root/runtime/ppc" -I"$b/gen" -I"$b" -I"$here" -c "$f" -o "$b/$(basename "$f" .cpp).o"
done
set --
if [ -z "${ORACLE_FMT_INCLUDE:-}" ]; then set -- -lfmt; fi
"$cxx" "$b"/*.o "$@" -o "$b/test"
"$b/test" "$rounds"
