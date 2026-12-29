# Vulkan performance handoff for Hero and Claude

**Status — partial.** The scripted match, rematch and return to character selection ran headlessly. Stable 60 FPS and interactive presentation remain open. Keep `sixty-fps` active.

## Published work

Repository [seiiimy/smash4-legacy](https://github.com/seiiimy/smash4-legacy). Verified main at [f437c56](https://github.com/seiiimy/smash4-legacy/commit/f437c560efb6f24e806513c355bf1d235b822b65). See `tests/gfx/draw_bridge.md` for measurement details.

- `a9667f7` integrates Hero's changes through #126 and adds optional half-size rendering.
- `2d7533b` tracks CPU writes to MEM1 through texture flushes and rollback.
- `f359d79` adds optional third-size scene rendering to both launchers. Visible resolution is 640 by 360. The padded target uses 640 by 363 pixels. Crops, clears, sampling and tiled export account for scaling. Text and distant details get softer.
- Only third-size mode reuses rolling texture checks for the exact global GPU flush mask 0x0f. Keep the full refresh for 0x02 when drawing resumes. Broadening this exception produced 16 stale images during testing. Writes without CPU notifications may still appear late.

## Release test on i3-10105 and Intel UHD 630

Equivalent launcher settings were `--fast --third-scene --no-scene-clears`. Use a warm pipeline cache and the same extended replay. Draw frames 2673-3190, 5400-6000 and 13163-13763 with 60 warm-up frames per window. Run captures separately. Local evidence under `work/repo/private/p127-release` includes `times.txt`, `frames.txt` and `run.txt`. Game data and generated files stay local.

| Segment | Mean FPS | p95 ms | Frames over budget | Median game / drawing ms |
| --- | ---: | ---: | ---: | ---: |
| First combat | 64.84 | 19.19 | 76/518 | 10.91 / 3.37 |
| Later combat | 60.43 | 21.75 | 234/601 | 10.66 / 5.14 |
| Rematch | 55.16 | 21.99 | 426/601 | 10.56 / 6.98 |

Overall 59.66 FPS with 984/1720 frames within 1000/60 ms. All 380071 recorded draws executed. The final simulation state matched at 13763. This checks one state, not pixel equivalence. Simulation continued between windows with drawing disabled. No presentation or physical inputs were tested.

## Local CPU experiment

The isolated build in `private/p127-isolated/hot.ninja` enabled Hero's `S4_LOCAL_PSQ_ZERO` in eight compilation units. Runtime sources matched main. The measured binary stays local. The initial cache below selects the same eight units using the repository's existing CMake option. The repeat in `private/p127-hot-final` reached 61.62 FPS overall, 64.88 / 63.16 / 57.71 FPS by window. Late frames were 87/518, 170/601 and 300/601. Rematch p95 was 21.51 ms. All 380071 draws executed and state matched at 13763. Early combat p95 worsened to 20.91 ms. A single run and one matching state are insufficient to enable this by default.

### Configure the CPU comparison

On native Windows x64 with Clang, Ninja and x86-64-v3 support, add
`-C tests/gfx/uhd630-psq.cmake` to the normal CMake configure command
with your own generated sources in `S4_GENERATED`. Use a fresh build
directory under `private/`. For the control use another fresh directory
without the initial cache. Keep all other flags identical. Check for
`local-psq-zero` in the experimental configuration. The timings above
came from an isolated Ninja build before this cache file was added.

## Other evidence

- 68 launcher tests passed. Vulkan checks passed 7552/7552 for each of standard, half and third resolution after the resume fix. The game-file guard passed.
- Earlier half-resolution build in `private/p127-full` rendered through frame 25500, including menus. The final state matched. Inspected combat at 8500, rematch GO at 13430, scores at 22300 and character select at 25500. It executed 6043332/6043358 draws. The 26 omissions occurred during startup. Surface warnings remain. A concurrent build affected timings, so use this run for progression only.
- Half-resolution paired runs `p127-pair1` and `p127-pair0` passed the lighting comparison in both outputs across all three windows. Repeat this comparison at third resolution before declaring visual parity.

## Next steps

1. Profile the rematch starting around 13614, where 17 frames in a row exceeded budget. Drawing time doubled relative to early combat while median game time barely changed. Separate surface copies, vertex uploads and GPU waits before trying further changes.
2. Repeat with identical clocks and input. Compare tail latency, consecutive misses, draw counts, hashes and both outputs. Keep strict rendering as the reference.
3. Run the full replay with the final candidate. Validate interactive input, presentation and frame pacing separately when a visible test is authorized. Keep the 60 FPS milestone open until verified.
