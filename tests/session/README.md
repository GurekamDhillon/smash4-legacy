# Local native session check

## Full-title direct session diagnostic

To build the three rollback checks and the title peer together from a
fresh checkout, use the existing local dependencies below. This compiles
the generated units once. Use the same options and folder on subsequent
builds. The first command stops after linking. The second runs private,
muted local peers with a two-player recording.

```text
python tools/build_game.py --game TITLE --folder private/complete --full-route-build --peer-deps DEPS --jobs 2
python tests/session/title_pair.py --bin-dir private/complete/build/peers --game TITLE --image private/complete/generated/image.bin --recording private/inputs.txt --frames 3600 --delay-matrix
```

Use `private/complete/build/peers/driver` for the
[independent straight replay and rewind checks](../rollback/PEER-TIMING.md#full-title-owner-check).
Linking from an update executable alone cannot supply the base content.

For a private US v304 generation, configure a separate build directory using
the CMake command below with the full generated directory and an additional
`-DS4_TITLE_RPX=<local-update-executable>`. Build target `s4_direct_title`.
The standard generator, matching update, original generated image and explicit
build revision are required. Local hot-unit, widened-single and batched
register experiments are excluded. Keep generated data, scripts and all
title files private.

To run two separate local processes, the following helper waits for both
mounts, supplies an ephemeral invitation privately, checks the frame counts,
agreement and all three digests, and closes both children on failure.

```text
python tests/session/title_pair.py --bin-dir build/title --game TITLE --image IMAGE --left SLOT0 --right SLOT1 --frames 3600 --stress
```

Omit `--stress` for a control. Keep the output local. This test never
connects to a remote machine and never counts as two-PC evidence.

For a single run, `--compare` or `--delay-matrix` with `--recording`, save the JSON printed by
`title_pair.py` to a private file. Run the independent headless driver
from frame zero with the same complete title, recording and frame count.
Use the first reviewed combat tick for `--fight`. One swap per tick is
required from that point. For example, with 3,126 recorded frames

```text
python tests/session/title_reference.py private/pair.json private/trace.txt private/inputs.txt --revision FULL_TRACE_COMMIT --frames 3126 --fight 3000
```

The comparison checks the recording ID, both confirmed controller streams,
state and output digests, and swap totals. It checks both peers in each
mode and at every requested delay, recomputes the comparison summaries,
and rejects injected faults in control runs. Verify peer binary provenance
separately. Retain the individual receipts for timing and delay analysis.
The base resource table may be inside either stock dt archive. Both archives
and their index still participate in the full mount fingerprint.

If a delayed peer falls behind its display clock, a stalled frame can
send redundant input packets faster than the receiver can release them.
The title driver spaces repeated idle attempts by at least 2 ms when
no input was committed, no step or rewind ran and confirmation stood still.
The receipt records these waits in `paced_stalls`. The receive queue still
rejects overflow at 256 packets. A stopped run can report its frame numbers,
queue peak and failure flags without exposing packet contents.

Use `--compare` to automatically run the same scripts first with full
ticks and then with early input. For a single baseline use `--full-ticks`.
Both peers must opt into that mode. It disables early
reports without changing the final poll, session pacing or prediction
horizon. A mode mismatch fails setup. Each peer pair agrees on its own
session transcript. Across sessions the helper compares confirmed pad,
state and output digests, and reports replayed frames. An early
prediction can rescue a guess that holding the previous pad would miss.
It can also introduce a miss where holding would have been exact. The
receipt counts both outcomes. Packet scheduling can differ across runs.

For all four delays and both input modes in one run, use a single
two-player recording. For example, from the project root run

```text
python tests/session/title_pair.py --bin-dir build/title --game TITLE --image IMAGE --recording private/inputs.txt --frames 3600 --delay-matrix
```

Both pads must be connected at frame zero and throughout the requested
prefix. Only one Wii U GamePad is addressable. The splitter validates
the input, keeps the last change per seat per tick and omits changes
outside the prefix. Temporary solo scripts are removed on exit.
The matrix also accepts `--left` and `--right` instead of `--recording`.
It checks that the confirmed controls, state and output agree across
all eight runs, even if both peers agree on a wrong result at one delay.
Confirmed swap and audio counts must also agree. Guest ticks may have
zero or multiple swaps. The muted sink accepts at most eight TV/GamePad
audio pairs per tick. These are guest outputs, and the headless client
still presents zero pictures. Each seat's received samples must fit the
other seat's scripted polls. With fixed delay the inbound queue must
also account for a commit packet in addition to the retained samples.
An offline reference is still needed to establish correctness. The
two-seat `depth7` summary totals misses separately for the full call and
the isolated replay. A null worst replay means no full-depth sample.
For comparisons, each early-mode peer must poll and receive at least
one provisional sample at each delay. A quiet script can still run
alone. Check the applied prediction count separately. A received
sample may arrive after the final input and have no effect.

For one delay use `--compare --delay-ms 120`. Each peer holds incoming input-channel packets
for at least the specified milliseconds from first poll, so both directions
contribute to round-trip delay. This includes acknowledgements and probes.
Reliable setup and results stay immediate. The next network poll releases
due packets in order. Host scheduling still affects the observed latency.
The receipt gives cumulative queued and delivered counts plus peak queue
occupancy. Redundant traffic may remain after both peers confirm the last
frame. Reject overflow at 256 packets, a settings mismatch or nonzero delay
combined with randomized stress. The default has no delay queue. This
diagnostic cannot establish real network performance or match acceptance.

Run one endpoint per host, exchanging the ports and using slot 1 on the other.
Each script starts at frame zero and contains only the local player.
Both players need a connected controller for the entire window. Two Wii U
GamePads cannot share the one VPAD channel. A temporarily missing prediction
is allowed until confirmation. This route allows 16 to 65,535 ticks so a
boot prefix and 10,000 gameplay frames can fit in one window. A frame count
alone does not establish gameplay or the number of full-depth corrections.

```text
s4_direct_title --session --game TITLE --image IMAGE --script LOCAL --profile vanilla --games 1 --frames 3600 --slot 0 --port 26001 --peer ADDRESS:26002 --direct
```

The parent should open a separate stdin pipe per endpoint. Wait for **both**
to emit `S4_TITLE_READY` on stderr before supplying the shared one-use
invitation through the pipes. Allow time to read the entire mounted tree.
Do not modify the files during a run. Matching fingerprints prove agreement
on mounted bytes. Authenticity and DLC coverage require separate checks.
This path supports a single game with a complete installation.
The optional Windows XInput provider and stress mode
are loopback only.

For a recorded Vanilla run on two machines, both `s4_direct_title` peers
can add `--delay-ms 40` to the command above. Repeat with 0, 80 and 120
using separate invitations and output files. Omission means zero. Use
the other machine's unicast IPv4 address and listening port for `--peer`.
Use the same build, frame count, input mode and delay on both ends.
The negotiated settings bind the delay before gameplay. Both receivers
hold their incoming input traffic for the selected one-way interval in
addition to the actual network time. Reliable setup and results stay
immediate. The capture worker leaves delayed receives to the owner thread.

Run each delay with regular early inputs, `--full-ticks` or
`--overlap-input`. Never combine the latter two. Gesture probes, stress,
XInput, CPU and output fixtures still require loopback. A recording
cannot measure physical controller latency.

For a direct run, collect one private stdout JSON file from each slot
after both processes finish successfully. Use the combined original
two-seat script and a separate uninterrupted trace on the exact revision.

```text
python -B tests/session/title_reference.py P1.json TRACE SCRIPT --direct-peer P2.json --delay-ms 40 --revision COMMIT --frames 3600 --fight FIRST_FIGHT_FRAME
```

Use the full 40-character commit ID recorded by the build. Both raw
reports must identify direct transport and that revision, agree on the
session transcript and confirmed output, and include chronological
depth-seven windows. Keep older unlabelled reports as separate evidence.
The reader compares controls, state and output with the straight trace.
Supply the expected `--delay-ms` from the test plan. The reviewer defaults
to zero and checks both receive queues, including delivery, pending tail,
peak occupancy and pacing. The reported `injected_delay_ms` describes the
test configuration. Measure network latency separately. Verify the two machines, build provenance
and actual devices separately. Keep all captures and invitations private.
This scripted comparison cannot approve playable matches or crossplay.

**Recorded Legacy landing comparison.** To check the limited offline
landing rules on two PCs, replace `--profile vanilla` on both direct
peers with `--profile legacy --legacy-landing-pilot`. Use a recording
with X mapped to jump on both seats. This explicitly selects automatic
landing for all five aerials and the default zero-frame X filter on the
two supported neutral landings. Both peers agree on a distinct rules
identifier before frame zero. All other per-seat switches remain clear.
Use only the standard full-title build and the same delay on both ends.
The pilot rejects loopback, XInput, synthetic pads, stress, gesture probes
and CPU or output test binaries. At every confirmed tick use GamePad then
Pro, two Pro controllers or two GameCube controllers in seat order. Other
pairs bypass landing sampling and invalidate the pilot. The same check
applies when reviewing the combined recording. A matching reference alone
does not prove that a particular aerial or landing occurred.

Make an uninterrupted reference on that same revision with the combined
recording, `--profile legacy --legacy-auto-landing yes --legacy-jump-window 0,0`
and no other gameplay options. Add `--legacy-landing-pilot` to the
`title_reference.py` command above. The reader requires the exact pair
of configuration markers in that reference and the pilot flag from each
direct peer. Keep Vanilla references separate. This diagnostic does not
cover movement parameter files, manual timings, remaps or a rematch.

Pool multiple private runs of one profile and recording with the same
uninterrupted reference. Include every trial, even ones with no corrections.
Supply one `--pair` per session and the actual reviewed fight interval.

```text
python -B tests/session/direct_budget.py --trace TRACE --recording SCRIPT --revision COMMIT --frames 3600 --fight FIRST --end AFTER_LAST --pair 0 A0 A1 --pair 40 B0 B1 --pair 80 C0 C1 --pair 120 D0 D1
```

Add `--legacy-landing-pilot` only for a complete set of pilot runs.
The reader checks each pair against the reference, rejects repeated
session transcripts and counts corrections on each seat separately.
Only corrections with all seven replayed ticks between FIRST inclusive
and AFTER_LAST exclusive contribute to the timing distribution. It counts
12,000,000 ns as a miss. Review missing observations and the worst sample.
The required 10,000 corrections, zero divergence and every sample below
12 ms still need verified matches, independent machines and real hardware.

The process returns a headless receipt only after peer agreement. It hashes
confirmed guest draw output and checks muted PCM, without presenting pictures.
`depth7_call_ns` includes transport, restore, replay, confirmation and any
forward step within the call. `with_forward` counts calls also advancing the
head. The nested `depth7_replay_ns` spans the start of restore through
recording the seventh corrected frame, including captures and hashes.
It excludes a subsequent forward step and delivery. `depth7_phases_ns`
gives eight distributions in order, restore followed by steps 1 through 7.
Each distribution includes its exact sum in nanoseconds. The eight phase
sums must account for every nanosecond of replay. The peer also saves
the eight durations of the first slowest replay in `depth7_worst_phases_ns`,
or null with no full corrections. The delay comparison identifies that
peer and includes those same durations. Rebuild both peers before testing.
Use the total measured for each correction. Percentiles of separate phases
cannot be added to get a total percentile. The diagnostic adds clock reads
only for full rewinds. The ordinary gameplay path has no timing hooks.
A 12 ms tie is a miss. Missing samples produce null percentiles.
Neither the timing nor the transcript establishes a real match or release.

Scripted title receipts also preserve chronological `depth7_windows` rows. Each
row records the frame count before advancing, a 0/1 forward-step flag,
the enclosing call in nanoseconds, then the restore and seven step intervals
in nanoseconds. Only numeric offsets and durations are included. The verifier
checks the rows against all timing summaries before using them.

For a verified recording, `title_reference.py --fight F` groups both peers'
replays by the zero-based interval [head−7, head). A head at F ends before
the first fight tick. Heads F+1 through F+6 span the boundary. A head of
F+7 or later is entirely in the requested suffix. Choose an independently
verified fight start and stop the recording before any results or menus.

To compare three separately recorded runs at one delay, use the same
executable, source recording and environment. Keep the private files
outside version control. Inspect gameplay at both ends and in between.

```text
python -B tests/session/compare_combat.py --baseline FULL --serial SERIAL --worker WORKER --trace OFFLINE --recording SCRIPT --revision TRACE_COMMIT --frames 3360 --fight 3000 --end 3360
```

FULL is the raw `--full-ticks` pair. SERIAL uses ordinary early reads.
WORKER adds `--overlap-input`. The example includes only corrections
wholly within ticks 3000 through 3359. End is exclusive. The comparison
rechecks both seats in each mode against OFFLINE. It cannot identify the
peer binary or prove the chosen interval contains player interaction.
Record binary identities separately. `whole_run` includes startup.
All other timing fields use only complete seven-step windows inside the
chosen interval. The eight `misses_through` counts show how many corrections
already cost at least 12 ms after the restore, then after each replay step.
Step time includes state checks. Zero observations give null percentiles.
The boundary is supplied by the reviewer. It cannot detect the scene.
The summaries exclude the following forward step, keep null ranks for
empty groups and leave older receipts without a range breakdown.

### CPU rendering during rollback

The optional CPU peer attaches the draw bridge after the existing boot.
The match owns graphics checkpoints and restores. Hidden steps follow
state, and a carried surface may need a separate redraw. Timing and CPU
peers refuse each other. Both CPU targets accept only local scripted
loopback, open no display and play no audio.

With the synthetic fixture, build `s4_title_cpu_test`, `s4_title_output_test`
and `headless`. Run `python tests/session/title_cpu.py --bin-dir build/session`.
The driver fixture emits swaps without pixels. The check compares each
peer with an independent forward run, requires a seven-frame correction
under stress and rejects any claim of a TV image.

With the pinned title configuration, build `s4_direct_title_cpu`. Choose
a recording whose last frame has a TV swap. Use the same private inputs
and isolated environment as the title pair test.

```text
python tests/session/title_cpu.py --bin-dir build/title --game TITLE --image IMAGE --recording RECORDING --frames N
```

Add `--stress` to require a full-depth rewind. The last confirmed frame
must have a fresh swap and actual rendered draws. Both peers must agree
on TV size and pixel digest. Missing or approximate draws fail the run.
This checks the final image only. It does not establish continuous
presentation, physical playback or the timing budget.

### Scripted output regression

For a synthetic regression use the fixture configuration below, build
`s4_title_output_test` and `headless`, then run
`python tests/session/title_output.py --bin-dir build/session`. This target
requires loopback and scripted input and marks results as synthetic.
Title `--stress` drops unreliable traffic during each peer's first seven
commits, then injects loss and reordering. The fixture's first pads differ
from the initially neutral prediction. At least one peer must rewind all
seven frames and both must still agree with the offline run. A neutral
opening script on a full title may legitimately produce no correction.
The synthetic trial neutralizes each controller separately and requires a
change to the delivered output. This tests both guest readers. Independent
fighter state and action checks on the full title are still required.

## Synthetic session build

Use a Windows x64 developer shell after building the synthetic engine fixture.
Pass a local third_party directory with the ENet and Monocypher source trees.
The tested layout is the Windows Melee Unlocked checkout's port/third_party.
The test contains no vendored binaries, user identity or matchmaking dependency.
Both clients must report the same full revision as the headless reference.
On a Unix host use the same CMake project with Clang, a compatible ENet
tree containing unix.c, iconv, getentropy and threads. Unix sessions use
ephemeral identity keys. The persistent Windows file path is disabled there.
For separate build layouts supply --bin-dir and --headless-dir to pair.py.
The default listener is P1. Add `--listener 1` to have P2 listen and P1
dial, preserving each player's own script, landing settings and report order.
Use distinct report files for each listener. Each synthetic peer checks
conflicting identity pins before setup and refuses incorrect driver seats
on both initial play and rematches.

```powershell
$revision = git rev-parse HEAD
$generated = (Resolve-Path build/driver-fixture/gen).Path
cmake -S tests/session -B build/session -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ "-DS4_DEPENDENCIES=$dependencies" "-DS4_GENERATED=$generated" "-DS4_REVISION=$revision" -DS4_CHECK_RETURNS=ON
cmake --build build/session --target session_trial headless --parallel 2
cmake --build build/session --target checksum_order checksum_history defense_rewind stall_replay subframe link_matrix native_timeout s4_direct s4_direct_session
ctest --test-dir build/session --output-on-failure
python tests/session/direct_session.py
python tests/session/pair.py --compare --profile legacy --frames 300 --report build/legacy-ab.json
python tests/session/pair.py --compare --profile vanilla --frames 300 --report build/vanilla-ab.json
python tests/session/profile_matrix.py build/legacy-ab.json build/vanilla-ab.json
python tests/session/pair.py --frames 300 --report build/session-check.json
python tests/session/pair.py --profile vanilla --frames 300 --report build/vanilla-check.json
```

The comparison records four SHA-256 digests in `channels_sha256`. In
order they cover P1 buffered actions, P2 buffered actions, P1 landing
events and flash levels, and P2 landing events and flash levels. Each
digest covers one byte per confirmed frame. A port's actions must repeat
across delays and rematches. Its landing sequence must repeat whenever
its own manual setting stays the same, including when the other port
changes settings. All four Vanilla streams must stay zero. Older report
pairs without these digests return `action_channels_checked: false`.
They still check landing counts. A partially populated pair fails.

Build both launchers at the same revision. The preflight mismatch test must
exercise the difference between the two modes without an unrelated build
mismatch. The native timeout test distinguishes mismatched setup from a
peer leaving after setup. It also checks missing ACKs and checksums.
In the two-process test a different image on each side must fail setup
with exit 4. Two identical non-fixture images must both fail validation
with exit 5, including when the peer has left while setup ACKs drain.
Neither failure may produce a success receipt.

The offline profile comparison requires full runs on the same build and platform,
with identical controller scripts, listener and test order. Repeat both commands
with `--listener 1 --off-first` and fresh paths to reverse the host and order.
It checks the delayed corrections, provisional input use, audio counts, paired
actions, 80 ms rematch and landing events. Vanilla must have no Legacy actions.
These are synthetic sessions. Retail parity and launcher switching remain separate.

The defense_rewind test drives both controller slots through seven missing frames.
It checks both a false prediction and a missed input for power shield, platform
drop, floor tech and wall tech. It compares the corrected events to the reference,
including on duplicate delivery, using a synthetic driver without sockets.

### Locating expensive network ticks

The `checkpoint_match` target alone enables the opt-in check for a warmed
simulation. Both seats receive the same fixture identity, game number,
origin, picture count and four hashes ahead of time. The driver starts at
frame 3000 while controls, output and wire frames start at 1. The test
rejects mismatches before installing audio and checks an eight-frame direct
oracle after one seven-step correction on each seat, profile and rematch.
This uses an in-memory connection and a synthetic driver. The ordinary
launcher requires frame zero. No remote checkpoint negotiation is enabled.

`hint_timing` compares three policies over the same fixed packet schedules.
The stricter experimental policy defers small same-direction left-stick
changes only when the hint would require at least four replay steps.
It checks decision boundaries even after a harmful prediction. Buttons,
other axes, releases, outstanding sample replacements and authoritative
corrections remain immediate. Initial remote bytes, confirmed pads and
confirmation ticks must agree. Intermediate speculative state may differ.
See [checkpoint comparisons](../rollback/PAIR.md) for the opt-in peer run.

### Measuring session cost

Rebuild session_trial and run pair.py with --compare. For each peer in each
game, advance_us_by_depth groups measured match.advance calls by actual
replay depth. Depth 0 includes ordinary advances and waits without a rewind.
Only observed depths appear. Each group reports integer microseconds using
nearest-rank p50, p95, p99 and max, the count at or above 12000 us, and the
first such tick (one-based within that game, null when there were none).
Tick order, depth, stall overlap, cost, and scheduling totals must reconcile
with the native counters. Rebuild old binaries that lack tick records.

Formatting and pipe writes occur after play. The measured call includes
exchange, state capture, simulation, hashing and confirmation work, excluding
scheduled sleep. A depth-seven tick may also advance a new frame. This is a
synthetic session diagnostic, never the isolated restore-plus-seven benchmark
or a real-match deadline verdict. Compare both listener roles and both orders
before interpreting timing differences.

### Comparing early-input stalls

Rebuild `session_trial` for the extended local timing receipt. Repeat the
same `--compare` command with `--off-first` and a fresh report path to run
each delay in the opposite order. Deltas always subtract OFF from ON.
Review both orders by delay and game before interpreting any difference.
Seven display intervals span about 116.8 ms. At 120 ms one-way delay a
committed remote input can arrive beyond the prediction window.

`rewind_stalls` counts stalled ticks that also replayed frames.
`stalls_without_rewind` covers the other stalled ticks. Their advance
costs in microseconds are `rewind_stall_us` and `stall_only_us`. These
costs exclude scheduled sleep. `max_streak` is the longest consecutive
stall run on either peer in one game. `late_stalls` independently counts
stalls that began at least one display interval behind schedule and can
overlap either group. Coincidence alone cannot establish a cause.

At the seven-frame limit, the peer still polls the network and accepts
revised hints. If another local input is queued and the confirmed remote
frame has not advanced, the simulation remains stationary. On the next
commit the peer reconciles the newest eligible hint and any authoritative
corrections in one rewind before stepping forward. The stall still counts.
This saves speculative work during a wait, without shortening the wait or
changing the network's prediction horizon.

The `stall_replay` test sends three revisions while the window is full,
then resumes with either a matching or a contradictory commit. It checks
the rewind depth, latest button state, final corrections and publication
order on both seats with both late-hint policies. Run it with
`ctest --test-dir build/session -R stall_replay --output-on-failure`.

The deterministic `link_matrix` comparison against `0381ea5` used the same
fourteen packet schedules for each input policy. With the full-window
guard, filtered hints replayed 40,421 frames instead of 41,112. Unfiltered
hints replayed 41,011 instead of 42,000. Ignoring hints replayed 46,729 on
both builds. Each arm had 16,800 confirmations and 1,240 stalled ticks.
These are synthetic work counts. They do not establish wall-clock latency.

### Batched confirmed inputs

While replaying the headless peer retains its first restored checkpoint. It skips
the intervening saves covered by newly confirmed inputs. The earliest
remaining speculative frame still gets a checkpoint before it runs. The
forward step in a replay tick keeps its normal save. Each step still runs the controls,
guest, output and digest callbacks. Only the simulation thread may change
the input transport between calls to `tick`.

`checkpoint_match` exercises both seats and profiles, including rematches
from frame 3000. Receiving all seven remote commits at once takes eight
saves instead of fourteen across the original seven frames, seven replay
steps and one new step. A single newly confirmed input in a replay saves
no extra work.

For a two-player Legacy match, call `advance_with_fighters` with the
absolute seat assignments established at match start. Resolve entries
and current actor handles from the restored world on every pass. The
fighter kind can be identical on both seats. A confirmed absence is a
null owner and no callback. An unavailable snapshot fails the tick.
Action events can arrive in either order. Apply the resulting effects
by the supplied current keys in seat order. A redraw rechecks the owners
before using saved effects and never samples fresh action events.

Use `host::resolve_fighter_owners` inside the resolver to read each
absolute entry, then look up the current registry key by its full handle.
Both reads must use the restored frame. Return an empty optional on a
failed read. Only a matching `FighterEntry` with an absent handle declares
a stock gap. A zero handle still requires an actor lookup. Read the actor's
own entry, kind and generation independently so the comparison can detect
recycled handles, stale records and incorrect assignments.

The checkpoint fixture tests the two lookups across all 3,364 ordered
pairs of fighter kinds. It changes the callback order each tick and
changes the handle on respawn. It rejects a recycled handle on the first
redraw before any new audio or frame confirmation. The movement trace
also covers all 58 same-kind pairings. These tests use simulated actors.
Identifying live actions and binding controllers still require title runs.

The Legacy event path accepts the same optional callback as the timed
pad path. At depth seven, marker 0 precedes restore, marker 1 follows
restore and markers 2 through 8 follow the corrected frames. The test
checks the guest frame at each marker on both corrections. The new
forward step and graphics reconstruction are outside this interval.
Discard all samples when the tick fails, even if the callback reached
marker 8 before a submission failure. This synthetic check establishes
ordering only.

With `bind_graphics` the same test takes eight paired saves. It keeps
the predecessor needed for redraw and follows seven hidden command
streams. A second correction rebuilds frames eight through sixteen,
including a previously published frame. The observer and mixer each
receive sixteen frames total. Restore errors, hidden and visible drawing
errors, persistent stale surfaces and a divergent rebuild stop release.
`attached_follow` checks the real bridge's chained packet digest, hidden
display list state and exception recovery. Both tests use synthetic
inputs without a GPU. A presented picture still requires a player test.

In headless mode, when both inputs are final before the tick starts and there are no
outstanding predictions, adjacent forward steps share one save. This
bounds the dirty interval in steady play at two steps. A speculative step
always starts with its own checkpoint. A late correction, even immediately
after a skipped save, must restore the first speculative boundary. The
`hint_timing` zero-delay control checks this reduction separately from its
delayed schedules. A reduced capture count does not establish lower
seven-step latency.

For a second correction during the same burst, build the `peer_burst`
target against the synthetic driver fixture. Run it with
`build/driver-fixture/gen/image.bin`. It checks the fixture identity before
writing to synthetic guest scratch pages. Repeat in FULL and WATCH_VERIFY
digest modes. Both players must confirm the same memory, thread, picture,
draw and muted audio results as the linear run, for every split from one
through seven. Two additional cases per seat check eight steady steps
with four saves and a one-frame input gap with five saves. Keep the
independent continuous seven-step benchmark separate.

### Local input and asymmetric links

On Windows the native fixture executable accepts exactly one source per
peer. In place of `--script FILE` or `--synthetic-pads`, both participants
can explicitly choose `--xinput-port N` with a local port number from 1
through 4. This requires `--loopback` and a valid setup. The port number
stays local. A poll records host read completion, not a hardware timestamp.
Disconnect and expiry force one neutral commit even if the controller has
already reconnected. The scripted test guest remains the only supported
image. This switch does not launch a real game.

For a loopback experiment, add `--overlap-input` on both peers with
`--synthetic-pads` or Windows `--xinput-port N`. The separate title
peer also accepts this option with a recording. With `title_pair.py
--overlap-input --compare` or `--overlap-input --delay-matrix` only
the early arm enables worker reads. A single `--full-ticks` run rejects it.
The script returns the same pad on both reads and the final commit.
Expect exactly two provisional reads per frame after the first, zero
input changes between phases, and the same offline state and output.
Count the samples actually used for prediction separately. Receipt of
a sample alone cannot establish a timing benefit or device latency.
During ordinary title overlap the worker also services incoming messages
once per provisional read. `overlap_receive_polls` counts those calls,
including calls with no packets available. Expect twice the number of
frames after the first, or zero with loopback fault injection or fixed
nonzero delay. The separate gesture test reports `probe_worker_polls`.
The ordinary sampling path remains the default. After each final
controller read, a worker takes the next two provisional readings at
the existing deadlines, 10 and 4 ms before the next tick, even while
the simulation thread is replaying. A full prediction window still
defers delivery. The worker finishes before the next final read and
shuts down on exit or rematch. This tests capture timing independently
of how fast the seven simulation steps run.

XInput is sampled on demand. Two successful reads separated by a long
replay do not imply a disconnected device. Explicit disconnects still
reserve one neutral commit. Periodic sources retain their timeout.
With overlap enabled, each stalled tick refreshes the deferred XInput
snapshot before the prediction window can reopen. This does not add a
commit or a third scheduled deadline. Scripted inputs are unchanged.

For automated checks use the fake target only. Both targets link the same
launcher objects. The fake supplies a test reader and the Python harness
checks the import tables with llvm-readobj before launching paired tests.

```powershell
cmake --build build/session --target s4_direct_session s4_session_fake headless
python -B tests/host/run.py --dependencies $dependencies
python -B tests/host/session_fake.py
```

The link matrix also compares six directional delay and clock configurations
with four combinations of peer opt-in. It checks the timing and contents of
commits and ACKs separately from optional predictions. A round-trip estimate
cannot identify the true one-way split. Treat any apparent clock offset on
asymmetric links as a diagnostic. Disabling sample acceptance retires cached
predictions between ticks, without dropping committed input. A previously
unseen in-flight packet carries no indication of a local toggle.

Use fresh report paths for every run. Compare the same profiles, scripts and
landings with and without early updates. Separate late host ticks and stalled
peer ticks from prediction accuracy. For deterministic packet schedules,
run link_matrix. See [the implementation and its limits](../../docs/EARLY-INPUTS.md).

The defense rewind check combines InputTransport, DriverPeer and RuntimeAdapter
with a synthetic frame clock and scripted fighter events. It delays seven
commits after impact, delivers an earlier press after a revised release, then
checks each confirmed shift and launch against a straight run. Both ports
exercise standing and crouching impacts with provisional inputs on and off.
This fixture does not boot the guest or measure a physical controller.

The checksum history check compares 600 retained entries against the previous
ordered map across sparse confirmations, wraparound, revisions and rematches.
Run the built checksum_history executable with --bench for a local median of
seven 100,000-frame batches. This measures insertion and a seven-frame-old
lookup in isolation. Use the full replay profiler to measure rollback latency.

The default profile is `legacy`. For a short local diagnostic use
`--profile legacy --frames 60 --quick` or `--profile vanilla --frames 60 --quick`
and a new report path. Both run a profile mismatch, then an 80 ms direct
session and rematch. Each process confirms protocol 0x5304 and descriptor
format 4. This uses the synthetic guest and loopback exclusively.

The two executables each read just one player's script. They use independent
ephemeral identities and real UDP sockets bound to 127.0.0.1 only. Only the
input channel receives the additional one-way wall-clock delay. Control
traffic and ENet acknowledgments use the local connection's own timing.
The test moves no inputs through the Python parent. That process compares
each confirmed output to a third simulation with both scripts.

The first negative control differs only in gameplay profile. Both peers must
refuse setup without releasing a frame. Full runs also check a guest scratch
word disagreement. Legacy tests two further mismatches in the action buffer
and manual L-cancel mask. Both processes keep their sockets open until each
has reported a refusal. The parent then releases them to exit.
A run fails if either peer accepts any change. Normal sessions require
matching input transcripts, a matching final state check, zero mismatches,
all frames, audio for both devices, and independent agreement after a rematch.
The 80 ms control disables provisional input. A provisional report samples
the scripted controller ahead of a commit, with deliberate corrections.
Vanilla requires zero Legacy actions, never calls the Legacy action or
hitlag hooks and compares all frame hashes to the stock headless reference.
For Legacy, the six full runs cover all four player timing combinations.
The fixture uses `DriverMatch::advance_with_events` on every Legacy tick,
including resimulation. Supply the same `LandingFeedback` and adapter for
one match. Read one optional event snapshot from the restored guest before
input sampling into the controls. Its hitlag gates the controls and the
same events drive `RuntimeAdapter::corrected`. The apply hook consumes the
resulting effects before the guest step and fills the deterministic action
digest. A missing or invalid snapshot or rejected write terminates that
match before stepping. Only the confirmation callback takes a picture's
tints. The fixture applies effects to its digest only. Retail fighter state
reads and replay-safe guest writes still require title-specific bindings.

The script schedules synthetic aerial landings every 12 ticks from tick 5. Each
client checks its corrected landing lag and feedback against its own linear
script. The parent compares every confirmed action and checks the complete
green or red fade, including zero feedback in automatic mode. The summary
counts these events by player in `synthetic_landings`. No fighter graphics
or real landing transitions are exercised here.

The per-peer timing fields use the local steady clock. `elapsed_us` spans
the play loop, including pacing and input polling. `advance_us` counts
time inside the match call, including transport, simulation, checks and
output. `rewind_tick_us` and `stalled_tick_us` are overlapping subsets
of that time, measuring complete calls in which the respective counter
changed. They cannot be summed or used as isolated restore costs.
`late_ticks` counts calls that started at least one 1001/60000-second
frame behind schedule. `late_stalls` counts stalls within those calls.
The maxima are in microseconds. A stall records one attempt blocked by the
seven-frame prediction horizon. Repeated late retries can occur within one
display interval. The stall count alone cannot establish network latency.
No live hardware, external connection, game content or actual latency measurement
is involved. Do not use this test as release or real-match acceptance.

## Receiver timing

Run title_pair.py with the usual local title and recording arguments plus
`--compare --overlap-input --gesture-probe`. Use a fixed delay, no stress
injection, and a recording with both players active late in the match.
Only a scripted loopback title session can enable the probe. The full-tick
baseline reads the same committed controls without provisional traffic.

For N frames, let S be the smaller of 80 and floor((N - 1) / 3).
The diagnostic changes the early and revised reads on zero-based frames
N - 3S, N - 2S and N - S. Both input providers must stay connected with
the same device kind and X released on each target and its previous frame.
The first read adds X and a rightward main-stick input, the second
holds X and reverses left. The committed read is always the recording.
A changed provisional input may cause a rewind and can reduce trust.
The production trust limit still applies.

Each peer reports receiver-local microseconds in `sample_lead`. A gesture
requires the preceding commit, press, revision and final release to reach
four strictly ordered receiver polls. `first_target` is one-based.
`press_us` and `turn_us` measure how early the first complete gesture's
two reports arrived relative to its final commit. `max_us` covers the
latest retained revision of any target. Same-poll arrivals are recorded
separately. No timestamps are transmitted.

Check the receipt against an independent straight recording with
title_reference.py. A valid receipt can show zero gestures. For evidence
of two-way delivery require positive gesture counts on both peers, matching
confirmed controls, state, swaps and audiovisual output, and a matching
baseline. These observations alone cannot show whether a particular
prediction used the hint, how quickly a physical display responded, or
whether independent machines agree.
