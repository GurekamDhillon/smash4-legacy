# Timed checkpoint peers

## Heap traversal during corrected steps

An instrumented partial-title sweep on 22368e2 counted 8,744,770
calls to the OS word reader inside 12 corrections. Searching for an
allocation and finding the sorted insertion point for freed space
accounted for 7,751,262 calls. Reusing the original block's neighbors
when splitting, and considering the tail directly on free, reduced
total reads to 5,775,168. The allocation search order is unchanged.
Both builds matched 96 reference points apiece. These counts measure
work in the seven steps only. They do not predict elapsed time.

The `heap_order` test in the session suite checks fragmented heaps with
8 and 384 holes. It checks list order, coalescing, both split directions,
restored memory and the number of reads at the tail. A separate local
comparison with the prior allocator matched 150,840 operations including
returned addresses, heap bytes and dirty pages.

## Paired load and store experiment

On the short partial-title route, 252 out of 1,340 execution samples
inside the seven steps landed in paired floating-point transfers
(146 loads and 106 stores). This is a sampling estimate. A private
experiment combined contiguous two-lane transfers, translation within
a single locked cache bank and a different conversion on stores.
The default build is unchanged.

Four separate WATCH runs used the same 1,525 generated objects, input
script, reference and compiler options. The scalar control was 412d11c.
The experimental build was based on b218bba. Two orders compared the
same start, port and repetition, including neutral and held predictions.
All 1,920 reference checks agreed. All 240 corrections changed output.

| Profiled measurement | Control | Experiment |
|---|---:|---:|
| Median thread cycles for seven steps | 253.04 million | 230.18 million |
| Median restore plus seven steps | 79.62 ms | 78.81 ms |
| 95th percentile | 110.18 ms | 116.03 ms |
| Maximum | 143.95 ms | 174.62 ms |
| At or above 12 ms | 120/120 | 120/120 |

The experiment used fewer simulation cycles in 85 of 120 paired trials.
Only 19 of 60 keys were faster in elapsed time in both orders. In two
trials restore alone exceeded the deadline. Even dividing simulation
time by ten while keeping each measured restore would leave 19 misses
in the experimental series. Profiled partial-title results cannot
establish real-match speed or justify switching the default.

For a separate diagnostic with all four logs captured using
`--step-profile`, use the following command from the repository root.
The ordinary comparison still rejects instrumentation. This option
requires all seven thread counters and the restore counter for each
trial and rejects mismatched headers and slice sampling.

```text
python tests/rollback/compare_sweeps.py --allow-cross-revision --step-cycles A1 B1 B2 A2 REFERENCE 3000 60 5
```

## Optimized Windows build at 412d11c

All four Release executables linked from one set of 1,525 generated
objects. The build used Clang 23.1.7, x86-64-v3, return checks and
full page digests, without slice profiling. The direct peer rejected
the update-only installation before entering the delay matrix.

The following measurements use only the short **partial-title** route.
They establish neither live fighter control nor online performance.
The six-window sweep used the same recorded inputs and the older
a1cba17 reference explicitly for a cross-revision comparison. Each pad
changed state on all 30 trials. All 480 comparison points matched.
In the separate same-build preview probe two straight processes agreed
on 126 rows. Of 840 predicted steps, 46 of the 120 predicted endpoints
had different drawing commands. Correcting the input restored all 120
endpoints and confirmed all 120 frames without a difference.

| Restore and seven steps, ms | Samples | p50 | p95 | Maximum | At least 12 ms |
|---|---:|---:|---:|---:|---:|
| Six-window sweep, FULL | 60 | 105.001 | 211.236 | 468.781 | 60 |
| Six-window sweep, WATCH | 60 | 107.170 | 219.741 | 462.704 | 60 |
| Sliding preview, FULL | 120 | 92.245 | 173.997 | 352.703 | 120 |

In the sweep, the seven steps alone missed the deadline 60 times.
Their median was 103.370 ms. Restore alone had a median of 1.953 ms.
The per-step state checks cost a further 785.854 ms at the median
across seven steps, outside the timed replay. These figures come from
a shared workstation under variable load. Percentiles are measured
independently and should not be added.

