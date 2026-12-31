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

`--multi-transfer` is a separate, opt-in experiment for `lmw` and `stmw`.
For a complete main RAM range it checks the address once per instruction
and marks just the affected pages on a store. Other addresses retain the
word-by-word path, including partial writes before a fault. The generator
records `multi_transfer` in `report.json`. Use a separate private build and
compare against the same inputs with this flag off. Run
`python -B tests/oracle/test_multi_transfer.py -v` with clang++ on PATH
for the synthetic differential checks. Full replay agreement and matched
timings are still required to judge the experiment.

The experimental `--batch-reverse` option recognizes in-place word reversal
loops confined to a single locked-cache bank. The generated fast path
stops before the next scheduler poll and leaves the final iteration to
the original scalar instructions. Invalid or partial ranges use the
original accesses, including their fault order. The generator records
`batch_reverse` in `report.json`. Test with clang++ on PATH using
`python -B tests/oracle/test_reverse_words.py -v`. Keep it off in release
builds pending matched full-game results.
