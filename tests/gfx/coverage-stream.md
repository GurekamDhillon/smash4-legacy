# Vulkan coverage and stream readback after PR 181

Integration base `86dea0c88d70c2011ebcf21cbfd8a047b484ff1a`.
The two coverage choices now run on separate Vulkan devices in a
single headless process. Use `--draw coverage` with a private image,
game, input script and `--pictures`. Native coverage is first, fixed
coverage second, regardless of S4_FIXED_COVERAGE. This probe uses the
same headless bridge as CPU comparison. Keep scene clears off and use
native resolution for attachment checks.

The log identifies the first color attachment beyond the existing
SideBySide tolerance in each requested frame (channel error above
8/255 on more than 0.1% of pixels). It separately counts exact RGBA
differences on both screens. Missing or incompatible images count as
unwritten. It does not compare depth, external references or physical
presentation. Readbacks can change surface lifetimes and timings.
Exclude this mode from performance reports.

## Continuous route

Windows x64, UHD 630, US base v16 with update v304, two scripted pads,
Clang 23.1.7 x86-64-v3, previous local PGO profile, PSQ zero fast path.
Clang discarded stale profile records for changed functions. Hero's
adjacent PSQ codegen options were not enabled. Warm pipelines, no
scene clears, S4_HEAP_INDEX=1, S4_WIDE_BLEND=1, S4_THIRD_SCENE=1.
Default below refers only to coverage, not a stock or full-resolution
build. Same local extended input as indexed-match.md.

```text
--draw card --frames 14601 --from 14600 --draw-from-to 2490-14600 --warm-up 60
--pictures 2940,10580,11480,13144,13349,13351,13430,13763,14600
python -B tools/match_pacing.py RUN --costs
```

| Coverage / readback | Combat FPS / p95 ms | Results FPS / p95 ms | Rematch FPS / p95 ms | Late frames by interval |
|---|---:|---:|---:|---|
| Fixed / original | 55.42 / 27.228 | 39.66 / 37.203 | 45.13 / 31.147 | 4042 / 1156 / 1285 |
| Default / original | 53.57 / 28.263 | 41.65 / 34.496 | 49.99 / 24.350 | 4168 / 1155 / 1251 |
| Default / selective | 52.35 / 28.444 | 30.48 / 47.040 | 45.05 / 31.692 | 4965 / 1178 / 1399 |

Denominators are 7908, 1178 and 1438 frames. One run each with varying
host load. Offline fixture checks overlapped part of the default control.
Do not attribute changes in total throughput to any one code change.
All three ran 2,570,960/2,570,960 draws and matched final state and 18
sampled BMPs. Fixed vs default had 16 different lit-fraction rows,
first at 9097. Default vs selective had 20. Screen change flags matched.

The optional `S4_STREAM_FENCES=1` path tracks a conservative stream
output range for each batch. It submits an open producer when necessary
and waits on overlapping submitted producers before reading coherent
memory. The normal batch cycle still owns reset, retirement and timing.
A wrap can add an unnecessary wait. The trial used the same algorithm
before adding the opt-in switch. With default coverage the rematch
had 49 frames with over 1 ms of waiting vs 7 with selective waits.
At 13170 wait time dropped from 29.894 to 0.001 ms. End-to-end rates
did not improve, so the original synchronization stays on by default.

## Native coverage probe

```text
--draw coverage --frames 13431 --from 13349 --draw-from-to 13349-13430
--warm-up 60 --pictures 13349,13351,13430
```

The probe used the selective readback build above, S4_TRACE_SCANOUT=1,
S4_WIDE_BLEND=0, S4_THIRD_SCENE=0, S4_HEAP_INDEX=1 and S4_SCENE_CLEARS=0.
35,437/35,437 draws, zero approximations or omitted draws reported,
721 draw comparisons, no color difference beyond tolerance. Exact RGBA
counts on the two output images at each sample follow.

| Frame | TV differing pixels | GamePad differing pixels |
|---|---:|---:|
| 13349 | 0/2073600 | 0/409920 |
| 13351 | 0/2073600 | 0/409920 |
| 13430 | 0/2073600 | 0/409920 |

No divergent color attachment was observed under these conditions.
This does not resolve the earlier CPU-to-Vulkan discrepancy, test
Cemu parity or prove equality at every frame. The local TV and GamePad
samples show the countdown, both fighters, stage and HUD. Keep #78
separate. Physical refresh and latency remain unmeasured.

## Other checks

- 2511 CPU and 7661 Vulkan checks passed with fixed coverage and stream
  fences, including a two-export strip with active, submitted and recycled
  command batches. The runner now relinks Vulkan for CPU output checks
  because Pictures also references the comparison device factory.
- 12 adjacent PSQ tests passed including the native differentials.
- The private stage audit counted 110 stages, 185 forms, 458 ledges and
  3776 slopes. All 110 static restore checks matched. The outfit index
  reported 448 complete entries across 55 fighters. These are catalog
  and synthetic trajectory checks, not live collision or outfit approval.
