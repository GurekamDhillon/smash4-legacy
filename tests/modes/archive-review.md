# Read-only archive checks and long replay

## Stage data

Windows x64, working tree on d7d3929. Build the adapter from the
trusted checkout with Clang and the existing local Release runtime
libraries. Supply the resulting library explicitly. The reader uses the
same virtual base and update view as the title. It does not extract the
archives. Stage exports go into a temporary child of the private scratch
directory and are removed on completion.

```text
clang++ -std=c++20 -O2 -Wall -Wextra -Werror -fms-runtime-lib=dll -shared tests/modes/content_reader.cpp BUILD/content.lib BUILD/zstd_reader.lib -lshell32 -o private/content_reader.dll
clang++ -std=c++20 -Wall -Wextra -Werror -O1 -I runtime/ppc tests/modes/stage_contract.cpp -o private/stage_contract.exe
python -B tests/modes/test_archive_stages.py private/content_reader.dll
python -B tests/modes/archive_stages.py private/stage_contract.exe private/content_reader.dll GAME.wua private
python -B tests/modes/stage_rejections.py private/stage_contract.exe private
python -B tests/presentation/test_dump.py
```

Two synthetic archive tests and 14 extracted-reader tests passed.
The stage rejection harness accepted both controls and rejected 25
malformed cases. The local US archive produced the following totals.

| Check | Count |
| --- | ---: |
| Stage IDs and matching restores | 110 |
| Layouts with collision / supplemental layouts | 185 / 8 |
| Spawn and respawn points | 740 |
| Boundary sides | 740 |
| Ledges | 458 |
| Edges / slopes / vertical | 5786 / 3776 / 667 |
| Degenerate segments skipped | 1 |
| Changed layouts rejected / changed restores rejected | 550 / 550 |

These probes use exported geometry and synthetic trajectories. The
alternate in the test is a copy with matching geometry. Actual stage
approval, moving collisions, live camera and knockout behavior remain
separate. There were 168 layouts with model references.

The stock index has 448 complete body and picture sets across 55
non-Mii fighters. Reaching ten per fighter requires 108 more complete
sets. This count checks index entries only. A separate read of the
mounted update tables with the shop and UI parsers in
`tools/dlc_inventory.py` matched all seven fighter and eight stage
flags with the corresponding shop keys. This does not validate installed
add-on markers, entitlements, button access or a live DLC match.

## Long title replay

Windows x64, Intel UHD 630, local optimized PSQ build, two scripted
seats, complete local US game and update, no save folder, tick zero.
Each run used a separate process and working directory. Record and
playback used the same executable within each pair. Native Vulkan
samples used S4_FIXED_COVERAGE=1, S4_HEAP_INDEX=0 and S4_SCENE_CLEARS=0.
The second pair used S4_VIDEO_TRACE=1. Use private absolute paths.

```text
--image IMAGE --game GAME --profile legacy --log frames.txt --frames 14601 --from 14580 --check-restore 400 --draw card --sample-only --pictures 2940,10580,11480,13349,13351,13430,13763,14600
--script INPUT --legacy-record STORE --legacy-save-mode auto
--legacy-replay STORE/replay-000001
```

Use line one with line two for capture and with line three for playback.
No optional movement table was applied. The input spans a full match,
results and rematch. The reference pair used 2f1486c. The second used
b20c51f with the decoder change published in dd035ae. Each of the four
processes completed 14601 frames, requested 14320 pictures, issued all
5497 sampled draws and completed 36 seven-frame restores without
divergence. There were no missing system functions.

Within each pair the 21 logged state rows and all 16 TV and GamePad
images matched exactly. Both playback processes reported a final state
match. After the decoder change the sampled images still matched the
old images, but the old and new final state rows differed. Do not mix
replays across builds. No timing, full frame-by-frame identity, physical
controller, speaker or independent-machine claim is made here.