The WATCH comparison rebuilt only the save implementation and cost
runner, reusing the same generated objects. All 480 comparison points
again matched, with 30 responsive corrections for each player. The median
for hashing seven steps fell to 32.767 ms. The median for the enclosing
seven-step workload including checks fell from 897.194 to 154.011 ms.
All 60 sets of seven simulation steps still missed 12 ms even excluding
restore. This single sequential comparison supports testing WATCH further
on Windows. It cannot establish a gameplay speedup. Keep FULL as the
portable reference.

## Startup alignment and replay diagnostics after 821639c

The isolated helper build exited before printing its first measurement.
Its linked dirty-page table was eight bytes off a 16-byte boundary. The
initialization loop used an aligned 16-byte load at offset zero. The
control had no offset. A private relink with 64-byte alignment restored
the expected address and passed 60 changed corrections, eight reference
comparisons per correction. Keep the alignment on the declaration and
every definition. Rebuild the runtime and consumers together.

This was a correctness run under contention. Its scheduling changed during
warmup. Median restore plus seven was 94.39 ms, with a maximum of 186.25 ms.
All 60 missed 12 ms. Do not use it to rank builds. The helper experiment
remains private. The shared fix concerns storage alignment only.

In the separate fixed packet test, both seats ran 120 ticks under 16 extra
queue offsets at 0, 40, 80 and 120 ms one way. On the drift script at 80
and 120 ms combined, immediate, broad coalescing and strict old drift used
42,753, 38,971 and 39,021 replay steps respectively. All three used 19,112
on the button-heavy script across all delays. The strict variant preserves
threshold and direction checks after harmful samples. Confirmed pad bytes,
first-use input and commit ticks matched. Speculative output can still
differ. These are work counts on synthetic inputs. Keep immediate as the
default until actual latency and game results are available.

Optimized Windows build c7ba2cc, WATCH, private partial-title input. The two peers used UDP loopback on one PC. Each comparison booted a separate linear reference and replayed the same prefix through tick 2999. All four runs agreed on the initial hashes, build, route and checkpoint. Each side then received its own scripted input for 48 ticks. Early samples are simulated one tick ahead with deliberate errors. No packet faults were injected.

| One-way delay (ms) | Early input | Confirmations | Corrections | Replayed frames | Ticks at least 12 ms | Worst correction tick (ms) |
| ---: | --- | ---: | ---: | ---: | ---: | ---: |
| 120 | Immediate | 96 | 39 | 234 | 39 | 165.83 |
| 80 | Immediate | 96 | 39 | 164 | 39 | 117.17 |
| 80 | Group late stick updates | 96 | 35 | 135 | 35 | 114.84 |
| 80 | Off | 96 | 28 | 137 | 28 | 128.54 |

All 384 confirmations matched, including the muted audio check. All 141 correction ticks missed 12 ms. At 120 ms each peer measured four seven-frame corrections with a forward step. The two median tick costs were 139.30 and 148.80 ms. The clock includes saves and hashes. These are different from [restore plus seven steps](TIMING-48.md).

At 80 ms the experimental policy replayed 29 fewer frames than immediate hints but only two fewer than disabling hints. It also triggered seven more corrections than disabling hints. No change of default or claim of a latency win is justified by this short route. Background load varied and the timing excludes network transit and display.

Follow [the profiling guide](PROFILING.md) to repeat with the same private route. For 80 ms use separate reports for default, `--coalesce-late-stick` and `--no-early`. A separate synthetic matrix confirmed 1,152 outputs across six schedules and two settings. None of these results replace full-match or two-PC validation.

## Local CPU comparison at e2c56cc

Partial title only. Median restore plus seven steps fell from 78.28 to 58.83 ms across 60 trials per build. All 960 comparisons agreed. The CMake rebuild matched another 240 outputs at 54.82 ms median. All 150 trials missed 12 ms. Real-match timing remains open.

With the same incomplete base and reference, compare local, portable, portable, local in order. Each block covers ticks 3000, 3060 and 3120, both player slots and five repeats. Each trial checks eight points. Pooled nearest-rank medians use 60 samples per configuration. The fastest trial in the comparison took 48.66 ms. These timings exclude the next forward frame, network and rendering. Host load varies.

Pass -DS4_LOCAL_HOT_UNITS=ON to CMake on the test host to tune five translation units. Keep this build local. The separate 30-trial rebuild had a p95 of 69.03 ms. Its revision carries the -localcpu suffix, so only allow cross-revision comparison when deliberately checking against the same portable reference. Use OFF for portable builds.

