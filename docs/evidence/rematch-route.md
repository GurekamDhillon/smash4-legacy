# Two seats through results and back to play

This is a partial title observation on Windows x64, using the vanilla
profile, a scripted GamePad on P1 and Pro on P2, sparse CPU drawing and a
zero-time start. It checks two distinct transitions. The menu route returns
from results to the fighter screen. The subsequent launch takes the same
two players into a fresh match with a reset timer and damage on a new stage.

## Capture review

| Frame | GamePad observation |
| --- | --- |
| 1510 | Red Smash tile selected on the left. Online, Smash Tour and Games & More are readable at right. The footer describes local Smash. |
| 1900 | Smash, two minutes, Custom Fighters off. Two hand cursors and populated P1 Luigi and P2 Ganondorf panels. |
| 2310 | Team Battle, three minutes. P1 marker on Luigi. The two player cards show Enter, so this frame cannot confirm both selections. |
| 2495 | Normal stage grid, question-mark preview and cursor over Random. Custom is inactive. |
| 2518 | Same preview with cursor partly beyond the bottom edge. Inspect clipping against reference output before sign-off. |
| 2940, 3880 | Luigi on P1 and Meta Knight on P2 on 75 m, clock moves from 1:59.38 to 1:50.85 |
| 11800 | Results with the two scores +8 and -8 |
| 12600 | Ready to Fight with P1 Luigi and P2 Meta Knight portraits on red and blue teams. The clock shows two minutes. |
| 12980 | Normal stage grid again. Both fighter icons remain visible and the cursor is over Random. |
| 13490, 13763 | Both seats back in play on a different stage, both at zero damage at 13490, clock moves from 1:58.33 to 1:53.78 |

These are individual GamePad image observations. The two-minute label
and two visible hands at 1900 do not carry over to 2310. The latter is a
different state. Darkened fighter panels and the bottom edge at 2518 need
matching Cemu frames. Screen baselines alone cannot verify the new menu
layout, costumes, alternate stages or physical controllers.

To reproduce the edge comparison, use the archived TV and GamePad pair
for each frame. On the bottom visible row, restrict the zero-based column
divided by image width to [0.34, 0.37). At 2495, neither display has a
pixel with a minimum RGB channel at or below 170 in this interval. At
2518 the TV has ten consecutive pixels at columns 681 through 690 of
1920. The GamePad has four at 303 through 306 of 854. Lowering the
threshold to 110 leaves nine and four pixels respectively. The change
appears at the same location on both displays. Compare the same input
on the reference title before deciding whether to change clipping.

The script presses A on P1 at 11840, then on both seats at 12180, 12300,
12420, 12540, 12660 and 12780, releasing after ten ticks each time.
P1 presses Plus at 12900. Both sticks move at 12990 before A at 13015.
The last sampled stage screen predates that movement. It cannot prove the
final selection or the randomizer. Bright areas in the CPU images are
outside this navigation review.

## Recheck

- Captured host revision `412d11c925f0b3cd6f8f4b5adc0139276fc28915`,
  Clang Release with return checks, 13764 frames. The host trace retains
  only 13750 through 13763 and reports zero missing system functions.
- Input from `tools/card_check.py` via `timed_inputs(rematch=True)`.
  The archived file has SHA-256
  `9026d4183c89ff78d9745e32cbd8ae987a12ed6520b34ea4fd7b1797263e7bf8`.
  Only the 621 records through 13763 are in scope.
- Checkpoints in order are 1510, 1900, 2310, 2495, 2518, 2940, 3006,
  3880, 4900, 6340, 8800, 10200, 10580, 10850, 11150, 11480, 11800,
  12600, 12880, 12980, 13490, 13650 and 13763. Each three-frame window
  ending on a checkpoint reports a swap and fresh TV and GamePad output
  on all three rows. Each screen has 23 distinct BMPs. Hash each file
  with SHA-256, concatenate the binary digests in checkpoint order for
  GamePad then TV, and hash the result with SHA-256 to obtain
  `c6c99aab3bc5b8865cefb5b070bf6c53cc71c15a8d000cc3c347a5ef33ecc3fd`.
- A separate [two-process run](../../tests/gfx/repeat-match-91ee5f1.md)
  checks reproducibility on another revision. Keep the two runs separate.

## Still open

The observations do not exercise the Legacy menu changes, physical devices,
rule editing, full back-out to title, direct rematch shortcut, randomizer,
rotation, results skip or replay retention through a disconnect and rejoin.
The [host tests](../../tests/host/menu_bridge.cpp) cover simulated behavior.
Neither check is ready for final sign-off.
