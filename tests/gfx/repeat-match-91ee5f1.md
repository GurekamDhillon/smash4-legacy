# Seimy review for Hero

## repeat-match

Tested native revision 91ee5f162e721ce5e8ab6ef6574cc043580a3f0a.
Two separate Windows x64 headless processes used the same local optimized
PSQ build, Intel UHD 630, complete US game and update, tick zero and no
save folder. The same recorded input controlled GamePad on port one and
Pro on port two through the match, results and rematch. There were 643
input records through frame 14600. Both processes exited successfully.
The strict audit verified matching executable fingerprints, matching input
IDs and zero missing system functions.

| Evidence | Both runs |
| --- | --- |
| Frame range | 0 through 14600 inclusive |
| Matching state rows | 14601 of 14601 |
| Picture requests per run | 14320 |
| Recorded draws per run | 14953 of 14953 |
| New images on each screen per run | 67 of 67 sampled render frames |
| RGB pairs | 34 identical, zero different |
| First divergent frame or sample | None |

The comparison covers guest memory, threads, graphics and audio command
digests and picture counts on every frame. Rendering was sparse at native
size with S4_FIXED_COVERAGE=1 and S4_SCENE_CLEARS=0. No persistent shader
cache was supplied. For each sample render its three preceding frames and
the target frame, merging the two nearby ranges into 13345-13351. Use
`--frames 14601 --from 0 --warm-up 0`. The local script, console logs,
exit records and captures remain private. Run the following on those two
private run directories.

```text
python -B tools/audit_replay.py RUN_A RUN_B --strict --samples 2490 2940 3050 3700 5500 8500 10580 11480 11800 12600 12980 13349 13351 13430 13540 13763 14600
```

The audit returned zero. Strict mode also rejects reusing one capture via
a filesystem link. All 75 driver checks in test_card_check.py passed.

## Review boundaries

This is a single-machine result with experimental fixed coverage. Frame
13430 matched on both screens. The older default coverage discrepancy
still needs a separate default run. This test establishes repeatability
on the tested setup only. It does not measure sustained FPS, display
latency or Cemu parity.

- For save-roundtrip see [private-profile restart results](../driver/save-restart-review.md).
  In-title setting changes and discard still need confirmation.
- For Vulkan and timing see [continuous performance](heap-and-register-review.md).
  The most recent continuous run averaged 51.29 FPS and missed 7532
  deadlines. Do not use the replay audit to clear sixty-fps.
- Hero should review repeat-match against the tested configuration and
  retain the separate decision-lock and menu-approval gates.
