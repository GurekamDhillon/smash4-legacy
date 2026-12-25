# Task 5: turn the game's code into C++

**Status: the real `cross_f.rpx` has been analyzed. Six instructions and a few details are still open, and nothing
has been compiled from the game yet, so Task 5 is not done.**

| Proof the plan asks for | Result |
|---|---|
| Instruction tests match Dolphin's interpreter bit for bit | **PASS.** 200 instructions, 12,372,000 comparisons, 0 different |
| Every instruction in every found function decodes | **Not yet.** 11,394,939 of 11,394,945 do. The other 6 are at 04AE1434, 04AE14E0, 04AE1668, 04AE16BC, 04AE170C and 04AE1764 |
| All C++ compiles | Not run on the game. Test programs compile |

## The real game (reports of 2026-12-25, from `check_game`)

- The sha1 is the target's. Version 2 of the report found 175,138 functions; symbols give only one, so the rest come
  from analysis.
- It uses 170 kinds of instruction. All have a translation, and all that compute anything match Dolphin.
- 6 words do not decode. Their main number is 0, which no instruction has, so they look like data between functions.
  Version 3 checks whether code can run into them.
- It never reads or writes FPSCR and has no `fadd.`-type instructions, so not tracking its status bits is safe.
- `setjmp` is 04ADC79C (6 callers) and `longjmp` 04ADC8D4 (4 functions call it).
- 2 calls go to optional functions that were left out. They stop with a message if they ever run.
- It imports 841 things from 27 system modules; 194 are from `coreinit` and 158 from `gx2`.
- **It showed a mistake of ours.** There are 35,781 more low-half relocations than high-half ones: one `lis` serves
  several `addi`. We only followed the high half, so some functions and switch tables were missed, and a call to one
  would have stopped the game. Fixed, with a test. The function count will change in version 3.

Also tested:

- A whole PowerPC program gives identical output through our recompiler and in qemu: 232 values, built with -O0,
  -O2 and -Os, each with and without function symbols.
- A made-up file as big as Smash 4 (11.4 million instructions): 72 s, 3.9 GB of memory and 1.3 GB of C++ on 2 cores.

## To finish

First, `Tarea5.exe` (`tools/check_game`) answers steps 1 and the decoding half of step 2 with a double-click on Seimy's PC.

1. `python tools/check_symtab.py private/dumps/cross_f.rpx`
2. `python recomp/recomp.py private/dumps/cross_f.rpx private/generated`. It must end with `OK`.
3. Compile everything in `private/generated` with the settings in the plan.

## What changed from Melee Unlocked, and why

- **NaN and tiny numbers.** x86 gives a different NaN sign, and flushes tiny numbers after rounding instead of
  before. Now the result is the processor's own and does not depend on host CPU settings. ARM64 gives the same results (in qemu).
- **Single-precision multiply-add** rounds once, as the processor does. Melee Unlocked rounds twice in rare ties,
  because it copies Dolphin's JIT.
- **Overflow forms, traps, `lwarx`/`stwcx.`, `lswx`/`stswx`** now do their real work.
- **Switches.** The Wii U compiler jumps into a row of `b` instructions inside the function. The file's
  relocations say where.
- **Memory** follows Appendix C. The check for watched textures became a "this 4 KB page changed" mark, which the
  save states in Task 7 need.

## Known limits

- The sticky status bits of FPSCR are not tracked. The game never looks at them.
- Not compared with Dolphin: branches (the program test covers them), cache and system instructions, `mcrfs`.
- `setjmp`/`longjmp` use a C++ exception. They work inside threads and after a rollback in our tests.
- A computed jump with no table found is listed in the report. It works only if it leaves the function.
- The cost of the exact float rules has not been measured. Measure it in Task 7.
