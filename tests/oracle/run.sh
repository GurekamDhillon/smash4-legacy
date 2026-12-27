#!/bin/sh
# Compares every translated instruction with Dolphin's interpreter. Linux, or WSL on Windows.
#     tests/oracle/run.sh <dolphin source folder> [rounds]
# Needs clang, python3 and libfmt-dev. Nothing from Dolphin is copied into the repository.
set -eu
here=$(cd "$(dirname "$0")" && pwd); root=$here/../..; dolphin=$(cd "$1" && pwd)/Source/Core
b=$root/build/oracle; rm -rf "$b"; mkdir -p "$b/shim/Core/PowerPC/Interpreter"
python3 "$here/prepare_shim.py" "$dolphin" "$here" "$b/shim"
python3 "$here/make_cases.py" "$b/cases.rpx" "$b/cases.inc" "$b/programs.inc"
python3 "$root/recomp/recomp.py" "$b/cases.rpx" "$b/gen" > "$b/recomp.log" || { cat "$b/recomp.log"; exit 1; }
flags="-O2 -march=x86-64-v3 -ffp-contract=off -fno-strict-aliasing"
i=$dolphin/Core/PowerPC/Interpreter
for f in "$here/oracle.cpp" $i/Interpreter_Tables.cpp $i/Interpreter_Integer.cpp $i/Interpreter_LoadStore.cpp $i/Interpreter_FloatingPoint.cpp \
         $i/Interpreter_Paired.cpp $i/Interpreter_LoadStorePaired.cpp $i/Interpreter_SystemRegisters.cpp $i/Interpreter_Branch.cpp \
         $dolphin/Core/PowerPC/ConditionRegister.cpp $dolphin/Common/FloatUtils.cpp; do
  ${ORACLE_CXX:-clang++} -std=c++2b $flags -w -I"$b/shim" -I"$here/shim" -I"$here" -I"$dolphin" -c "$f" -o "$b/$(basename "$f" .cpp).o"
done
for f in "$b"/gen/*.cpp "$root/runtime/ppc/ppc_runtime.cpp" "$here/instruction_test.cpp"; do
  clang++ -std=c++20 $flags -Wno-unused-label -I"$root/runtime/ppc" -I"$b/gen" -I"$b" -I"$here" -c "$f" -o "$b/$(basename "$f" .cpp).o"
done
clang++ "$b"/*.o -lfmt -o "$b/test"
"$b/test" ${2:-400}
