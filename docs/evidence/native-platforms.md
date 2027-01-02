# Headless platform comparisons

These checks used public test programs and generated inputs only. The workflows ran on isolated hosted workers. No title image, game recording, controller input or save data left a local installation.

## Apple silicon and Linux

The [macOS ARM64 comparison](https://github.com/seiiimy/smash4-legacy/actions/runs/53217190678) and [Linux ARM64 comparison](https://github.com/seiiimy/smash4-legacy/actions/runs/53217842270) used the engine from [#220](https://github.com/seiiimy/smash4-legacy/pull/220). Revisions `9015936` and `49d3d15` differ only in their verification workflow.

Each comparison compiled the repository’s synthetic `tests/driver/guest.c` once and used identical guest bytes on both architectures. Each native host rebuilt the headless engine and ran neutral and exchange inputs twice, 300 frames each. Local repeats had to match before comparing hosts. Both ARM64 hosts matched their Linux x86-64 reference across all 600 frames per comparison. Cross-host comparison normalized only platform and build labels.

| Observation | First changed frame | Changed frames |
| --- | ---: | ---: |
| Guest memory | 13 | 287 |
| Threads | 13 | 287 |
| Graphics commands | 13 | 287 |
| Audio samples | 14 | 286 |

These checks compare commands and samples before device output. They do not establish display timing, sound playback, physical input or a completed match.

## Two-seat movement

[Apple silicon and Linux x86-64](https://github.com/seiiimy/smash4-legacy/actions/runs/53217011667) and [Linux ARM64 and x86-64](https://github.com/seiiimy/smash4-legacy/actions/runs/53218185819) produced the same SHA-256 for the entire text trace, `72c7e4b6bab0418e32e4c78c1621d4b9af82812fe32cdca9cfc4a6dd85fd6b48`. Rebuild from [#223](https://github.com/seiiimy/smash4-legacy/pull/223) with contraction disabled.

```sh
clang++ -std=c++20 -O2 -ffp-contract=off -Iruntime/ppc tests/game/movement_parity.cpp -o parity
./parity --write trace.txt
./parity --compare trace.txt
```

The test uses the Legacy adapter with a synthetic world. It checks binary32 boundaries and writes 17 fields per seat over 1,120 ticks. It then restores 160 deliberately wrong seven-tick predictions and checks each corrected row. Compare a trace from one host with `--compare` on another to locate the first differing field. Full-title replays remain required.

## CPU experiment

The [paired-product comparison](https://github.com/seiiimy/smash4-legacy/actions/runs/53218185819) passed 196,776 scalar and 196,824 comparisons per AVX configuration. The [separate timing experiment](https://github.com/seiiimy/smash4-legacy/actions/runs/53219320884) used nine measured blocks of stock, candidate, candidate, stock. Each build used the same changing inputs.

| Synthetic case | Median candidate time divided by stock time |
| --- | ---: |
| Six eligible groups | 0.9991 |
| Six eligible groups with NI | 1.0228 |
| Five eligible groups | 1.1007 |
| No eligible groups | 1.4961 |

Keep `--paired-products` disabled by default. Only the first case approached a tie. These measurements do not predict game speed or satisfy the rollback deadline.

## Windows player

[The clean Windows run](https://github.com/seiiimy/smash4-legacy/actions/runs/53219664247) on `d81086c` built a synthetic driver fixture with Zig and Clang and passed the launcher and build suites. The runner linked both `play.exe` and `headless.exe` in one build. The test rejected a save destination before startup. The actual player executable ran 60 simulated frames and restored frame 53. Each of the next seven matched memory, threads, submitted graphics commands and audio samples.

To repeat the local check with your own content from the repository root in Windows Command Prompt, keep the output folder isolated and replace the argument with your own path.

```bat
tools\build_game.bat --game "YOUR_CONTENT" --folder private\full --player --build-only
private\full\build\game\play.exe --check-startup private\full\generated\image.bin --game "YOUR_CONTENT"
```

Use the build report to locate the player if you also selected the peer build. The normal launcher uses the confirmed report to resolve two installed players. A failed build or a stale report cannot redirect it to an arbitrary path.

This command exercises the executable without opening a display, audio endpoint or controller. Full matches, active presentation, independent network peers, and the correction budget remain separate checks.

## Selection and launch

[The integrated loader run](https://github.com/seiiimy/smash4-legacy/actions/runs/53218506883) tested `dc3fd19`. The old loader failed 20 assertions when conflicting records were followed by duplicates. The corrected loader passed all 30,388 catalog checks. The host passed 3,309 checks, including replacement of a stock image without changing size or modification time, port-specific refusal, cancellation without scoring and retry. Other tests covered Windows line endings, roster comparison, catalog reopening and add-on availability. The test bytes are invented. Actual displayed models and portraits remain separate checks.