- The local archive contains 123 content entries under the v96 add-on.
  The runtime AOC list still reports zero titles. Inventory does not
  establish ownership, availability or successful gameplay with add-ons.

## Extended rematch with the opt-in switch

The final binary used default coverage, S4_STREAM_FENCES=1 and the
same scaled settings as the continuous route. Simulation began at
zero and rendering resumed at 13103 with 60 warm-up frames. This is
a separate run from the full first match. The native comparison above
does not apply to the scaled timing run.

```text
--draw card --frames 25421 --from 25420 --draw-from-to 13163-25420 --warm-up 60
--pictures 13349,13351,13430,14600,14780,15800,17000,18400,19800,20500,20700,20900,21100,21500,21800,22500,23000,24000,25420
```

| Interval | FPS | p95 ms | Late frames |
|---|---:|---:|---:|
| 13163-14600 standard rematch sample | 55.24 | 20.956 | 1144/1438 |
| 14640-20500 active script to countdown | 53.87 | 21.075 | 5311/5861 |
| 20900-22500 victory through scores | 58.07 | 24.660 | 716/1601 |
| 13163-25420 including selection | 53.35 | 23.630 | 10143/12258 |

3,532,059 draws, zero reported omissions, approximations or scene clears.
38 private BMPs. TV showed final countdown at 20500, victory at 21100,
scores at 22500 and fighter selection by 24000, still present at 25420.
The standard sample ends before the scripted stick movement at 14640.
The default synchronization build also passed 7658 Vulkan fixture checks
without fixed coverage. Physical presentation has not been tested.

Stable 60 FPS, high refresh, media, external visual comparison,
physical controller checks and Hero's approvals remain open.

### Extended timing audit

Run `python tools/match_pacing.py <folder> --extended --costs` on the
13163-25420 script above. This prints all four intervals, including the
active portion beyond the original sample. Use `--extended --verify`
for the stricter check. In the recorded run both screens retained the
previous sample with zero swaps at 23240 and 23241 on the way back to
selection. The opening, active and scores intervals pass individually,
but verification of the full interval fails at 23240. The timing totals
include both frames. The cause of the missing swaps is unconfirmed.

### Comparing isolated windows on UHD 630

Use the same script, 640x360 third scene, wide blending, heap index,
default coverage, normal stream waits, scene clears off and frame
phases on. Run each executable separately, then use
`python tools/match_pacing.py <folder> --drawn`. Each range must have
exactly its own timer rows, both fresh screens and a visible change.
These timings exclude gaps and warm-up. The short combat and opening
rematch samples do not stand in for a complete match.

```text
--frames 14601 --from 14600 --draw card --draw-from-to 2673-3190,11201-12378,13163-14600 --warm-up 60
--pictures 2940,11480,13349,13351,13430,13763,14600
```

Two experiments were discarded. Direct storage-image restore in the
continuous route took 5465 ms for 1671 signed restores versus 2450 ms
in the earlier buffer run, despite matching 18 captures. A separate
Q12 conversion reproduced all 1024 RGB and four alpha codes and all
14 isolated captures. Its 1178 GPU restores took 1894 ms versus 1835 ms
in the paired control. Results averaged 45.22 versus 45.45 FPS.
Neither experiment ships. The new signed-target fixture evicts the
image before a partial overwrite and checks both halves after sampling.

The retained change reads the batch and its move timestamps together
after the fence. It removes 37,628 individual Vulkan query calls in
these three windows including warm-ups. Counts matched for every kind.
All 14 private BMPs, the entire screen log and the final frame record
matched. Both runs drew all 739,127 draws.

| Window | Control FPS | Batched FPS | Control / batched p95 ms | Control / batched late |
|---|---:|---:|---:|---:|
| Combat sample | 68.88 | 69.76 | 18.596 / 17.296 | 41 / 31 of 518 |
| Results | 45.45 | 44.49 | 25.850 / 26.220 | 1174 / 1176 of 1178 |
| Rematch opening | 56.67 | 57.67 | 21.635 / 20.084 | 982 / 929 of 1438 |

Mean host drawing ms went from 3.742 to 3.450, 6.662 to 6.584 and
7.072 to 6.897 respectively. Results game plus driver time rose from
15.312 to 15.864 ms. One pair cannot establish a sustained FPS gain.
The results phase still needs about 5.81 ms less per frame on average.
Profile game and driver work in 11201-12378 before changing the shader
again. None of the three intervals meets a steady 16.67 ms budget.

### Rerun after #196

Based on 2978466, same isolated windows and script as above with
S4_FRAME_PHASES and S4_GPU_PASSES unset. Third scene, wide blend
and heap index remain optional. The control drew all 739127 draws.
A trial omitting per-move GPU timestamps matched all 14 BMPs and
the screen log but fell to 65.77 / 43.73 / 56.29 FPS. It was removed.
Windows SDK macros introduced via movement_files.h collided with
fixture names. Undefining them locally in output.cpp restored both
2509 CPU and 7659 Vulkan checks.

