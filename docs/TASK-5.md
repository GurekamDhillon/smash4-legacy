# Task 5: turn the game's code into C++

**Status: two of the three proofs are done. The generated C++ of the real game has not been compiled yet, so Task 5
is not done.**

| Proof the plan asks for | Result |
|---|---|
| Instruction tests match Dolphin's interpreter bit for bit | **PASS.** 200 instructions, 10 kinds of branches and small programs, 17,628,000 comparisons, 0 different |
| Every instruction in every found function decodes | **PASS for all code that can run.** 11,394,945 words, of which 6 are data the code cannot run into |
| All C++ compiles | Not run on the game. Test programs compile |

## The real game (reports of 2026-12-25, from `check_game`)

- The sha1 is the target's. Version 3 of the report found 175,138 functions; symbols give only one, so the rest come
  from analysis.
- It uses 170 kinds of instruction. All have a translation, and all that compute anything match Dolphin.
- 6 words do not decode (main number 0, which no instruction has). Version 3 checked that no code can run into them.
- 1,514 functions have a switch. Another 5,237 computed jumps have no table: they call a pointer. All code addresses
  carry relocations, so their targets are known function starts. An unknown one stops with a message.
- It never reads or writes FPSCR and has no `fadd.`-type instructions, so not tracking its status bits is safe.
- `setjmp` is 04ADC79C (6 callers) and `longjmp` 04ADC8D4 (4 functions call it).
- 2 calls go to optional functions that were left out. They stop with a message if they ever run.
- It imports 841 things from 27 system modules; 194 are from `coreinit` and 158 from `gx2`.
- **A mistake of ours that turned out harmless here.** We followed only the high half of split addresses. Fixed, with
  a test. An earlier version of this page said it would have stopped the game. That was wrong: version 3 finds exactly
  the same functions, and only 1 code address is reachable through its low half alone.

Also tested:

- A whole PowerPC program gives identical output through our recompiler and in qemu: 232 values, built with -O0,
  -O2 and -Os, each with and without function symbols.
- A made-up file as big as Smash 4 (11.4 million instructions): 72 s, 3.9 GB of memory and 1.3 GB of C++ on 2 cores.

## To finish

1. `python recomp/recomp.py private/dumps/cross_f.rpx private/generated`. It must end with `OK`.
2. Compile everything in `private/generated` with the settings in the plan. Estimate: a bit over 2 hours of one core,
   shared between all cores.

This needs a PC that has the game: neither the file nor its C++ may be uploaded.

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
- Not compared with Dolphin: cache and system instructions, `mcrfs`. Branches are compared in all 32 kinds of condition,
  with and without link, and in 400 random programs. One difference is on purpose: Dolphin writes LR only when a branch
  with link is taken, and the processor always does. The test corrects Dolphin there (`tests/oracle/oracle.cpp`).
- `setjmp`/`longjmp` use a C++ exception. They work inside threads and after a rollback in our tests.
- A computed jump with no table found is listed in the report. It works only if it leaves the function.
- The cost of the exact float rules has not been measured. Measure it in Task 7.
