# recomp

Reads `cross_f.rpx` and writes C++: one C++ function per Wii U function.

    python recomp/recomp.py private/dumps/cross_f.rpx private/generated

| File | What it does |
|---|---|
| `rpx.py` | Reads the RPX: sections, symbols, imports, relocations |
| `functions.py` | Finds every function, their inner entries and switch tables |
| `gekko.py` | Decodes instructions (from Melee Unlocked) |
| `emit.py` | Writes the C++ (from Melee Unlocked, without its Melee and Slippi parts) |
| `recomp.py` | Runs it all and writes `report.json` |

It ends with `OK: every instruction in every function decodes`, or lists what is wrong. The output is made
from the game: it stays in `private/`.

Function boundaries come from the file's symbols if it has them. Everything else is found from calls and
from code addresses stored in the file. A wrong split costs speed, not correctness.

Compile the output with the settings in the plan: `-O3 -march=x86-64-v3 -ffp-contract=off -fno-strict-aliasing`.
Add `-DS4_CHECK_RETURNS` while looking for problems: it stops at a function that returns to the wrong place.

For a separate private comparison directory, add `--widened-single`. This
experimental option skips 25-bit factor rounding only after the generator
has proved both register lanes are widened single values in the current
straight-line block. It preserves fused rounding, result precision and NaN
selection. Branches, entry labels, calls and partial FPR writes clear the proof.
Run `python -B tests/oracle/test_widened_single.py -v` with clang++ on PATH
for synthetic code generation and bit checks. Compare the full oracle and
replay traces before changing the default.