## Profile-guided compilation diagnostic after PR 56

Trained the five local units on a single partial-title window at 3000, then compared a separate profile-use build with the local CPU option across starts 3000, 3060 and 3120. Each build matched 240 reference points. All 60 restore-plus-seven samples missed 12 ms. Profile-use median and p95 were 115.17 and 304.04 ms. Local CPU median and p95 were 117.70 and 161.14 ms. Other work overlapped and the trial was sequential, so the small median difference does not establish an improvement. The first window overlaps training. Keep the experiment private and leave defaults unchanged.

## Seven steps on the CPU match route after a1cba17

The partial archive route has a scripted two-player fight visible in the CPU
preview. Rebuilding its headless reference matched 220 consecutive frames
from 2940 and all 31 restores. This test has no live pads, network or display.
Windows x64 on an i9-9900K used Clang 23.1.7, optimized code, checked
returns, source slots and WATCH. Starts were 3000, 3060 and 3120, both ports,
one warmup and five measured repeats per port. Each correction checked
eight outputs including the forward step against the straight run.

The extra step profiler showed a distributed cost. On the paired RAM run,
median step times in order were 8.77, 9.52, 9.69, 9.99, 9.45, 8.28 and
8.91 ms. These are separate position medians. The 30 observed sums with
restore had a median of 68.95 ms. Every instrumented configuration missed.

Two separate uninstrumented comparisons ran in baseline, candidate,
candidate, baseline order. Values are nearest-rank milliseconds over 60
trials per row. The first three times include one restore and seven steps.
The full tick includes the checkpoint and hash work and the forward step.

| Comparison | Configuration | Median | P95 | Maximum | Full tick median | Misses |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| RAM | Standard | 99.66 | 158.93 | 472.18 | 168.59 | 60 |
| RAM | Paired RAM only | 114.46 | 148.49 | 184.63 | 201.55 | 60 |
| Combined | Standard | 128.81 | 229.88 | 276.20 | 221.56 | 60 |
| Combined | Local CPU, paired RAM and rounding | 81.23 | 122.65 | 148.30 | 142.46 | 60 |

All 1,920 compared points agreed. Host load varied. The fastest standard
sample in the combined comparison was 54.14 ms, faster than the fastest
candidate at 57.67 ms. The second comparison changes CPU flags as well
as the helpers. Neither comparison isolates a reliable production gain.
Both local options remain off by default. See [profiling](PROFILING.md)
for the opt-in build. A complete title, independent peers and the real
10,000-correction test are still outstanding.

Recompiling just the seven affected objects with the final CMake flags
and linking against the unchanged optimized objects matched another 240
points. That separate run measured 152.32 ms median, 208.22 ms p95 and
255.30 ms maximum. It missed in all 30 cases. The lower combined median
above did not hold across runs.

## Press and release windows after PR 64

In the same partial GamePad-Pro route, the two controllers press A at
3010 and release at 3016. The earlier timing windows do not include
either transition. For the first two rows below, prediction still changes
the horizontal axis. The third holds the tested seat's actual pre-press
pad state over both edges, leaving the other seat on the script.

| Starts | Prediction | Step profiling | Changed / measured | Matching outputs | Median ms | P95 ms | Max ms |
| --- | --- | --- | ---: | ---: | ---: | ---: | ---: |
| 3007 and 3015, standard | Opposite X | On | 20 / 20 | 160 / 160 | 223.33 | 547.20 | 661.00 |
| 3007 and 3015, local step math | Opposite X | On | 20 / 20 | 160 / 160 | 156.26 | 266.23 | 532.57 |
| 3010, local step math | Previous pad | Off | 10 / 10 | 80 / 80 | 163.91 | 237.10 | 237.10 |

All 50 restore-plus-seven samples exceeded 12 ms. The 3010 trial measured
162.69 ms median for simulation alone. The machine was busy. These runs
cover different inputs and have different instrumentation. Do not pool
their timings or extrapolate a speedup.

An independent read-only probe matched the same 220 original and 220
replayed ticks, including the ordering of observed calls. Two candidate
status routines ran in every tick. Withholding P1's press removed the
observed combo calls at that tick. Withholding P2's press changed status
calls. Neither result identifies a stable controller-to-actor mapping
or verifies the motion state that an adapter would have to change.

