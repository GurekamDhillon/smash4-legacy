# Task 5: turn the game's code into C++

**Status: the tool is written and tested without the game. It has not run on `cross_f.rpx` yet, so Task 5 is not done.**

| Proof the plan asks for | Result |
|---|---|
| Instruction tests match Dolphin's interpreter bit for bit | **PASS.** 200 instructions, 12,372,000 comparisons, 0 different |
| Every instruction in every found function decodes | Not run on the game. The tool checks it and says so |
| All C++ compiles | Not run on the game. Test programs compile |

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

- The sticky status bits of FPSCR are not tracked. The `fadd.` family and `mcrfs` read them, so they are not exact.
  The report counts the first kind; if the game uses any, look at them.
- Not compared with Dolphin: branches (the program test covers them), cache and system instructions, `mcrfs`.
- `setjmp`/`longjmp` is not handled. Whether the game uses it is unknown.
- A computed jump with no table found is listed in the report. It works only if it leaves the function.
- The cost of the exact float rules has not been measured. Measure it in Task 7.
