# Checkpoint input comparisons

Use the same local `headless` and `peer_trial` binaries and the same image
for all arms. Choose a checkpoint after both controllers are connected. The
default span is 36 ticks. Allow time for 12 pairs to replay the prefix.

```text
python -B tests/rollback/checkpoint_pair.py --bins BIN_DIR --image IMAGE --script ROUTE --origin 3000 --frames 36 --matrix --report NEW_REPORT.json
```

For a previously validated partial-title diagnostic, add `--game UPDATE_PARENT`
and `--partial-archives LOOSE_DIR`. The linear oracle and both peer processes
use the same scope. The report stays diagnostic and cannot approve task 10.

Hero's host can add `--record-progress` to that partial-title matrix command.
After all six pairs, the runner checks the deltas against the directional
receipts and updates the active subframe estimate and timeline in the
local tracker. Repeated evidence for the same revision is a no-op. Keep
raw reports private. Review and test the tracker diff before pushing.

For the private three-arm experiment, use `--matrix --compare-stick`
without `--record-progress`. Each schedule uses three fresh pairs with
early input off, immediate, then coalesced for eligible late stick hints.
The third arm must match the authoritative datagrams and both initial
prediction baselines. Its costs relative to the other two arms appear
under `stick_comparison`. This mode does not change the shipping policy.

For the stricter experiment use `--matrix --compare-old-drift` instead.
The baseline remains immediate. Only the third arm is marked
`coalesce-old-drift` in `old_drift_comparison`, after both child processes
acknowledge that policy. For a single early-enabled arm use
`--coalesce-old-drift` in place of `--coalesce-late-stick` in checkpoint_pair.py
or peers.py. The latter keeps its no-sample control unchanged. The strict
policy can defer small same-direction drift on a replay span of at least
four frames. It can change speculative output. Neither experimental
comparison can be recorded as tracker progress.

First predictions are counted once per speculative frame. A rescue means
the first guess was correct where holding the last confirmed pad would
miss. An introduced error is the reverse. Repeated use of a hint during
replay adds work without counting as another first guess. Check both
accuracy and replay cost before changing the policy.

Each pair repeats one script and impairment schedule with early reports off,
then on. In `one_way_ms`, element zero describes packets from P1 to P2 and
element one describes packets from P2 to P1. The corresponding `scheduled_ticks`
are whole display ticks rounded up. Symmetric links use 0, 40, 80 and 120 ms.
The two asymmetric links use 40 and 120 ms with directions swapped. Every
19 ticks per direction they delay one tick's packets by three ticks, add
single-tick jitter twice, lose two consecutive ticks and duplicate another.
P2's pattern is offset by three ticks. Optional samples never advance a fault
counter. The comparison rejects different COMMIT or ACK bytes or schedules.

Each confirmed row must match all six linear-oracle fields, in order. A
missing row fails the run. `max_ticks_without_row` counts silent ticks before
the first row or between batches, excluding final ACK drain. `max_rows_in_tick`
measures catch-up. The two peers can have different cadence on asymmetric
links. Each peer must keep the same cadence counters across its own arms.
The comparison deltas sum each statistic over both peers before subtracting
OFF from ON. Tick counts measure the simulated link, not wall-clock latency.

Configure both binaries with the same known `S4_REVISION` and compiler
options. Before the first exchange both peers must match the reference
build and the preceding frame's six fields. The controller relays datagrams
through two Python loopback sockets and exchanges messages with native
peers over pipes. This measures simulated schedules on one host.

Only received duplicates and observed out-of-order originals satisfy the
impairment checks. A schedule alone cannot pass them. Each matched pair
writes a separate `.pair-N.partial.json` with `complete=false`. Use a fresh
report name on each invocation. Only the final file has `complete=true`
and even that file keeps the release acceptance flag false.

The offline checks stub out subprocesses and UDP endpoints.

```text
python -B -m unittest discover -s tests/rollback -p test_checkpoint_matrix.py
```