The second observer ran 580 ticks in one process. It checked 220 original
and 220 restored ticks, then repeated five input variants over each of two
seven-tick intervals in both orders. All 70 pairs agreed in reverse order.
Two persistent receivers each emitted a marker once per tick. Suppressing
one seat's A press suppressed the corresponding transition at 3010, while
delaying it shifted just that transition to 3011. Releasing versus holding
changed memory and thread hashes without a selector change. The marker
also occurs without A, so it cannot identify an attack. Swapping device
assignments, changing stocks and comparing independent actor state are
still required. Do not use these markers as write targets.

### Six windows from one startup

For repeated diagnostics with the same binary, script and data, add
`--match-sweep` to both commands. Preserve the separate linear reference.

```text
correction_cost IMAGE SCRIPT 3000 3 60 5 GAME PARTIAL_ARCHIVES --match-sweep
python tests/rollback/correction_cost.py LOG REFERENCE 3000 3 60 5 --match-sweep
```

Direct stdout from the first command to LOG. Omit PARTIAL_ARCHIVES when
using a complete installation. A pending input is held through the window
at 3010. The other starts (3000, 3007, 3015, 3060 and 3120) perturb X.
For another script, locate the relevant press and release first. The
offsets are fixed relative to the first frame and do not detect inputs.
The stride must be at least 23. Do not combine with `--hold-last`.

Overlapping windows rewind to the preceding corrected trajectory. Each
still runs a new eight-frame oracle, both warmups and every measured
prediction for both seats. With five repeats that is 60 trials and 480
comparisons. The three original commands advanced 9,121 ticks outside the
windows. The sweep advances 3,089 and adds three boundary restores outside
the measured intervals. This saves startup work only.

The reader requires the initial memory digest, script ID, zero start time,
all six headers and all reference rows to agree. To compare against a
different binary revision explicitly, use `--allow-cross-revision`. Mixed
revisions inside a sweep are always rejected. The pooled `phase_ms` and
`load_plus_seven_ms` use nearest ranks. Each combined sample adds the
restore and step times from one trial. Existing per-window three-value
arrays retain min, ordinary median and max. Optional `--step-profile`
counters and scheduler slices are diagnostic. The sweep cannot certify
a match, network quality or the 10,000-correction timing requirement.
Pooled costs include inert predictions. The response flag counts a change
to memory or drawing during speculation. An audio-only or thread-only
change does not set it. Check `responsive_by_port` in each window before
drawing conclusions. Corrected comparisons still check all four hashes,
the picture counter and the frame number.

With `restore-cycles=1`, each step row ends with the calling thread's
cycle delta across restore, including the wall-clock timer reads. Compare
`worst_restore` with the distribution of `restore_cycles` to investigate
elapsed-time spikes. Cycles alone cannot distinguish waiting from clock
changes. `load_plus_seven_cycles` adds the restore and seven step deltas
for the same correction only when all eight readings are available.
Older profiles and platforms without thread counters still report wall time.

### Scripted seat routing

An independent probe checked 1,028 ticks including 224 variants run in
both orders. Reversing the scripted host source while keeping each guest
device unchanged reproduced all 112 paired observations. The receiver
followed the seat. P2's A and X had identical observed selectors for four
ticks even though memory and thread hashes differed on all four and
audio differed on three. P1's A and B shared a status sequence despite
different combo and draw observations. These tests support scripted seat
routing only. An action discriminator and physical device and actor
checks are still required.

### Matched CPU experiment on the six windows

Use the same unprofiled settings four times. Alternate builds in A, B,
B, A order. Keep the start, stride and repeat count the same. Compare
all four against one straight reference.

```text
python tests/rollback/compare_sweeps.py --allow-cross-revision A1 B1 B2 A2 REFERENCE 3000 60 5
```

The reader rejects duplicate timings, mixed digest modes, unknown revisions,
inconsistent predictions and changes in which trials elicited a response.
It pairs the same window, seat and repetition before pooling raw samples.

On the incomplete WATCH route, A used the previous local step math and B
used the new factor fast path in the same five translation units. Both
reused the same baseline objects and a separate straight reference from
`a1cba17`. All four runs used one logical processor. Both revised and
portable math checks agreed on 1,180,224 factor and rounding cases plus
300,020 multiply-add and multiply-subtract triples per build.