A separate control used the same input and image without drawing
through frame 12378, with S4_FRAME_PHASES=1. The SIMULATION step
averaged 6.386 ms over 2673-3190 and 7.119 ms over 11201-12378.
The results step p95 was 8.096 ms with two late steps. The rendered
control averaged 20.207 ms per results frame, including 6.255 ms
recorded as drawing. The difference includes driver work, memory
contention and measurement overhead. It cannot isolate a single cause.

With S4_HEAP_INDEX=1 the allocator now narrows a free slot in place
when an allocation leaves exactly one remainder. The guest linked
list is updated as before. Run the standalone tests/os/heap_order.cpp
with the flag unset and set to 1. Both passed, including alternating
allocations at opposite ends of a middle hole and coalescing it again.

A local Clang -O2 fixture timed 200000 repeated 32-byte allocations
and releases in the first 256-byte hole before 384 separated 8-byte
holes. Six batches per process, control/change/change/control. Median
batch time fell from 69.23 to 50.50 ms. This is a synthetic workload.

| Interval | Control FPS | In place FPS | p95 ms before / after | Late before / after |
|---|---:|---:|---:|---:|
| Combat sample | 71.00 | 72.81 | 16.447 / 17.164 | 25 / 31 of 518 |
| Results | 49.49 | 50.79 | 22.991 / 22.482 | 1172 / 1157 of 1178 |
| Rematch opening | 60.17 | 60.93 | 18.865 / 18.393 | 585 / 574 of 1438 |

One headless pair on UHD 630. All 739127 draws, 14 private BMPs,
screen rows and final frame hashes matched. Combat p95 regressed.
The opening sample ends before scripted rematch movement. Results
still need about 3.02 ms less per frame on average. No stable 60 FPS
or external visual parity claim.

### Continuous two-match check on 671bb6e

Same optional settings as the #196 pair. Draw 2490-25420 with warm-up
60, --frames 25421 --from 25420. The two sets of picture samples above
plus 10580, 13144 and 13763 gave 48 private BMPs. All 5688862 draws
were issued. Both matches ran in a single process with zero scene clears.

| Phase | FPS | p95 ms | Late |
|---|---:|---:|---:|
| Combat 2673-10580 | 72.07 | 16.688 | 405/7908 |
| Results 11201-12378 | 49.06 | 22.591 | 1173/1178 |
| Opening 13163-14600 | 59.70 | 20.194 | 657/1438 |
| Active rematch 14640-20500 | 58.24 | 20.117 | 3375/5861 |
| Second victory and scores 20900-22500 | 64.85 | 21.699 | 708/1601 |
| Extended 13163-25420 | 56.63 | 23.050 | 7527/12258 |

The first five windows passed verify_window individually. The entire
record contains 40 frames without swaps outside those phases, including
13144. Standard --verify fails first at 2628 and --extended --verify
at 23240. Both 23240 and 23241 repeated the previous samples again.
Keep these failures visible. No presentation or steady 60 FPS claim.

All 18 samples overlapping the previous continuous control matched.
Against the separate long run starting drawing at 13163 with stream
fences enabled, final hashes matched and 28 of 38 BMPs matched. Both
screens differed at 13349, 13351, 13430, 18400 and 20700. The first
three matched the continuous control. Compare identical draw histories
and synchronization flags before attributing those differences.
No matched Cemu capture was available.

### Find missing swaps in the continuous route

Keep both run folders private. Use the same input, draw window, warm-up,
resolution, coverage, stream fences, timing instrumentation and scene
settings. Each folder needs the combined console output as `run.txt`,
the four standard text records and the same paired TV and GamePad BMPs.
The records do not store every environment flag. Only pass `--same-flags`
after checking both launch configurations.

```text
python tests/gfx/continuous_swaps.py private/control private/candidate --same-flags
python tests/gfx/test_continuous_swaps.py
```

The diagnostic checks the route, draw window and sample sets. It compares
the logged frame sums, totals, screen rows and decoded BMP pixels. Equal
rows can hide differences between BMP samples. Exit 1 means the strict
window check failed, a draw was omitted or the runs differ. Exit 2 means
the inputs could not be compared. Timing is informational. The first
budget crossing is cumulative game, host drawing and waiting time.
It cannot identify an individual GPU pass.

An optional local driver trace can write `GUEST_SWAP frame before after`
with the two values of `driver::pictures()` around the simulated step.
Only explicit rows are classified. A missing row leaves the guest delta
unknown. A zero delta means no new GX2 request that step. For a positive
delta with zero scanout swaps, trace the submitted command list through
`Scanout::submit` before attributing the gap to Vulkan. The CPU output
fixture checks that pending copies survive two held steps and reach both
displays on the next swap. It does not generate a replacement swap.

On the continuous control above, 2628, 23240 and 23241 took 14.538,
2.072 and 8.954 ms respectively. Both displays held their previous sample
on each step. Results averaged 14.231 ms game, 6.151 ms host drawing and
0.001 ms waiting. Their first budget crossings were 28, 1145 and 0.
Active rematch averaged 9.857, 6.979 and 0.333 ms with 4, 3034 and 337
crossings. No guest counter was recorded for this control.
