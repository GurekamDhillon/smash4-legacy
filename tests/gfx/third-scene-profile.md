# Vulkan one-third scene transfer measurements

Base 52e30739776609651ca8db70fa7ea96f9b5fb68e. The reference binary
identifies itself as 2f1486c, which has identical runtime sources.
Windows x64, Intel UHD 630, same optimized Clang build and local PSQ
setup as the [coverage review](coverage-173-review.md). Each process
started at tick zero with identical private US base, update and input,
a warm pipeline cache and no save folder. No physical presentation.

## GPU diagnostics

Use S4_THIRD_SCENE=1, S4_WIDE_BLEND=1, S4_FIXED_COVERAGE=1,
S4_HEAP_INDEX=0, S4_SCENE_CLEARS=0, S4_FRAME_PHASES=1 and
S4_GPU_PASSES=1 with the following headless arguments.

```text
--frames 14601 --from 14600 --draw card --warm-up 60
--draw-from-to 2673-3190,11201-11320,13345-13430,13758-13877,14590-14600
--pictures 2940,11201,11320,13349,13351,13430,13763,14600
```

The reference computes a source coordinate for each destination texel.
The first experiment read once per three columns. The second read once
per three rows and kept adjacent columns on neighboring GPU lanes.
Each output uses its own tile address. The final group writes two rows
at height 1088. A bounds check suppresses the third write.

| Variant | TO_THIRD ms | FROM ms | 1920x1088 format 92 ms | FPS | p95 ms | Late / 855 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Reference | 1215.896 | 850.952 | 2285.567 | 52.15 | 33.128 | 398 |
| Three columns | 1128.645 | 883.434 | 2398.363 | 49.47 | 39.652 | 457 |
| Three rows | 1078.604 | 871.040 | 2362.854 | 53.27 | 30.329 | 432 |

The first three columns of timings include warm-up, with 1098 transfers,
3108 reads and 3885 passes respectively. Their GPU timestamps can overlap
other activity. FPS and p95 use only the 855 timed frames. The late
threshold is 1000/60 ms. Single trials cannot establish a sustained gain.
All three ran 228618 of 228618 draws. Both variants matched all 16
reference images byte for byte, the full screen logs and the final state
row at 14600. No intermediate state hashes or Cemu captures were checked.

## Continuous check

Use the same settings without GPU or phase diagnostics, omit the picture
list and replace the draw range with 2490-14600. Run
`python -B tools/match_pacing.py RUN --costs` on the resulting folder.

| Variant | Route FPS | Combat | Results | Rematch | Late / 12111 |
| --- | ---: | ---: | ---: | ---: | ---: |
| Earlier reference | 54.05 | 59.45 | 29.79 | 59.67 | 5460 |
| Three rows | 49.51 | 54.29 | 28.59 | 49.74 | 7556 |

The three-row run issued 2570960 of 2570960 draws and matched the
reference state at frame 14600. The card fixture passed 7615 checks
for each variant. Neither experiment is enabled or included in the
runtime. The lower time for this transfer did not translate to a
reliable improvement in end-to-end pacing. The control and candidate
ran at different times, so machine load may also affect the comparison.

An exploratory control with the heap index enabled averaged 53.09 FPS
and missed 5837 deadlines. Compilation overlapped that run. Do not
attribute the difference to indexing or change its default on this basis.

## Where the reference first crossed the deadline

| Interval | Game incl. driver | After adding drawing | After adding wait |
| --- | ---: | ---: | ---: |
| Combat | 604 | 2162 | 225 |
| Results | 1137 | 39 | 0 |
| Rematch | 18 | 557 | 40 |

Each late frame counts once, in the first category where the cumulative
time exceeded 1000/60 ms. Counters are rounded to microseconds. These
are budget crossings, not causal attribution. A 10 ms game step leaves
only 6.67 ms for drawing and waiting. Prioritize CPU profiling during
results and draw preparation during rematch. GPU execution can overlap
the timers. No stable 60 Hz or physical presentation claim is made.
