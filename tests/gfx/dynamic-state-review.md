# Vulkan dynamic state trial

The runtime stays unchanged. A local variant of 69342f6 suppressed repeated
dynamic state commands within each command buffer and invalidated its cache
on the static calibration pipeline. Recording still averaged 0.40 ms per
frame in both runs. The variant did not earn its extra bookkeeping.

## Continuous route

One run per build on Windows x64, Intel UHD 630, Clang 23.1.7 O3 with the
local PSQ configuration, US base plus update, same scripted input from boot.
The control used the runtime at dd035ae. Use a warm pipeline cache,
S4_FIXED_COVERAGE=1, S4_THIRD_SCENE=1, S4_WIDE_BLEND=1, S4_SCENE_CLEARS=0,
S4_HEAP_INDEX=0, and these headless options

    --draw card --frames 14601 --from 14600 --draw-from-to 2490-14600 --warm-up 60

Run python tools/match_pacing.py RUN_DIRECTORY --costs on each output.
These are headless throughput figures at reduced scene resolution.
Late counts use a 1000/60 ms budget.

| Window | Control FPS | Trial FPS | Control p95 ms | Trial p95 ms | Control late | Trial late |
|---|---:|---:|---:|---:|---:|---:|
| Route |54.51|49.82|33.475|38.138|5101/12111|6393/12111|
| Combat |64.33|58.86|21.375|25.352|1947/7908|3031/7908|
| Results |29.53|27.53|50.178|50.593|1176/1178|1176/1178|
| Rematch |49.18|42.86|29.134|38.138|1240/1438|1308/1438|

Both runs processed all 2,570,960 draws. Screen change flags matched,
but 17 of 12,171 rows differed in lit fractions. This cannot establish
pixel parity. GPU p95 rose from 28.34 to 29.93 ms. One pair cannot
separate load variation from the effect of the code change.

## Profile targets on the control

The slowest contiguous 60 frames by total elapsed time in each window
give these mean costs in ms. Game time includes driver work.

| Window | Frames inclusive | Game | Drawing | Waiting |
|---|---|---:|---:|---:|
| Combat |10518-10577|23.652|5.108|0.001|
| Results |12319-12378|49.984|6.129|0.001|
| Rematch |13360-13419|15.565|10.144|0.001|

In the full rematch, 1,108 of 1,240 misses first crossed the budget
when adding drawing. Profile surface handling and vertex uploads around
13360 before trying another state cache. For the end of combat and results
the game timer alone already exceeds the budget in these samples.
