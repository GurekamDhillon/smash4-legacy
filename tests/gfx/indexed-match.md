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

## Packed Vulkan depth and stencil transfers

On devices with D24_UNORM_S8_UINT and a pitch divisible by four, a
single compute invocation reads four tiled words, writes the depth
words, and packs their stencil bytes. Other depth formats retain the
existing unpackers. The two disjoint staging regions share a copy
command on upload for this path and on readback for images with
stencil. The eviction test varies both depth and stencil by column.

With S4_GPU_PASSES=1 and S4_FRAME_PHASES=1, drawing only 11201-12378
after 60 warm-up frames, the upload change alone reduced the median GPU
time from 27.07 to 25.78 ms and p95 from 31.32 to 29.56 ms. Total time
in FROM and the stencil extraction or combined kernel went from
3988.723 to 2364.129 ms. This includes unrelated FROM calls. Both
runs restored stencil 1176 times.

Continuous route, same setup as above, one run per build. The upload-only
trial had a spike in game and driver cost during results (19.585 ms
mean vs 16.344 ms on 5cc1ddc). These measurements include run-to-run
variation.

| Build | Combat FPS | Results FPS | Rematch FPS | Results p95 ms | Rematch p95 ms |
|---|---:|---:|---:|---:|---:|
| 5cc1ddc | 70.20 | 36.40 | 59.34 | 30.432 | 19.142 |
| Packed upload | 70.00 | 32.47 | 59.61 | 43.577 | 18.934 |
| Packed upload and grouped readback | 68.31 | 35.70 | 58.20 | 32.280 | 19.751 |

The final run completed 2,570,960 draws. GPU p95 across the route fell
from 26.29 to 25.58 ms but the median rose from 10.74 to 11.14 ms.
End-to-end throughput fell from 63.03 to 61.71 FPS. The late frame
counts were 823/7908 in combat, 1176/1178 in results and 898/1438 in
the rematch. The packed kernel ran only 1178 times across the route.
There is no demonstrated rematch speedup or stable 60 FPS.

Against 5cc1ddc the final state, screen change flags and all 18 sampled
BMPs matched. Lit fractions differed in 14 rows. This comparison does
not measure agreement with Cemu.

## Read-only ALWAYS depth tests

Results reuses one guest allocation for a color target and a depth
target. A trace showed an ALWAYS draw with depth writes and stencil
disabled between the color pass and a full depth/stencil clear.
Attaching depth forced an otherwise unnecessary restore. If color
already bounds the render area and the test cannot reject or modify
anything, omit that attachment for this draw. The original depth
surface remains available to later draws. An eviction test checks that
a subsequent LESS test with stencil still sees both values.

Same continuous route and settings as above. One run per build, with
p95 in milliseconds. Timings include the game, drawing and waits.

| Interval | 92094c1 FPS | Lazy FPS | Old p95 | Lazy p95 | Old late | Lazy late |
|---|---:|---:|---:|---:|---:|---:|
| Combat | 68.31 | 70.17 | 17.796 | 17.155 | 823 | 562 |
| Results | 35.70 | 46.03 | 32.280 | 25.106 | 1176 | 1176 |
| Rematch | 58.20 | 57.79 | 19.751 | 19.950 | 898 | 946 |

FROM_D24S8 went from 1178 dispatches to zero and TO_FROM_SNORM from
1180 to four. Results drawing time fell from 11.106 to 5.991 ms/frame.
The route completed all 2,570,960 draws. All 18 sampled BMPs, the
final state and screen change flags matched 92094c1. Lit fractions
differed in 16 rows. The rematch did not improve in this pair and
neither interval sustained 60 FPS.

A separate native sample run matched all 18 reference BMPs and final
state, with 36 restores and zero differences. This was not a native
throughput run.

## Rematch uploads on x86-64-v3

In a diagnostic rematch frame one 32 KiB uniform block appeared 104
times. Only 193124 of 4935468 vertex bytes repeated at an address
already seen with sufficient length. AVX2 builds compare all uniform
bytes in groups of 128 before reusing a binding, and use streaming
stores for aligned cache lines of vertex uploads of at least 64 KiB.
Other builds continue using the standard library. A local boundary
test checked 704 size/alignment combinations with both builds, including
edits to the first, middle and last bytes.

Same continuous settings as above. The isolated run drew 13163-14600
after 60 warm-up frames with S4_GPU_PASSES=1. Use
`python tools/match_pacing.py <folder> --window rematch --costs` for
that interval. Omitting --window still requires the complete route.

| Run | FPS | p95 ms | Late / 1438 | Game ms | Draw ms |
|---|---:|---:|---:|---:|---:|
| Continuous rematch aa21539 | 57.79 | 19.950 | 946 | 9.898 | 7.193 |
| Continuous rematch AVX2 | 58.64 | 19.348 | 853 | 9.950 | 6.882 |
| Isolated AVX2 | 59.27 | 19.286 | 791 | 9.910 | 6.785 |
| Isolated aa21539 | 53.16 | 23.977 | 1198 | 10.747 | 7.846 |

One pair in each order. Game and GPU times also varied in the isolated
pair, so the entire gap cannot be attributed to uploads. On the full
route results stayed near 46 FPS (46.02), combat fell to 68.98, and
overall throughput fell from 65.07 to 64.43 FPS. Stable 60 remains open.

The continuous pair matched all 18 BMPs and final state, with identical
change flags and 11 different lit-fraction rows. The isolated pair
matched all 10 BMPs and every screen row. The native sample matched
18 BMPs and final state with 36 successful restores. No Cemu comparison
or physical presentation measurement was performed.

## Rolling page check experiment

A trial stored rolling sums by part index across 256 pages, separately
from the frequently queried page metadata. With the same continuous
settings it reached 45.62 FPS in results and 52.15 FPS in rematch,
compared with 46.02 and 58.64 on b5d30e1. All 18 BMPs and the final
state matched. The layout was discarded because this trial showed no
benefit. The regression test cycles through all 16 parts of two MEM1
pages, alternating writes through a retained pointer. Each step checks
that only the changed page gets an additional full read.
