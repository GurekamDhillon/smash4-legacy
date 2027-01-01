# Legacy replay controls

## Run a local replay

Use the same build, platform, mounted game, frame count, startup time and Legacy settings on both launches. Use a fresh log file for each run. These commands are for a clean offline profile. Leave explicit saves off. See the [four-process check](../../tests/host/test_title_replay.py) for the full sequence and the isolated write-failure fixture.

```text
headless --image IMAGE --game GAME --profile legacy --frames 3329 --check-restore 15 --from 3253 --legacy-movement TABLE --script INPUT --legacy-record replays --log record.txt
headless --image IMAGE --game GAME --profile legacy --frames 3329 --check-restore 15 --from 3253 --legacy-movement TABLE --legacy-replay replays/replay-000001 --log playback.txt
```

* Automatic saving is the default. The recording directory remembers `--legacy-save-mode auto` or `--legacy-save-mode previous`. In previous mode the explicit recording request performs the save-previous action after the session ends.
* Add `--legacy-retry BACKUP` when recording to allow one write retry from the retained recording. A successful primary save leaves the backup untouched. Invalid encodings and exhausted file numbers do not trigger a retry.
* Playback reads both players from the selected file. A rewind during recording or playback reuses input already delivered. No additional replay frame is consumed.
* Replay startup reads the mounted content to detect changed files, which adds startup time. Keep the replay data local. The file binds the build, start state, configuration, inputs and end state. It does not store game assets.
* The separate `play` integration at `bfed4db` supports the same recording and playback flags with `--frames N`. Omit the headless script and log options. Capture uses the replay format's 0.01 axis precision before simulation. Playback ignores live controls. Ordinary play retains full input precision. Use the same revision to create and consume recordings.

## Full-title review

The complete US installation ran in four fresh headless processes with the optimized Legacy movement profile at `cbe6b13c79693324e737cf54b4c4159622919ae7`. Every process reached the match from boot, executed 3,329 frames, requested 3,069 pictures and completed 221 restores without a difference. The detailed frame logs cover 3253 through 3328. They match byte for byte, and agree with the earlier scripted control over the logged range after ignoring the revision line. A known system content lookup warning appeared in these launches. The frame logs reported zero missing system functions.

| Operation | Result | SHA-256 of process diagnostic output |
|---|---|---|
| New directory | Automatic save | `54c22ae06af5c415ce86c7e88e09a1d603ba75fc5873920e0cac05e29c72395b` |
| Explicit save previous | Persisted the mode | `46d2489972ab18d79a02b3d7272a6ab28c4bbcaebae9622296015358b5f60880` |
| Restart with blocked storage | Restored previous mode and retried in the backup directory | `93e0a953818e2886a9ca6340beffd61431ee81dd7d8229d6fa80a4d8e1b45e81` |
| Cold playback | Consumed the backup with no input script and matched the ending state | `09f1da026bf7a588fd7504591aa0fca05d5785a7ebb1994507ac8a5734de39fb` |

Each receipt is the digest of an original standard error stream. The first and last streams identify the two reviewed operations. The three serialized recordings were byte-identical, with digest `827fe8c6edbebb8a0242a84a293ba1bd397c3d631ea478ab58e827aeea37dd15`. The four frame logs share digest `bae556e7bd9fe38a88834544eeeebc1b9a7934c098bee5ae9bbf992d693293f4`. The blocked primary directory still contained only its original two recordings. No test wrote to the user's save or replay folder.

The headless demonstration covers file controls, persistence, recovery and playback. The optimized Windows player linked with GameCube and neutral landing support. Ten invalid configurations returned before window or device initialization. A separate synthetic test exercised both controller paths and restart compatibility. Live menu interaction, real controller recording, actual display and speaker output, longer matches and end-to-end windowed playback remain open.

## Tracker review for te-replays

Four full-title launches covered autosave, saving the previous match, persistence, an unavailable primary store and a cold restart from the backup. All three replay files matched. Each launch ran 3,329 frames and 221 restores without divergence.

The independent review on 1 January confirmed all five file operations in the replay check on the tested revision. The reviewer reconstructed both players’ 6,658 input samples and checked the backup after the primary store rejected writes. The four launches used the full game in headless mode. They provide no evidence of physical input, visible playback, speaker output or a later release build.
