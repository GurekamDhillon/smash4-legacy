# Hero's rollback and host checks

The default suite uses Seimy's synthetic two-player driver game. Full-title
checks require private local data. Neither replaces tests on real controllers
and independent PCs.

Leave `S4_HEAP_INDEX` unset for rollback benchmarks. The experimental
index rebuilds after a restore and assumes the guest never edits free-list
metadata directly. External benchmark launches reject the exact value
`1`. New verifier receipts record `heap_index`. Only an explicit JSON
`false` qualifies for `--straight-reference`. Keep older receipts for
diagnostics and rerun the verifier before using them as a benchmark.
Synthetic runs, `--preview-probe` and standalone heap tests can still
exercise the index.

Use the same heap setting for `profile_replay.py` as for its verifier
receipt. The profiler checks the marker before launching. Loopback checks
share one environment snapshot across the reference and both peers.
Private checkpoint diagnostics can compare prediction policies with the
index enabled, but only the default heap qualifies for `--record-progress`.

## Independent fighter inputs on the full title

Use a clean Release build and an empty, ignored directory under `private/`.
Run `verify.py` with the complete extracted game parent, the generated image,
the matching binary directory and `tools/native-preview/GamePad-Pro.txt`.
Use `--from-frame 3000 --frames 120 --evidence private/seats/replay`.
Separately run the same headless executable with that game, image and script
from tick zero with `--frames 3126 --log private/seats/repeat1/title.txt`.
Create the repeat1 folder first. Keep the default clock and Vanilla rules.

After those baselines agree, run the following from the repository root.
Replace the three uppercase paths with your local files and directory.

```text
python -B tests/rollback/capture_seats.py private/seats --binary HEADLESS --image IMAGE --game GAME_PARENT
python -B tests/rollback/review_seats.py private/seats
```

The first command runs neutral, P1 right and P2 left serially. Each uses a
fresh working directory. Rerun after interruption to resume. Completed seats
must still pass review and match the executable, image and reference hashes.
Keep failed attempts for inspection. Start a separate directory after changing
the title installation or build. The second command only reads evidence.

Inspect frame 3006 on both screens. Identify each fighter, direction and the
unchanged opponent relative to the stage. Check the replay endpoint after
seven steps. A changed hash alone cannot identify a fighter. These sampled
CPU images cannot establish continuous rendering, hardware latency or a
finished match. Keep recordings, pictures, logs and game data local.

## Older x64 processors

Use `tools/build_game.py --legacy-cpu` with the usual private inputs and
a separate `--folder`. This selects baseline x86-64 for Clang, including
the archive reader. Keep the other build on the standard x86-64-v3 host.
Both need the same clean commit, compiler version, input script, clock,
return checks and optimization settings. Use Release, FULL digests and
straight captures with one display swap per tick and no restore footer.
Pick a steady in-match window with `--from-frame` after startup. Check both
build headers for the explicit CPU target before starting a long capture.
The older CPU never needs to run the v3 binary.

Run `python tests/test_legacy_cpu.py -v` to check CMake's compiler arguments.
For two straight logs from each target, supply the exact first and exclusive
last frame numbers and the full revision. For example, from the project root
in PowerShell, using private captures from frame 32 through 1037 inclusive,

```powershell
python tests/rollback/compare_cpu.py private/v3/evidence/run1.txt private/v3/evidence/run2.txt private/old/evidence/run1.txt private/old/evidence/run2.txt --revision (git rev-parse HEAD) --start 32 --end 1038
```

If the start time is nonzero pass it with `--ticks`. The comparison rejects
partial logs, missing system functions and mismatched outputs. Only the CPU
selection may differ across targets. Record the actual hardware and a real
two-player match separately. Matching synthetic logs cannot establish either.

## Real match evidence for the tracker

Build both executables together. The trial checks the trace revision and build
against its compiled values before any rewind. Keep the private traces for review.
A complete external archive, a real two-player match and playable frames require
independent confirmation. Supplying an archive path alone proves none of these.

