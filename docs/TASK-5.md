# Task 5: turn the game's code into C++

**Status: the real `cross_f.rpx` has been analyzed. Six instructions and a few details are still open, and nothing
has been compiled from the game yet, so Task 5 is not done.**

| Proof the plan asks for | Result |
|---|---|
| Instruction tests match Dolphin's interpreter bit for bit | **PASS.** 200 instructions, 12,372,000 comparisons, 0 different |
| Every instruction in every found function decodes | **Not yet.** 11,394,939 of 11,394,945 do. The other 6 are at 04AE1434, 04AE14E0, 04AE1668, 04AE16BC, 04AE170C and 04AE1764 |
| All C++ compiles | Not run on the game. Test programs compile |

## The real game (report of 2026-12-25, from `check_game`)

- The sha1 is the target's. There are 175,138 functions; symbols give only one, so the rest come from analysis.
- It uses 170 kinds of instruction. All have a translation, and all that compute anything match Dolphin.
- It never reads or writes FPSCR and has no `fadd.`-type instructions, so not tracking its status bits is safe.
- 1,514 functions have a switch. 5,237 more computed jumps have no table: probably calls through pointers at the
  end of a function, which already work. Version 2 of the report sorts them.
- One function saves the stack pointer elsewhere and one loads it back: probably `setjmp` and `longjmp`.
- One branch goes to address 0: probably an optional function that was left out. A call to it stops with a message.
- It imports 841 things from 27 system modules; 194 are from `coreinit` and 158 from `gx2`.

Also tested:

- A whole PowerPC program gives identical output through our recompiler and in qemu: 213 values, built with -O0,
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
- `setjmp`/`longjmp` is not handled. The game contains something that looks like it.
- A computed jump with no table found is listed in the report. It works only if it leaves the function.
- The cost of the exact float rules has not been measured. Measure it in Task 7.
