# Two-seat movement and ownership checks

This is partial title evidence for `movement-traces`. The full-game capture used the local US base and update with the instrumented headless host at `2611fb990e562eeb6754c0a77133c4024cd1926d`. Its seven-tick branches use scripted pads. Neither a physical controller nor a Legacy movement override was exercised.

## Matched inputs

Two captures replayed the same Luigi and Meta Knight script. The second added passive motion fields. Removing those fields reproduced the first capture byte for byte. The trace agreed with 129 reference frames. The 40 branch pairs cover 80 restored starting points and 560 simulated ticks. Entry lookup and actor registration agreed across 640 observations. The two lookups share game storage. There was no stock change.

For each isolated button press, compare the active seat with its neutral branch from the same checkpoint. Require a changed motion index starting at frame zero, then compare the other seat with its own neutral branch. All 32 comparisons met both conditions. Both simultaneous A controls matched the isolated responses.

- X and Y agreed on all five recorded fields in eight comparisons. Both showed jump squat followed by a forward jump.
- Luigi's A and B matched the installed first jab and neutral special entries.
- Meta Knight's A restarted the rapid jab twice without changing the status value. At frame 3132 tick zero and frame 3210 tick two, the game started a new motion at zero while the neutral motion continued at 44 and 34 respectively. His B matched the aerial neutral special startup table entry. That label alone does not establish airborne state.

The two local trace SHA-256 digests in capture order are `0badb665a7285dc2b2cd4e4cc4c13455aa45c05774be67e685315bc5127d4efa` and `dbdb6518968e72c634907700223e2ccf077f7077407658e6b131c2981516a5e6`. The recordings, installed motion tables and diagnostic probes stay private.

## Jump startup

All 16 jump starts changed from jump squat to forward jump within the observed interval. Luigi held the squat motion for five ticks in each of eight branches and Meta Knight for four in each of eight. Six of Meta Knight's responses began on tick zero and two began on tick two. The counts measure animation transitions, separate from ground contact, physical device latency or the short-hop release cutoff.

## Position across restores

A third recording added passive position reads to both restored actors. Its SHA-256 is `7c1dad9f223e1b2578e59f8854bf46bff178495c31b0bb4d2d8d611881c4fc46`. The earlier rows still matched. The previous-position sample matched the preceding position on all 100 changes across 560 actor steps. X and Y produced the same position sequences in all eight paired windows. The first rise coincided with the forward jump motion. Each jump button displaced the intended actor relative to neutral in all eight comparisons. A and B each displaced that actor in four of eight. None of the 32 comparisons displaced the other seat relative to its control.

## Kinetic components

The fourth capture has SHA-256 `bd4d6c7342e6d1839cdc5730c1599f5585ee45b88d9708a5a4bcc46add890d1d`. Removing the extra records reproduced the third recording exactly. Each actor's enabled XY contributions were summed offline in reverse order, rounding each addition to binary32. This reconstructs the component sum without calling the game getter. Compare the previous position plus this tick's reconstructed vector with the recorded position on both axes, allowing 0.00001 units per axis.

All 100 moving steps and 456 of 460 stationary steps agreed. Using the prior tick's vector explained only five of the moving steps. In all 16 X and Y branches the first positive vertical speed, first rise and forward jump animation started together.

The four exceptions occurred on Meta Knight's isolated B startup at 3132, 3142 and 3253 on tick zero and at 3210 on tick two. In each case the vertical sum was +1 while position stayed fixed. Treat this as a test case for the order of motion changes and position integration. Check ground contact and any suppression of displacement before deciding whether the behavior is wrong. Do not substitute the sum for measured movement or report parity from these samples.

## Ownership replay

The offline host check paired 640 entry, registry, motion and callback rows across 320 two-seat snapshots. The new binding rechecks the actor identity after collection, before applying controls. With these captured identities and synthetic inputs and landing tags, 80 runs confirmed 640 ticks and replayed 560 steps. All 200 injected faults were rejected before writes. The cases included a missing entry, a handle recycled during collection, stale keys, duplicate callbacks and missing callbacks. The wire, match transitions and landing effects in this test were synthetic.

## Optimized host checks

The optimized host at `ec1c6c05ffabb83b9264247020f661afc2f27adb` reused 1,525 matching local game compilation units. The baseline was `2a8f01250f54191c93d0cb230b7d5906e8a6bd4e`. Both revisions completed 3,352 frames per profile. Each vanilla and Legacy diagnostic matched all 220 reference rows at frames 3132 through 3351, including memory, threads, draw and sound hashes and picture counts. Each Legacy diagnostic repeated 478 seven-step restores with identical inputs and zero differences. These were headless comparisons. They do not prove graphics presentation, gameplay patch application or independent peers.

The candidate's straight trace SHA-256 was `b46c64a4aefcbba580d4c36b04e7e4ba93956025f85677fa34bbe552cbeffba7`. The restore trace SHA-256 was `65b49df25197a93e87966faf3f3f6fc49b4e0e570ba2db54e2ed3e039d2f225b`.