| Cost in ms | A p50 | B p50 | A p95 | B p95 | B faster |
| --- | ---: | ---: | ---: | ---: | ---: |
| Restore and seven simulation steps | 174.18 | 99.46 | 532.07 | 190.72 | 106/120 |
| Seven simulation steps | 166.59 | 96.47 | 520.42 | 188.08 | 108/120 |
| Through the seventh hash, with checkpoint capture | 259.20 | 144.04 | 777.58 | 264.56 | 107/120 |

Each run measured 60 responsive corrections. All 1,920 compared outputs
matched and all 240 corrections exceeded 12 ms. Even the fastest combined
sample took 46.85 ms. Individual combined medians were 188.74, 99.59,
97.77 and 155.69 ms. Contention varied considerably. Hashing, which was
unchanged, also varied from a pooled median of 52.54 ms in A to 31.81 ms
in B. Keep the optimization opt-in and repeat on a quiet host.

### Read-only input checks on the same partial route

The extended run retained 1,196 observations and added 48 input sequences
in two source assignments and two replay orders for seven ticks each,
2,540 observations total. Both seats gave the same distinctions. X and Y
shared a first-tick signature. B plus X matched B alone, A plus X matched
A alone, and A plus B differed from all three isolated signatures.
Moving an initial press one tick later moved the signature with it.
Holding or releasing and immediately pressing again did not repeat it
inside this window. Simultaneous different commands on the two seats
retained their respective signatures.

This rules out treating the observed values as a raw held-button mask.
It does not identify a fighter action, prove a button binding on hardware
or authorize writes. Repeat at independently identified state transitions
and compare against an independent gameplay observation before binding.

### Seven-step breakdown after PR 67

On the same partial CPU route, a private experiment avoided the second
dirty-page write for a 32-bit store confined to one page. It preserved
16,384 RAM cases, seven mapper handoffs and 1,920 sweep comparisons.
It won only 43 of 120 paired corrections. Restore plus seven steps had
a median of 77.26 ms on the existing factor build and 113.39 ms in the
experiment. The seven steps alone were 75.09 and 111.10 ms. Including
the six captures and seven hashes gave 111.57 and 164.51 ms. All 240
corrections missed 12 ms. Host load varied widely. Keep the baseline.

With scheduler slice and step profiling enabled on the factor build,
60 responsive corrections passed 480 output comparisons. The nearest-rank
medians over all six windows were as follows.

| Step | 1 | 2 | 3 | 4 | 5 | 6 | 7 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Elapsed ms | 10.64 | 10.31 | 8.55 | 10.24 | 11.08 | 10.59 | 9.18 |
| Thread cycles in millions | 34.49 | 32.98 | 30.45 | 34.93 | 36.86 | 35.97 | 32.16 |

The median trial consumed 236.19 million thread cycles in seven steps.
Scheduled slices occupied 99.08% of total step wall time. A slice's
return address identifies a yield boundary and cannot localize the cost
within that slice. Profile runs include instrumentation overhead. The
sweep report pools individual steps across starts and excludes trials
with missing cycle counters from the summed cycle distribution. Keep
uninterrupted correction time separate from peer verification cost.

In a second partial diagnostic we also timed uninterrupted restore and
seven steps, checked the seventh and eighth endpoints, rebuilt the exact
prediction and ran all the ordinary interleaved checks. Across 60 matched
trials the uninterrupted median was 106.47 ms and the interleaved restore
plus steps median was 118.14 ms. All 120 measurements missed 12 ms. The
uninterrupted path ran first and was faster 37 times. This fixed order
and host contention prevent attributing the difference to write tracking.
Do not omit captures or hashes from peer verification.

### Local transfer comparison

On the same partial two-seat CPU route we ran the factor build, two
transfer runs and the factor build again. Both builds used WATCH mode.
The only code change under comparison was the single transfer helper
in five hot units. The 120 responsive pairs matched 1,920 reference
points. The transfer build won 101 pairs on restore plus seven steps.

| Time in ms | Factor | Transfer |
| --- | ---: | ---: |
| Seven steps p50 | 89.60 | 63.02 |
| Restore plus steps p50 | 92.88 | 65.31 |
| Restore plus steps p95 | 213.20 | 112.01 |
| Restore plus steps maximum | 272.71 | 184.14 |
| Seven-step interval including capture and verification p50 | 131.00 | 93.13 |

