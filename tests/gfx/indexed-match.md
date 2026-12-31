# Indexed heap timing on the continuous route

Use --heap-index or --no-heap-index with tools/card_check.py to set
S4_HEAP_INDEX for one child process. Omitting both preserves the
environment. The index assumes all changes to free-list metadata go
through the OS allocator. It remains off by default.

## Sampling and selection

A diagnostic build on a42f3a4 sampled the main thread from frame 10800,
drawing windows 11150-12400 and 13130-14600 with 60 frames of warm-up.
With indexing off, expanded-heap allocation and free-list insertion
accounted for 644 of 2433 executable samples during results, compared
with 43 of 1423 in the rematch. These counts exclude samples outside
the executable. Sampling overhead precludes using this run for timing.

A separate Vulkan trial skipped clearing ownership masks on fully
overwritten pages. All 18 screen samples matched but the indexed route
averaged 57.60 FPS versus 62.32 with the original renderer. The renderer
change was removed. Tests cover whole-page replacement after CPU writes,
discarding an older stream and retaining adjacent pieces.

## Measurement setup

Windows x64, Intel UHD 630, Clang 23.1.7, local PSQ zero and PGO,
US game with update and the same timed script as [local PGO](local-pgo.md).
Use the flags and nine capture frames listed there, changing only
S4_HEAP_INDEX as indicated. Training used the same three short windows.
Each timed process ran alone, with a warmed pipeline cache and one-third
scene resolution. The screen samples are diagnostics. No physical
presentation or Cemu comparison was performed.

The indexed control uses the previous profile trained without the index.
Changing the allocator invalidated its profile, so the candidate uses a
fresh profile trained with indexing on. This compares configurations
and cannot isolate compiler, allocator and background load effects.
The reference executable predates a42f3a4 but has the same runtime
source. Reported rates use tools/match_pacing.py --costs.

## Results

The indexed search checks the maximum payload of each complete group of
eight holes before evaluating alignment. Forward and reverse traversal
keep their original tie order. For a repeated 256-byte allocation after
384 small holes, the local standalone benchmark measured 385-388 ns
before and 294-295 ns after. Reverse allocation from the last hole was
slightly slower, 122-123 ns before and 125-127 ns after. Two runs per
variant. Across 32 deterministic traces of 4096 operations the allocation
addresses and 512 memory snapshots were byte-identical.

| Interval | Indexed control FPS | Grouped search FPS | Control p95 ms | Grouped p95 ms | Control late | Grouped late |
|---|---:|---:|---:|---:|---:|---:|
| Full route |62.32|63.03|27.421|27.305|3279/12111|3051/12111|
| Combat |68.95|70.20|17.841|17.188|761/7908|552/7908|
| Results |36.14|36.40|30.928|30.432|1175/1178|1175/1178|
| Rematch |59.18|59.34|19.299|19.142|812/1438|793/1438|

Both runs completed all 2,570,960 draws and matched final state. The
18 sampled BMPs were byte-identical. Screen change flags matched but
12 of 12171 rows differed in lit fractions. This pair does not prove a
repeatable speedup. Neither run met the sustained 60 FPS requirement.

During results the grouped build spent 16.344 ms per frame in game
and driver work and 11.117 ms drawing. In the rematch, drawing pushed
760 of the 793 late frames past the 16.67 ms budget. GPU time across
the route measured 10.74 ms at the median and 26.29 ms at p95.

A separate native-resolution run used --sample-only --check-restore 400
with the nine capture frames. All 36 seven-frame restores matched. The
18 TV and GamePad images and final frame state matched the unindexed
native PGO reference. Native throughput was not measured.
