# Vulkan performance handoff for Hero and Claude

**Status — partial.** The scripted match, rematch and return to character selection ran headlessly. Stable 60 FPS and interactive presentation remain open. Keep `sixty-fps` active.

## Published work

Repository [seiiimy/smash4-legacy](https://github.com/seiiimy/smash4-legacy). Verified main at [f437c56](https://github.com/seiiimy/smash4-legacy/commit/f437c560efb6f24e806513c355bf1d235b822b65). See `tests/gfx/draw_bridge.md` for measurement details.

- `a9667f7` integrates Hero's changes through #126 and adds optional half-size rendering.
- `2d7533b` tracks CPU writes to MEM1 through texture flushes and rollback.
- `f359d79` adds optional third-size scene rendering to both launchers. Visible resolution is 640 by 360. The padded target uses 640 by 363 pixels. Crops, clears, sampling and tiled export account for scaling. Text and distant details get softer.
- Only third-size mode reuses rolling texture checks for the exact global GPU flush mask 0x0f. Keep the full refresh for 0x02 when drawing resumes. Broadening this exception produced 16 stale images during testing. Writes without CPU notifications may still appear late.

## Release test on i3-10105 and Intel UHD 630

Equivalent launcher settings were `--fast --third-scene --no-scene-clears`. Use a warm pipeline cache and the same extended replay. Draw frames 2673-3190, 5400-6000 and 13163-13763 with 60 warm-up frames per window. Run captures separately. Local evidence under `work/repo/private/p127-release` includes `times.txt`, `frames.txt` and `run.txt`. Game data and generated files stay local.

| Segment | Mean FPS | p95 ms | Frames over budget | Median game / drawing ms |
| --- | ---: | ---: | ---: | ---: |
| First combat | 64.84 | 19.19 | 76/518 | 10.91 / 3.37 |
| Later combat | 60.43 | 21.75 | 234/601 | 10.66 / 5.14 |
| Rematch | 55.16 | 21.99 | 426/601 | 10.56 / 6.98 |

Overall 59.66 FPS with 984/1720 frames within 1000/60 ms. All 380071 recorded draws executed. The final simulation state matched at 13763. This checks one state, not pixel equivalence. Simulation continued between windows with drawing disabled. No presentation or physical inputs were tested.

## Local CPU experiment

The isolated build in `private/p127-isolated/hot.ninja` enabled Hero's `S4_LOCAL_PSQ_ZERO` in eight compilation units. Runtime sources matched main. The measured binary stays local. The initial cache below selects the same eight units using the repository's existing CMake option. The repeat in `private/p127-hot-final` reached 61.62 FPS overall, 64.88 / 63.16 / 57.71 FPS by window. Late frames were 87/518, 170/601 and 300/601. Rematch p95 was 21.51 ms. All 380071 draws executed and state matched at 13763. Early combat p95 worsened to 20.91 ms. A single run and one matching state are insufficient to enable this by default.

### Configure the CPU comparison

On native Windows x64 with Clang, Ninja and x86-64-v3 support, add
`-C tests/gfx/uhd630-psq.cmake` to the normal CMake configure command
with your own generated sources in `S4_GENERATED`. Use a fresh build
directory under `private/`. For the control use another fresh directory
without the initial cache. Keep all other flags identical. Check for
`local-psq-zero` in the experimental configuration. The timings above
came from an isolated Ninja build before this cache file was added.

## Other evidence

- 68 launcher tests passed. Vulkan checks passed 7552/7552 for each of standard, half and third resolution after the resume fix. The game-file guard passed.
- Earlier half-resolution build in `private/p127-full` rendered through frame 25500, including menus. The final state matched. Inspected combat at 8500, rematch GO at 13430, scores at 22300 and character select at 25500. It executed 6043332/6043358 draws. The 26 omissions occurred during startup. Surface warnings remain. A concurrent build affected timings, so use this run for progression only.
- Half-resolution paired runs `p127-pair1` and `p127-pair0` passed the lighting comparison in both outputs across all three windows. Repeat this comparison at third resolution before declaring visual parity.

## Next steps

1. Profile the rematch starting around 13614, where 17 frames in a row exceeded budget. Drawing time doubled relative to early combat while median game time barely changed. Separate surface copies, vertex uploads and GPU waits before trying further changes.
2. Repeat with identical clocks and input. Compare tail latency, consecutive misses, draw counts, hashes and both outputs. Keep strict rendering as the reference.
3. Run the full replay with the final candidate. Validate interactive input, presentation and frame pacing separately when a visible test is authorized. Keep the 60 FPS milestone open until verified.

## Independent replay evidence for Hero

Two existing Windows headless runs report revision
`cd69310e282adf82c08a50cfd5f8316dee85d983`, the same Clang 23.1.7
build header, no missing system functions, tick zero, identical initial
memory and identical two-player input scripts (GamePad and Pro).
The card_check route supplies no saves. Console durations were 1536.0
and 1547.3 seconds. Both completed and requested 14320 pictures.
This is historical evidence for the recorded build. The log header
alone cannot attest to the current source tree or external save files.

The two complete logs matched byte for byte. All 14601 consecutive
rows from boot through 14600 agreed on pictures, memory, threads,
drawn and heard. There was no differing simulation frame. The
script reaches the first match, reselection and a second match.
Review this evidence for `repeat-match` separately from graphics.

Reproduce against two local card_check directories with these captures:

```text
python -B tools/audit_replay.py RUN_A RUN_B --samples 2490 2520 2940 3050 3160 3700 5500 8500 12600 12880 12900 12980 13010 13080 13250 13430 13540 13650 13775 13955 14065 14175 14400 14600
```

Exit 2 indicates matching simulation logs with RGB differences. Exit 1
indicates invalid evidence or a state mismatch. Exit 0 requires matching
logs and RGB for the requested nonblank pairs. Verify process exits,
saves, build provenance and route coverage separately.

The audit returned 2. Both runs issued 17903 draws and executed 17825.
All 48 sampled outputs were nonblank. Sixteen differed. The first
sampled difference at 13430 had a maximum channel delta of one in
TV bounds (400,187)-(418,195) and GamePad (178,83)-(185,86).
The largest channel delta across all samples was eight. No surface ID
was recorded. These sparse runs do not demonstrate continuous Vulkan
output, Cemu parity or sustained frame rate. Next capture the surface
history around 13250-13430 before assigning the difference to a shader.

### Continuous rematch follow-up

Two new independent headless runs used the same local fast executable,
the input script above, no saves, tick zero, third-size rendering, wide
blending, scene clears off and a warm cache. Both exited successfully.
The executable still reports the generated build revision cd69310.
The recorded revision does not identify subsequent renderer rebuilds.
Future card_check runs record a private executable SHA-256 and exit
code. The audit rejects partial, inconsistent or failed process records.
The direct launches here predate those records.

Both simulated from boot to 14600, warmed up drawing from 13190,
and logged every state from 13250 through 14600. All 1351 states
agreed with each other and the corresponding historical rows.
Each run executed 406503/406503 draws with zero reported approximations.
All 28 requested pictures per run were nonblank. Capturing and hashing
perturb timings, so these runs give no FPS verdict.

```text
python -B tools/audit_replay.py RUN_A RUN_B --window 13250 14600 --samples 13250 13300 13350 13400 13430 13460 13540 13650 13775 13955 14065 14175 14400 14600
```

Exit 2. RGB differed in 22/28 pairs. Both outputs matched at 13350
and differed at 13400 (TV max channel delta 5, GamePad 3). The
largest changed area was 0.064403% on GamePad at 13430. The largest
channel delta was 69 on TV at 13540. Instrument 13351-13400 for
surface identity and compare strict rendering before attributing the
cause. The two experiments differ in sampling and build settings.

### Rematch scanout and shared-page regression (df30e6e)

A one-level texture of at most 256 bytes occupies part zero of the
16-part rolling check. Testing a different part examines no bytes.
Two unrelated stores on its page followed by a write to texel five
without a swap or invalidate reproduced a stale red texel. The new
test failed once in 7557 checks before the fix. Recheck the single
tile on every reuse. Both strict and third-size Vulkan passed 7560
checks each including state restore, the reverse transition and
scanout source lifetime. Larger textures retain the rolling policy.

Six headless runs on UHD 630 used the same two-player script as above,
no saves, no pipeline cache file, no scene clears and 60 warm-up
frames before continuous drawing from 13250 to 13540. Each executed
88801 of 88801 draws. Each pair matched on all 191 simulation rows
logged from 13350 through 13540. The strict pair included scanout
tracing before the single-tile fix. The fixed pair used a matching
binary digest and both exited successfully. Pair comparisons below
are within modes. These are diagnostics with readbacks and concurrent
work, unsuitable for timing.

| Pair | Different RGB samples | First sample differing | Largest affected fraction | Max channel delta |
| --- | ---: | ---: | ---: | ---: |
| Third-size before | 20/28 | 13351 | 0.069282% | 69 |
| Strict before | 10/28 | 13391 | 0.015369% | 69 |
| Third-size after | 20/28 | 13351 | 0.048790% | 71 |

The synthetic fix did not eliminate the rematch difference. Each TV
capture at 13351 matched the corresponding pre-fix run exactly, while
the two runs disagreed with each other. On the fixed build the first
differing sample used TV source 0xf4001000 (1920 by 1088 backing) and
GamePad source 0x3d8dd000 (864 by 480 backing), mode 4, format 0x1a.
Set S4_TRACE_SCANOUT=1 to log guest sources at capture time. These are
final output surfaces. The originating draw is still unknown.
Next isolate draw order and intermediate color/depth reads at 13351.
Keep the visual and performance gates open.

```text
python -B tools/audit_replay.py RUN_A RUN_B --window 13350 13540 --samples 13350 13351 13356 13361 13366 13371 13376 13381 13386 13391 13396 13400 13430 13540
```

### Single-sample alpha coverage experiment

For diagnostics use `tools/card_check.py --fixed-coverage` with the same
route, resolution and cache settings. This sets `S4_FIXED_COVERAGE=1`.
Only draws with alpha-to-mask enabled use the new threshold. A sample
survives at alpha >= 0.5 and must still pass the guest alpha test.
Normal Vulkan coverage remains the default. Thin edges, foliage and
partially transparent effects can change. Compare with Cemu and hardware
before considering this rule for normal play.

On the 13350-13540 window above, two cold-cache third-size runs with
the experimental shader matched on all 191 state rows and 28/28
nonblank RGB pairs. Each executed 88801/88801 draws. The prior pair
differed on 20/28. This establishes repeatability for the sampled
frames only. Re-run the previous audit command with `--strict` to
require successful exits, matching executable fingerprints, the logged
input ID and no missing system functions.

A separate `--draw both` probe at 13351 with two warm-up frames showed
the CPU stopped omitting the alpha-to-mask draw at 13349. The CPU still
omitted draws 39 and 120 during warm-up (nonfinite arithmetic and guard
band). The first reported target mismatch at 13351 was draw 38 on
0xF4FF4000, format 0x19, with 76.91% of the intermediate surface over
the comparator threshold. Earlier omissions can affect this target.
The figure does not describe the final screen. CPU and Vulkan parity
is still open. CPU output checks passed 2419/2419 with the experiment,
Vulkan passed 7563/7563 enabled and 7560/7560 disabled.

## Review request for repeat-match on 13e6a35

Two independent headless processes used the same optimized Windows x64
binary, unchanged private USA base and update, no save folder, tick zero,
GamePad on slot 1 and Pro on slot 2. Both reported release revision
13e6a35022503c5a43ed43a79e907292e051f047, exited with code zero
and logged zero missing system functions. The private executable
fingerprints matched. The recomputed input ID matched both headers.

All 14601 consecutive rows (0-14600 inclusive) agreed on picture count,
memory, threads, drawing and audio. The complete logs were byte-identical.
There was no first simulation mismatch. Both runs requested 14320
pictures. The route covers boot, combat, time, results, reselection
and rematch. This supersedes the shorter interval for review.
Both runs used third-size rendering with wide blending, no scene
clears, default alpha coverage and sparse graphics. Each issued
10656/10656 draws. All 32 image pairs were nonblank. Eight pairs
differed in RGB, first at 13430. The strict audit returned 2 for the
images after verifying the entire state sequence.

```text
python -B tools/audit_replay.py RUN_A RUN_B --strict --samples 2490 2940 3050 3700 5500 8500 10580 11480 11800 12600 12980 13351 13430 13540 13763 14600
```

### Extended fixed-coverage runs

A separate pair with the experimental coverage implementation in
be472da drew continuously from 13250 to 14600 after 60 warm-up frames.
It executed 406503/406503 draws per run. The strict audit returned 0.
All 1351 state rows and 42 sampled nonblank RGB pairs matched.
This verifies consistency between runs on this machine. The CPU
intermediate target discrepancy, Cemu comparison and physical
presentation remain open. The default renderer and tracker rules
are unchanged.

```text
python -B tools/audit_replay.py RUN_A RUN_B --strict --window 13250 14600 --samples 13350 13351 13356 13361 13366 13371 13376 13381 13386 13391 13396 13400 13430 13540 13650 13775 13955 14065 14175 14400 14600
```

### Follow-up frame times

Same executable and input route in all three sequential runs. Warm
pipeline file, no pictures requested, third-size rendering, 60 frames
of warm-up per window, no scene clears. Each final state at 13763
matched the reference. The table uses frames 2673-3190, 5400-6000 and
13163-13763. Late means more than 1000/60 ms.

| Coverage | Early FPS | Later FPS | Rematch FPS | Overall FPS | Late / 1720 | p95 ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Fixed A | 49.59 | 44.49 | 41.51 | 44.75 | 1383 | 37.14 |
| Fixed B | 48.63 | 51.14 | 50.50 | 50.14 | 1320 | 29.21 |
| Native | 44.10 | 48.50 | 50.06 | 47.59 | 1368 | 32.18 |

No stable 60 FPS result. Fixed B spent a median 11.36 ms in the game
and 7.22 ms drawing during rematch. The variation between repeats
precludes a speed claim. These headless runs exclude display latency.

### Rematch guard band and vertex upload (e43d70a)

The CPU rejected a visible primitive whenever one projected vertex
exceeded the raster guard band. Two synthetic cases failed before the
fix (left edge, both vertical edges). Both now pass. Extreme triangles
are clipped in homogeneous space before projection. Ordinary triangles
keep the original depth and eye clipping.

A headless CPU and Vulkan comparison at 13351 used fixed coverage,
native resolution, no scene clears and two warm-up frames. The CPU
comparison binary included the clip change before the vertex upload
optimization. Both final state rows at 13350 and 13351 matched the
previous probe. The report now contains two differences in 23 compared
draws, down from three. The guard band omission at 13349 draw 120
disappeared. Draw 39 still failed on the CPU. The first intermediate
color mismatch at 13351 draw 38, 0xF4FF4000, format 0x19, measured
69.77% over threshold versus 76.91% previously. These numbers refer
only to that intermediate surface. The omitted earlier draw can affect
this measurement.

The Vulkan path now computes active vertex spans once for both
ordinary draws and stream output. The same ranges are used for
synchronization, ring sizing and upload. The new case binds 128 MiB
and reads four vertices. The Windows card test now compiles the
current Vulkan source instead of linking an old fixture object.

Timing on UHD 630 repeated the three windows above with fixed coverage
at third size and warm pipeline storage. These local relinks use the
old generated fixture with its embedded 13e6a35 revision label.
The label alone cannot identify a renderer patch.

| Renderer changes | Early FPS | Later FPS | Rematch FPS | Overall FPS | Late / 1720 | p95 ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Vertex spans (e43d70a) | 46.12 | 43.77 | 45.14 | 44.94 | 1476 | 34.69 |
| Plus resident pages (99ae293) | 50.96 | 49.48 | 39.37 | 45.77 | 1466 | 31.97 |

The resident page change checks guest writes before skipping fully
present data. Both runs issued 380071/380071 draws and reproduced
the earlier final state at 13763. Both logs still reported 13 cases
of the game overwriting a drawn surface. In the second run 600 of
601 rematch frames exceeded 16.67 ms. Medians were 14.05 ms in
simulation and 9.57 ms drawing. Neither run establishes a speedup
or stable 60 Hz. These windows exclude display latency.

### Isolating the omitted shader

A separate probe selected 13349 itself with zero warm-up, fixed
coverage, no scene clears, CPU plus Vulkan at native resolution.
This compares more draws on that frame than the warm-up probe.
With the opcode diagnostic the CPU stopped at draw 39 on OP2 102
(IEEE reciprocal). Draw 205 differed on 0xF4FF4000, format 0x19,
by 69.92% over threshold. Two differences in 190 comparisons.

Allowing saturation and legacy zero products alone still stopped
draw 39 on an invalid ALU input. The CPU now also propagates signed
infinity through supported floating-point arithmetic, while rejecting
invalid final positions and colors, NaN arithmetic and nonfinite
float-to-integer conversions. The repeat at 13349 had one difference
in 190 comparisons. Draw 39 was no longer omitted. The final state
row matched exactly. The remaining difference was draw 205 at
0xF4FF4000 (69.91% over threshold). Check the prior target contents
and blend inputs for that draw, including texture 0 at 0xF57EC000.
This does not establish final screen parity. Windows checks with
fixed coverage passed 103 shader, 2423 CPU output and 7567 Vulkan
output checks. The timing runs predate the CPU shader changes.