All 240 corrections missed 12 ms. CPU load changed considerably and
memory pressure interrupted the series before the first transfer run.
In a separate reverse-order run with the step profiler on, the same
1,920 checks matched. The transfer build used fewer thread cycles in
only 47 of 120 pairs. Median seven-step cycles rose from 233.38 million
to 254.45 million. All seven individual step medians also increased.
The lower wall times did not establish a CPU saving. Keep the portable
default. Repeat on a quiet host with verified gameplay, matching inputs
and a new reference. See [local CPU options](PROFILING.md#local-cpu-comparison).

### Locked-cache access comparison

A count-only trace of 420 corrected steps on the partial route recorded
36,177,560 direct scalar accesses outside ordinary RAM. They were all
four-byte locked-cache accesses, 17,712,900 reads and 18,464,660 writes.
This count excludes span and DMA operations. It describes only these
six windows. The private alternative specialized the four-byte region
lookup. Both mappers passed 477 boundary probes and 30 transfers.

We ran **separate uninstrumented** WATCH sweeps in baseline, alternative,
alternative, baseline order. Each build processed the same 120 responsive
corrections. All 1,920 reference points matched. The alternative won 41
of 120 pairs, including only nine of the 60 matched cases in both orders.
Every correction on both builds missed 12 ms. Keep the existing mapper.

| Restore plus seven steps, ms | Baseline | Alternative |
| --- | ---: | ---: |
| Minimum | 42.63 | 42.09 |
| p50 | 62.62 | 70.03 |
| p95 | 97.01 | 133.84 |
| p99 | 140.31 | 236.54 |
| Maximum | 187.17 | 254.82 |

The reverse-order run separately measured thread cycles with profiling
enabled. It matched another 1,920 points. Median cycles over seven steps
were 271.57 million on the baseline and 286.66 million on the alternative.
The alternative used fewer cycles in 58 of 120 pairs. Host load reached
100% during the repeat. These measurements do not establish a saving
or predict real gameplay performance.

The baseline median restore was 1.82 ms. The seven steps took 60.93 ms
at the median and made up 97.05% of elapsed correction time at the median.
Holding each restore fixed and dividing its simulation time by ten still
leaves four misses. The worst trial had 1.9748 ms of restore and 185.197
ms of simulation. It needs more than 18.47 times the simulation throughput
to fit. This projection excludes capture, verification and display.

When checking a scheduler profile, the analyzer now rejects duplicate or
out-of-order buckets and requires all calls and time to be accounted for.
Only a full list of 40 buckets (512 for detailed logs marked
`cap=512`) can omit a tail. No omitted bucket may
exceed the last printed duration. Times can tie, including at zero.

### Full-title owner check

Keep the full US title, build products, controller inputs, proofs and
traces on the machine that owns them. The December 24 progress note
records a v16 base with the v304 update on Seimy's machine. Confirm
current availability locally. Never send the archive.

1. From the reviewed Git checkout, use Python 3.11 or later and a local
   complete US WUA or the parent of the extracted base and update folders.
   This command builds `headless`, `rollback_trial` and `correction_cost`
   together in Release mode with profiling disabled. It stops before replay.

   ```text
   python tools/build_game.py --game "<complete title>" --folder private/complete --full-route-build --jobs 2
   ```

   If you also plan to run scripted peers, add `--peer-deps "<local dependencies>"`
   on the **first** build. The dependency directory must contain the ENet
   and Monocypher sources described in the [session guide](../session/README.md).
   All four executables then share one compilation of the game. Switching
   between the three- and four-runner configurations uses different build
   directories. With peers, change the replay command below to
   `--bin-dir private/complete/build/peers/driver`. The title peer itself
   is one level up, in `private/complete/build/peers`.

2. Set the match timer to **at least three minutes** and record two active
   players for at least 10,006 consecutive gameplay frames after GO at 60 Hz.
   Keep both pads connected. Exclude pauses, menus, results and rematch
   transitions. The two-minute preview pauses at frame 3190 and cannot
   cover this range. The first 10,000 frames supply confirmations and the
   remaining six supply lookahead. The sweep's eighth tick must also fall
   inside the reviewed range. Have an independent reviewer confirm gameplay
   and supply the inclusive range, hashes and local proof described by
   `python tests/rollback/full_route.py --help`. A shorter independently
   reviewed segment can be checked early with `--diagnostic`.
3. Print the plan with a fresh output directory and inspect it locally.

   ```text
   python tests/rollback/full_route.py --game "<complete title>" --image private/complete/generated/image.bin --bin-dir private/complete/build/game --script private/inputs.txt --review private/review.json --out private/owner-01
   ```

   Add `--run` only to execute a trusted
   build. It runs two straight traces, a rewind trial and a six-window
   sweep. The analyzer uses `--straight-reference` with `--match-sweep`
   to check both fresh straight logs and the trial receipt against one
   another. It requires a full-route receipt and a matching revision.
   Check `responsive_by_port` as well as the combined timing. Each pad has
   30 chances to change state across six windows. A missing response is
   reported as zero, even if the other player responded every time.
   `both_players_responsive` means at least one changed prediction per pad.
   It cannot establish fighter control or gameplay on its own. The two
   miss counts distinguish slow simulation from restore plus simulation.
   Straight logs end in `complete` without a restore count. Keep the
   original restore footer requirement for independent restore checks.
   A WUA directory listing cannot prove a successful mount. A
   complete layout and a matching log cannot establish match identity.
4. Share only revision, environment, reviewed range, controller roles,
   aggregate timings, changed inputs and any first failing frame. Keep
   hardware, two-PC networking and release sign-off separate.

Rebuild `headless`, `rollback_trial` and `correction_cost` together.
The version 2 sweep header records the compiler, build configuration and
selected options. A full-route check requires these to match the straight
logs as well as the revision. Older version 1 sweeps remain usable for
diagnostic comparisons. A switch to the fallback digest fails the trial.

Read the timing fields separately. `trial_ms` measures the continuous
restore and seven replay steps in the independent trial. The additional
60-sample sweep reports the sum of the isolated restore and simulation
intervals in `sweep_ms`. Its `phase_ms.seven` includes checkpoint captures,
hashes and checks between steps, and `phase_ms.full` includes the next
forward frame too. Each reports its own count at or above 12 ms.
`responsive_sweep` counts wrong predictions that changed the observed
output. Read `inert_sweep` beside it before interpreting these times.

## Reading paired sweep results

`compare_sweeps.py` pairs the same frame, seat and repeat in both run
orders. Check whether wins survive reversed order. Read restore plus seven
steps separately from the checked interval including capture and hashing,
and inspect the full interval with the next frame. The worst row is the
actual slowest restore plus seven and retains the costs from that trial.
The 10× projection divides only the simulation work by ten. It leaves
each trial’s other costs unchanged and counts equality at 12 ms as a miss.
It is a planning estimate. Only measured real-match results can pass.

## Locating slow replay steps

For a separate build compiled with `S4_PROFILE_SLICES`, pass both
`--step-profile --slice-steps` to the correction diagnostic. On each
measured replay, attribute each scheduled interval to steps 1 through 7.
The warmup and the eighth confirmation do not contribute. This option
reuses the existing interval timer. It adds bookkeeping during simulation,
so compare speed with separate uninstrumented runs.

Each `slices` total and `bucket` row appends seven count and elapsed-ns
pairs. In `by_start[].slice_steps`, rank identifies a bucket in that
window's top 512 across all seven steps (40 in earlier logs).
It can change between windows.
Check the omitted time as well as the visible breakdown. A bucket ends
at a scheduler yield and may include preemption. It does not identify a
single expensive function. Keep raw return addresses private.

In one partial-title profile of 60 corrections, even removing the five
largest shared buckets would leave a mean of at least 68.65 ms of step
work. Inspect the code that runs across buckets. Scheduler overhead alone
cannot close this gap. No new match or release result follows from that
estimate.

For logs with per-step timings, `responsive_12ms_budget` counts missed
deadlines if the largest N measured steps took zero time, for N from zero
to seven. It holds each trial's restore cost fixed. A correction at exactly
12 ms misses the deadline. The ratio uses the actual sum of the steps
divided by that trial's remaining time after restore. A restore that exhausts
the budget is counted separately and excluded from the median ratio.
These are diagnostic bounds only. All seven steps must still run.

In a four-run partial-title transfer experiment, all 1,920 reference points
matched and all 240 corrections missed 12 ms even with the five largest step
costs removed. The two control runs had median ratios of 5.62 and 5.58.
The candidate consumed more cycles in both run orders, winning 24 of
120 pairs. Keep it disabled. A faster restore alone cannot close this gap.