For the two match gates, preserve the verifier result in metrics.receipt.
Keep scope external-unverified, archive_supplied true and task7_accepted false.
Retain only revision and build under headless and omit platform when publishing.
Never publish paths, scripts, game data or raw traces. A reviewer who verified
the match separately sets the outer metrics scope to real-pc-match, players to
2, playable and completeBase to true, frames and restores to confirmed, and
copies depth and differences. For the deadline copy load_plus_seven_ms.max
and at_or_over_12 into maxMs and misses. Report every percentile. A rounded
12.00000 maximum needs a fresh, clearly sub-12 result to pass the tracker.
Previous summaries without these checks need another run.

## Reproduce the combined check

Start from the shared handoff at `7967a801452cc517220a06a5849a18e1d5a499a5`.
Apply the separately reviewed Windows and engine patches as well as the Hero
tests. The plain handoff should fail the two new rollback regression tests.
Use a clean checkout with Python 3.12, Clang 23, CMake, Ninja, Zig and LLD.
On x64 Windows use the MSVC x64 developer environment.

```text
python tests/rollback/suite.py --name check-01
```

Choose a fresh run name. The command builds the fixture, tests failure cases,
and writes private logs under `build/check-01`. It verifies the current commit
at both ends. Use `summary.json`, `trial/result.json` and `peers.json` for counts.
Do not share raw traces, generated code, save data or game files.

The replay profile is a separate instrumented run on the same two references.
See PROFILING.md for the interpretation of the split measurements. The suite
also runs the device, training, parameter, presentation and response checks.
The response probe alternates direct and preview order. It compares entire
command streams after the same quantized stick change and counts the first
tick that differs from neutral. Its wall times exclude display and hardware.
See ../session/README.md for the additional native ENet tests.

- `checkpoint_contract` tests 16 distinct frames, same-frame replacement,
  writes to both old and newly dirty pages, expired frames and divergent tails.
- `native_order` compares 24 frames in independent processes after a discarded
  background-service constructor in one process. Only run it on the fixture.
- `host_contract` checks 37-byte synthetic adapter reports, explicit calibration,
  disconnected ports, corrected audio, silence and overflow. It also tests a
  discarded one-frame lookahead against 600 straight frames after a restart.
  No physical input, device output or screen is used.
- `input_contract` checks the packed S4 controls, malformed and late messages,
  conflict handling, history recovery and early-sample trust. The adapter maps
  controls to script precision before either simulation sees them.
- `peers.py` runs two separate simulation processes, each given only its
  player's script. The Python transport moves real datagrams across two IPv4
  loopback sockets. Delivery is scheduled in simulated one-way display ticks.
  For 0, 40, 80 and 120 ms, the next tick occurs after 0, 3, 5 or 8 frames.
  The simulation waits before speculating an eighth frame. Further 80 ms
  runs disable early reports or inject loss, duplicates and reordering.
  Each side must agree with an independent straight run at every confirmation.
  Early reports are synthetic, including deliberate errors. The test measures
  neither live network latency nor a final matchmaking session.
- `verify.py` first compares two independent traces of N + 6 frames after
  pre-roll. It perturbs one input per player to require a real drawing change.
  For each of N windows it predicts seven wrong inputs, restores the starting
  checkpoint and replays seven correct inputs. It verifies the endpoint, then
  restores again to advance one confirmed frame and checks it separately.
  Only the first load and seven corrected steps are timed. Capturing, prediction,
  hashing and the sliding confirmation sit outside that timer. Every comparison
  covers frame, swap count, memory, threads, drawing commands and audio.
  A correct replay can still miss the under-12-ms target. The report's
  `all_windows_under_12_ms` uses the count before rounding. A displayed
  maximum of 12.00000 can fall on either side of the threshold. Both the
  verifier and profiler reject inconsistent nearest ranks or overrun counts.

## Additional Windows diagnostics

With the handoff's `tests/windows/run.bat os` libraries built at the same
revision, run `python tests/rollback/windows_services.py`. This adds the
offline network, background service, audio and system guests. The sound
negative test requires an explicit callback pointer conversion in the local
fixture copy. The freestanding system guest links a small local remainder
helper in place of the PowerPC compiler runtime. No checks are disabled.

After building the fixture, `python tests/rollback/import_coverage.py PATH_TO_UPDATE_RPX`
compares the local program's imports against the compiled registry and counts
the runtime's own data declarations. It returns 1 when entries are missing.
This measures names registered. Several services still use placeholders.

