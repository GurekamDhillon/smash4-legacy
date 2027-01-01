# Expanded heap and Vulkan measurement

Based on e6eb819. A local sampling build attributed 908 of 3294 samples
in frames 11180-12450 to the OS word reader. A separate diagnostic
sampled every 997th call after frame 11190 through 11400. Allocation
accounted for 39496 of 61843 sampled calls and free-list insertion
for 19760. These diagnostics identify candidates and are absent from
the timing build.

## Changes

The optional `S4_HEAP_INDEX=1` path stores free addresses and sizes
in address order on the host. It searches that compact list in the
original allocation direction, preserving the first equal-size match.
It updates both split and merged blocks. Guest memory remains the
source for list reconstruction on first use after reset or restore.
The index assumes free-list metadata changes through the expanded heap
APIs. It stays off by default because arbitrary guest edits to allocator
metadata are not tracked.

Vulkan reserves and uploads the statically referenced register interval
and retains all 1024 words for dynamically indexed reads. GPU memory
reserves consecutive page versions in one atomic operation per picture
and checks guest edits only on lines that survive a replacement.

## Checks

- Compile `tests/os/heap_order.cpp` with Clang C++20, -O2 and
  -Iruntime/ppc. Default, S4_LOCAL_HEAP_TAIL and S4_HEAP_INDEX=1
  runs all passed. The new test checks 257 releases in shuffled order.
  The index matched guest free-list addresses and sizes. With 384
  separated holes, insertion used 8 word reads and coalescing used 7,
  compared with 394 each on the default path.
- S4_FIXED_COVERAGE=1 with `python -B tests/gfx/aperture.py --output`
  passed 2471 checks and `--card` passed 7615. Cases include registers
  at rows 0, 19 and 255 and partial-page ownership on repeated uploads.

## Continuous timing

Same Intel UHD 630, one-third scene scale, wide blend, fixed coverage,
no scene clears, warm pipeline cache, local PSQ zero setup and timed
frames 2490-14600 as in [the previous review](continuous-match-review.md).
No physical presentation. A two-ended walk experiment averaged 47.33
FPS and was removed. The first index trial before page changes averaged
50.72 FPS with 7696 misses. It overlapped a separate capture process
during startup. Do not treat a single comparison as a sustained gain.

With S4_HEAP_INDEX=1 and both Vulkan changes, a separate continuous
run issued 2570960 of 2570960 draws and reproduced the state row at
14600. All measurements below use total frames over total seconds.
The subsets overlap.

| Frames | FPS | Over 1000/60 ms | p95 ms |
| --- | ---: | ---: | ---: |
| 2490-14600 | 51.29 | 7532/12111 | 34.49 |
| 2673-10580 | 57.73 | 4344/7908 | 21.51 |
| 13163-14600 | 47.51 | 1396/1438 | 26.48 |

The previous 49.53 FPS run missed 7509 deadlines, 23 fewer. Neither
result demonstrates stable 60 FPS. During 11201-12378, the game
category fell from 27.58 to 22.55 ms but drawing rose from 7.95 to
12.54 ms. Total time changed from 35.53 to 35.12 ms. GPU p95 for the
full run was 31.92 ms. During 13758-14594, game, drawing and waiting
averaged 12.09, 8.97 and 0.13 ms. The next measurements should
separate GPU pass costs from time spent preparing the surfaces.

## Restore and GPU diagnostics

A separate native-size run used the previous 17-frame capture schedule
with the index enabled and `--check-restore 400`. All 36 seven-frame
replays matched. The final state matched the reference at 14600.
All 14953 draws were issued and all 34 sampled TV and GamePad RGB
images matched the earlier native captures. No Cemu comparison was made.

A separate diagnostic enabled S4_GPU_PASSES and S4_FRAME_PHASES for
11201-11320 and 13758-13877 with 60 warm-up frames each. Combined
render pass timestamps totaled 1945.1 ms. The 1920x1088 format 92
bucket accounted for 902.5 ms over 1695 passes, followed by 960x544
format 37 at 282.8 ms. Tile operations totaled 2155.1 ms, led by
FROM (473.6 ms), TO_THIRD (368.9 ms) and TO_DEPTH_STENCIL (257.7 ms).
These are cumulative GPU diagnostics including warm-up. Do not add
them to CPU timings or interpret the bucket labels as display sizes.

## High-gap insertion trial on 5522873

The new heap_order case frees a block with three holes above it and
8 or 384 holes below it. The default walk used 19 and 395 reads.
S4_LOCAL_HEAP_TAIL used 13 in both cases and the warm S4_HEAP_INDEX
used 8. All four combinations passed the standalone checks.

A separate experimental walk alternated two forward links with one
reverse link after checking the first gap. It used 16 reads in both
cases. In a local differential test of 32 seeds with 4096 operations
each, allocator reads fell from 7,872,784 to 7,736,239. Allocation
addresses and 512 periodic memory snapshots matched.

### Full route

Windows x64, Intel UHD 630, Clang 23.1.7 Release O3, local PSQ zero
units, same US base and update, same scripted input from boot. Ran
control first, trial second, separate processes with warm pipelines.
S4_FIXED_COVERAGE=1, S4_THIRD_SCENE=1, S4_WIDE_BLEND=1,
S4_SCENE_CLEARS=0, S4_HEAP_INDEX=0. Used --draw card --frames 14601
--from 14600 --draw-from-to 2490-14600 --warm-up 60 and measured
with tools/match_pacing.py --costs. Rates are headless throughput.

| Window | Control FPS | Trial FPS | Control late | Trial late |
|---|---:|---:|---:|---:|
| Whole route |48.21|47.30|7679/12111|8651/12111|
| Combat |54.78|53.35|4307/7908|5227/7908|
| Results |26.69|26.45|1178/1178|1178/1178|
| Rematch |47.19|48.51|1381/1438|1383/1438|

Both runs issued all 2,570,960 draws. Final state and screen change
flags matched. Lit fractions differed on 11 rows. There was no Cemu
reference. One pair cannot isolate system load. The results game timer
including driver work rose from 28.595 to 29.277 ms. Both rematches
first crossed the deadline on adding drawing in 1273 frames. The
experiment did not improve overall pacing and was removed.
