# Repeat match and frame time review

## Independent headless replays

Two fresh Windows x64 processes used one local optimized executable
based on 21123ad with diagnostic comparison code. Same USA base and
update, no save folder, start tick zero, GamePad on port one and Pro
on port two. Both used the same timed match and rematch script.
The GPU was an Intel UHD 630. The executable predates the signed
blend correction in d44514b.

The strict replay audit returned zero. Both processes exited with
code zero and reported no missing system functions. Executable
fingerprints and script IDs matched. All 14601 state rows from 0 to
14600 inclusive matched across memory, threads, drawing, audio and
picture counts. Both requested 14320 pictures and executed 10656 of
10656 recorded draws. All 32 sampled RGB pairs matched. There was
no first differing frame or sample.

The test used sparse graphics, one-third resolution, wide blending,
no scene clears, no persistent pipeline cache and experimental fixed
coverage. TV and GamePad were sampled at the following frames.

```text
2490 2940 3050 3700 5500 8500 10580 11480 11800 12600 12980 13351 13430 13540 13763 14600
```

This is evidence for repeat-match with fixed coverage. Only the state
sequence was checked at every frame. The earlier default coverage
discrepancy remains a separate result. This audit cannot establish
physical display performance or agreement with Cemu.

## Timing after the signed blend fix

Two sequential Windows x64 runs used the d44514b renderer, the
eight profiled units from the local PSQ zero experiment, one-third
resolution, wide blending, fixed coverage, no scene clears and a warm
pipeline cache. Continuous rendering was limited to the three ranges
below and 60 warm-up frames per range. Each run issued 380071 of
380071 draws and reproduced the prior simulation state at 13763.
Both logs reported 13 surface overwrite events beginning at 13144.
These tests exclude physical presentation and do not measure the full
match continuously.

| Frames | FPS A | FPS B | Late A | Late B | p95 A ms | p95 B ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 2673-3190 | 58.86 | 58.65 | 198/518 | 185/518 | 23.20 | 24.44 |
| 5400-6000 | 59.68 | 60.74 | 220/601 | 229/601 | 23.43 | 22.29 |
| 13163-13763 | 48.80 | 47.62 | 500/601 | 537/601 | 29.04 | 30.49 |
| Combined | 55.15 | 54.87 | 918/1720 | 951/1720 | 26.16 | 26.49 |

Late means over 1000/60 ms. FPS uses total measured frames divided
by elapsed seconds. Neither run held 60 FPS. Rematch median game
and drawing times were 11.15 and 7.73 ms in A, 11.35 and 7.85 ms
in B. The longest rematch streaks were 163 late frames starting at
13471 in A and 97 starting at 13432 in B. Profile the overlapping
range 13471-13528, especially surface handling and vertex uploads.