## Short private probe from Seimy's preview

The original GamePad-Pro script at 17b258d pauses at frame 3190.
Its two-minute match cannot cover 10,006 uninterrupted ticks at 60 Hz.
Use a short diagnostic to test both players after the reported GO at 2940.
Use the same standard headless and rollback_trial build and full local archive.
Where the preview files are absent, read the input from the merged main branch
into a new private path. The following example runs from the repository root.

```powershell
git show 17b258d:tools/native-preview/GamePad-Pro.txt | Set-Content -Encoding ascii private/preview-route.txt
python tests/rollback/verify.py --preview-probe --bin-dir BIN_DIR --image IMAGE --archive ARCHIVE --script private/preview-route.txt --evidence private/probe-01
```

The probe preserves frames 0 through 2999 and drives both sticks and attacks
through 3125. Two independent processes must agree before 120 confirmations
and their six lookahead ticks are tested. The last tick may be at most 3160.
Both player perturbations must still affect draw hashes. Keep probe-input.txt
for profile_replay.py in place of the original script. Confirm gameplay
separately. The preview used diagnostic runtime changes, and these new inputs
can change gameplay. A passing probe cannot authorize Task 7.

### Partial title diagnostic

With only the update and four loose base archives available, supply the
update parent directory as UPDATE_PARENT and the loose archive directory
as BASE_FILES. Use a fresh evidence directory and the same reviewed input.

```text
python tests/rollback/verify.py --preview-probe --bin-dir BIN_DIR --image IMAGE --archive UPDATE_PARENT --probe-base-files BASE_FILES --script private/preview-route.txt --evidence private/partial-probe-01
```

This option requires the short preview route. Both headless runs receive
`--probe-update-only` and `--probe-base-files`. The rewind process receives
the same base directory. Each trace must begin with
`diagnostic incomplete base title`, which the normal verifier rejects.
The report has scope `partial-title-diagnostic` and keeps `task7_accepted`
false even when every comparison and timing check succeeds. Keep this
evidence separate from full-title and performance runs. The standard
profiler does not accept partial traces.

## Two peers after a shared route

Build `peer_trial` and `headless` together. Use a fresh report name.

```text
python -B tests/rollback/checkpoint_pair.py --bins BIN_DIR --image IMAGE --script ROUTE --origin 3000 --frames 36 --ms 0 40 80 120 --compare --game UPDATE_PARENT --partial-archives BASE_FILES --report private/checkpoint-pair.json
```

For the synthetic driver omit both game options and use the fixture image,
input.txt and origin 40. Each child independently runs the prefix. At the
origin it sees only its own future pad, with a new wire timeline starting
at one. The reference uses both scripted pad streams in a single linear run.
Compare every confirmed swap, memory, thread, drawing and audio digest at
the absolute frame. The two children also check corrected sample streams
and reject duplicate publication. The optional comparison repeats 80 ms
with samples off and then with packet loss, duplication and reordering.

Delays are simulated in whole ticks on local UDP. Early samples use scripted
future inputs with deliberate errors. This cannot measure physical latency,
confirm a complete match, or authorize online play. Keep logs private.

For an independent experimental arm repeat the same inputs with
`--ms 80 --coalesce-late-stick` and a separate report. Compare rewinds and
replayed ticks at the same delay. This policy can wait longer to apply
late speculative analog motion. The default remains immediate correction.

## Later private run

Wait for a real matched build and a demonstrated controllable two-player
interval. Compile the `rollback_trial` and `headless` targets from that same
revision and generated directory. Use the verified headless binary directory,
image, local archive, the exact input script, match-start frame and starting
tick count from the baseline.

```text
python tests/rollback/verify.py --bin-dir BIN_DIR --image IMAGE --archive ARCHIVE --script SCRIPT --from-frame MATCH_START --time TICKS --frames 10000 --evidence private/check-01
```

The script must drive both players and continue for six extra frames.
For this proof, choose an interval with one swap per tick and immediate
left-stick response on both sides. A stall or inactive port stops the run.
The runner never grants acceptance. Record the real result and timing for Hero
before advancing. Keep the real files and logs local.