A separate correction diagnostic used starts 3132, 3139, 3142, 3147, 3210 and 3288. It changed predictions on each seat five times at each start. All 60 trials responded, then matched all 480 corrected checkpoints against both traces. Under concurrent system load, restore plus seven simulation steps took 146.05 ms at the median and 309.36 ms at p95. The first 12 ms overrun came during restore once and during the first simulation step 59 times. The timing log SHA-256 was `2d7521f658f90442d3f2112320722f711d8508d102b7302b32bb2cca2abdf196`. This is a local diagnostic with hashing and checkpoint costs reported separately. The timing target remains open.

## In-process routing follow-up

The private observer linked the production owner lookup and callback router from `3638ea9` to the instrumented title host at `2611fb9`. At each restored point and after each tick it constructed two observations from the active receivers. It reversed their order on the repeat. This exercises live reads and routing separately from the full match adapter.

All 640 routing calls assigned the 1,280 samples to the correct seat. Reconstructed horizontal speeds matched the offline calculation bit for bit, including 84 nonzero observations. Mutating one handle at a time in the observer rejected all 1,280 stale records. Removing the extra output reproduced the fourth capture byte for byte. The fifth capture SHA-256 is `bce7534385d3e44510808aceb56f5b962ef6a633706653e647ef8f2bace30017`.

All four B startup exceptions rose on the following tick by 0.92 units. The component sum matched displacement on all 22 subsequent ticks available across those branches. This evidence supports checking the timing of the first position update before changing movement.

## Sequential correction repeats

With only one diagnostic game instance at a time, both the default and experimental indexed heap passes recovered all 480 points apiece. All 120 trials missed 12 ms. Median times in milliseconds follow. The machine was busy and the option order was fixed. These observations do not establish the effect of indexing. Keep it opt-in.

| Heap | Restore | Seven simulation steps | Restore plus steps | Including captures and hashes |
|---|---:|---:|---:|---:|
| Default | 2.92 | 82.68 | 86.09 | 123.29 |
| Indexed | 2.28 | 70.90 | 73.55 | 106.23 |

Each median uses the individual trial totals. Log SHA-256 values in table order are `f2bffc77ee1ab159f9cbadd32e40d43e9f2c08ed1c6c27c2156de57bfc1b9b66` and `7b26086aafb2437745f44fc7f11d6d144c066e59d014095bc6a28744b09666fd`.

## Held jumps and attack startup

These comparisons use the historical host and inputs identified above.
Repetitions establish consistency and are counted only once. Each branch
starts from the neutral checkpoint at 3132, 3142, 3210 or 3253. Branch
ticks below are zero based.

**Full hop.** Hold X or Y on one seat for all seven ticks and leave the
other seat unchanged. For each held-out checkpoint, select an X branch
from a different checkpoint with at least two ascent samples. Subtract
its second vertical speed from the first to obtain the speed loss per
tick. Starting at takeoff, subtract that loss times the tick index from
the reference launch speed and accumulate the heights in binary32.
Check speeds within 0.0000005 and heights within 0.00001. Require neutral
position before takeoff, a kinetic mask change at takeoff and unchanged
motion on the other seat.

| Fighter | Held presses | Squat ticks | First vertical speed | Early ascent samples matched |
|---|---:|---:|---:|---:|
| Luigi | 8 | 5 | 2.5315464 | 16/16 |
| Meta Knight | 8 | 4 | 2.5982997 | 20/20 |

At 3210 both Meta Knight presses began after two ticks. The test allows
that delay before squat starts. All four fault controls failed as expected.
The seven-tick recording ends before the apex. It contains no short-hop
release, descent or landing. This is a consistency check across observed
title branches. An independent Legacy comparison remains open.

**Attack timing and special moves.** Compare each A or B branch to the
neutral motion on both seats, including the motion clock. Resolve the
animation against the corresponding installed motion table. Across four
matching captures, each button yielded seven starts on tick zero and one
on tick two. Each button contributed 54 post-onset animation samples.
The other seat stayed on its neutral trace. Three rapid-jab startups
lasted long enough to observe the transition to the loop after five ticks.
The four Luigi jab traces span the decoded first-jab script interval.
The eight B branches agree with the recorded neutral-special startup
labels. A motion label does not prove the fighter was airborne.

These are partial title observations. The capture does not observe active
hitboxes, charge release, ownership of projectiles, interruption, recovery
or the first actionable frame. It cannot certify a fighter or a Legacy
mechanic.

## Remaining acceptance work

Extend the position samples through landing and recovery. Verify velocity against the game and compare it alongside applied controls and actions across the roster with matching stage, facing and damage. Verify actual Legacy writes and stock changes on the integrated build, compare to the gameplay reference and confirm the results independently. A motion change does not establish hit detection, movement parity or correction time.
