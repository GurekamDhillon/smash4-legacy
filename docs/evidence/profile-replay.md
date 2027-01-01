# Saved profiles in the match runner and Legacy playback

## Starting state

In a private Windows x64 test, two full US update 304 runs started from
copies of the same 108-file test profile. A third used a fresh boot.
Keep the executable, input, profile contents and movement settings fixed
when comparing paths. A profile can affect the observed motion even
when the fighters and selected ports agree.

Append `--saves EXISTING_PROFILE` to the
[roster runner](roster-movement.md) command, after `--timing-batch`
if used. Without it the runner still starts fresh. Use an isolated test
profile, never a live save. This option reads a complete snapshot into
memory. It cannot create a missing directory or flush changes to disk.
The ordinary player retains its writable save path.

The optimized test executable used the roster and host changes in
7491406 on 2f1486c. It was built before the commit and identified itself
as a local build. Its SHA-256 was
`aad41b6fb183fc1095fb1b5148c2557f9cfc599b1fde367248197d7e95865921`.

* Luigi and Meta Knight completed 42 movement and 15 timing branches per
  run. All 1,197 corrected steps matched their own reference observations.
  A separate empty profile stopped before simulation and remained empty.
* Both saved launches produced identical branch output. The fresh
  control matched the previous fresh run. All 108 files kept their
  digests and modification times.
* Forward flick and reversal had different horizontal positions across
  the two starting states. Each seat differed on 30 samples. The neutral
  animation clocks also differed. Fighter kind, ownership and status
  agreed across all 2,334 comparisons. This rules out treating a fresh
  session as a substitute for the saved one in a motion comparison.
  It does not establish the cause of each difference or full roster parity.

## Record and play back after a cold start

Use separate working directories with separate logs. Use a fresh private
replay directory. Capture with the first profile, then launch a new
process using a byte-identical second profile. Supply the same image and
installation to each. Use the common options on line one with one of
the two remaining lines.

```text
--image IMAGE --game GAME --profile legacy --frames 3352 --log LOG --check-restore 15
--saves PROFILE_A --script INPUT --legacy-record STORE
--saves PROFILE_B --legacy-replay STORE/replay-000001
```

On 7491406c750d99c518966423d6398d622991577f the optimized Windows x64
headless host ran 3,352 frames per process with 3,092 picture requests,
223 seven-step restores per process, zero differences and no missing
system functions. No optional movement file was applied. The two logs
matched byte for byte with SHA-256
`6aeaf1175f60b01a06d4f9b9d037e84ca70f9a76805388e18aff18f5852b2f63`.
A playback attempt with a different starting state failed before the
first frame. Both profiles and the replay were unchanged. The known
system content lookup warning remains. Picture requests measure work
issued by the title. This run did not measure displayed frames, audio,
network latency or the correction time budget.

## Player choice and presentation

On Windows, `--legacy-record STORE --legacy-save-mode previous
--legacy-save-prompt yes` lets either player save with X or discard
with B after a successful recording. Release both buttons before
choosing. The keyboard fallback uses I and K. The prompt runs after the
last simulation tick and times out after 45 seconds. Held buttons,
conflicting choices, reconnects and changes of input source must not
silently save a replay. The player linked and rejected 17 invalid
configurations before opening devices. The state machine was exercised
in isolation. Windowed and fullscreen appearance and physical controller
use still need inspection.

For continuous drawing runs captured with `--draw-from-to`, use
`python -B tools/match_pacing.py RUN --verify`. A single captured
rematch can use `--window rematch`. The verifier requires a continuous
record, fresh TV and GamePad samples, a later visible change on each
screen per measured phase and consistent timer costs. It preserves all
measured misses. See [the continuous route](../../tests/gfx/indexed-match.md)
for the separate measured results. Physical display pacing remains open.
