# Continuous timing and native capture review

Windows x64, Intel UHD 630, based on 3deaaf2. The Vulkan upload path
retains the last uniform block per shader stage and slot in each batch.
Reuse requires the same guest address, full and available lengths, and
an exact match of all available bytes. It never carries an offset into
the next batch. The regression cases cover an in-place edit and a
shorter rebind with a zero-filled tail.

With S4_FIXED_COVERAGE=1, `python -B tests/gfx/aperture.py --output`
passed 2465 checks and `python -B tests/gfx/aperture.py --card` passed
7609. `python -B tests/driver/test_cemu_parity.py` passed 15 tests.

## Timing

Same local PSQ zero setup, fixed coverage, third-scale scenes, wide
blending, warm pipeline cache and scene clears disabled as in the
[prior test](rematch-surface-writes.md). No physical presentation.
On the three disjoint windows, reported uploads fell from 6.7 to 3.7
MB per frame. All 380071 draws were issued and the final state matched
at 13763. The combined 61.78 FPS still missed 588 of 1720 deadlines.

The next run used `--frames 14601 --from 14600 --draw card
--draw-from-to 2490-14600 --warm-up 60`. It rendered continuously
through results and into the rematch with 2570960 of 2570960 draws.
The 14600 state row matched both previous repeat-match runs.
The measured range contains every frame from 2490 to 14600 inclusive.
The windows listed below are subsets of that range.

| Frames | FPS | Over 1000/60 ms | p95 ms |
| --- | ---: | ---: | ---: |
| 2490-14600 | 49.53 | 7509/12111 | 35.46 |
| 2673-3190 | 59.97 | 170/518 | 22.12 |
| 5400-6000 | 54.60 | 352/601 | 25.47 |
| 13163-13763 | 50.12 | 527/601 | 27.44 |
| 13163-14600 | 46.27 | 1363/1438 | 28.58 |

FPS is total frames divided by total seconds. The longest uninterrupted
late streak lasted 1178 frames. These are mean milliseconds for the
three longest streaks, using the headless timer categories. The game
column includes driver and bookkeeping costs. GPU work can overlap.

| Frames | Total | Game | Drawing | Waiting |
| --- | ---: | ---: | ---: | ---: |
| 11201-12378 | 35.53 | 27.58 | 7.95 | 0.00 |
| 12413-12922 | 26.01 | 22.48 | 3.53 | 0.00 |
| 13758-14594 | 22.83 | 13.04 | 9.63 | 0.16 |

These results do not demonstrate stable 60 FPS. Profile the game
step starting at 11201 and surface processing after 13758 before
judging improvements from isolated windows.

## Native reference set

A separate capture run used native size, fixed coverage and no scene
clears. Render the target frame and three preceding frames, combining
13349 and 13351 into 13345-13351. All 14953 draws were issued. The
final state matched the continuous run. Both screens were fresh for
each requested frame. Validate the private inputs with

```text
python -B tools/cemu_parity.py private/block-reference/pictures --check-native --require-both 2490 2940 3050 3700 5500 8500 10580 11480 11800 12600 12980 13349 13351 13430 13540 13763 14600
```

All 34 files passed naming, decoding, size and non-flat checks.
No Cemu screenshots were available. The native check performs no Cemu
comparison. To compare, supply matching original Cemu captures as the
second folder in place of `--check-native` and use `--strict-frames
--at-least .95` with the same required frames. Inspect the actual
scenes and camera before interpreting the scores.

A second native run with the earlier signed-blend PSQ build used the
same sparse capture schedule. It also issued 14953 draws. All 34 RGB
pairs matched exactly, and the state at 14600 agreed. This comparison
only checks for changes between the two native builds.
