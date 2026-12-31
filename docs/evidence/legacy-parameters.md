# Offline Legacy movement and landing checks

These switches run only in local Legacy sessions with a full game. Vanilla, network play, partial installs, and unchanged Legacy sessions keep their earlier behavior. The launcher starts with both experiments off. A selected tag supplies its own saved jump window. An explicit pair of window values overrides the tags.

## What changes

* `--legacy-auto-landing yes` shortens the native landing parameter for neutral, forward, back, up and down aerials. Each duration becomes half its old value rounded down to an integer, with a one-tick minimum. The title decides whether the attack has a lagged landing. Other actions still use their own durations. This experiment uses the current title's parameter values. Matching Melee's individual move data and the optional manual timing rule are separate tasks.
* `--legacy-dash FILE` reads the 23 returning fighters' initial dash speeds from [the locally prepared table](../../game/prepare.py). It joins character codes to internal fighter kinds. Character-select positions are unsuitable for this lookup. The experiment preserves the other 42 parameter rows and every other attribute.
* `--legacy-jump-window P1,P2` recognizes both measured neutral-air rates for Luigi and Meta Knight. This remains an X-only pilot under default controls. See [jump window evidence](input-buffer.md) for the earlier sweep.

The game validates and decompresses its original stream. Only an exact single-call US v304 table with the expected size, Adler checksum and CRC enters the overlay. Both options together use a temporary table and commit only after both transforms succeed. The source archive, disc, and saves receive no parameter writes. Only the game's decoded working copy changes. Replaying the decode computes the same copy again.

## Independent table check

All 115,063 bytes agreed with an independent reconstruction for each of the four configurations. The 65 rows contain 325 landing fields. Fifteen of the 23 initial dash values already matched the private reference. The eight differences were Mario, Kirby, Fox, Luigi, Captain Falcon, Peach, Zelda and Dr. Mario. A second read of the original local archive matched the original input.

| Configuration | SHA-256 of the decoded working copy |
| --- | --- |
| Unchanged | `1fe59897df70eddd462686657f436df0c3f766b01c0d9a0530ef01d1dbc108dc` |
| Dash | `2da8318a7502ceab4a950bef1b3e1dfc651dfa078abf1e2e94d0e84cc9129c20` |
| Landing | `541050179cb0ec47495a71aed1eb5c4d5ebf2ecfdb86cc2fc95a23b8f77fb364` |
| Both | `7dfeac7bcd28ec7a3c06f01a2b08aedcd0ddaafb21e9a69bca4fd6a1763828c2` |

## Full-title controls

All tests used isolated, muted native processes on Windows x64. The US v304 two-player route uses recorded GamePad and Pro inputs with script ID `38B97129C0872D9C`. Each process boots its own match, then branches from frame 3253. Keep the guest, inputs, captures, derived files and serial logs private.

The [dash test](../../tests/rollback/legacy_dash_match.cpp) tries the nine two-stick combinations, then three direction changes after a light turn. Stock matched 129 historical control frames and 108 archived fighter samples. In both directions the magnitude of Luigi's first dash impulse changed from 1.28 to 1.30. Initial displacement began the following tick. Meta Knight stayed at 1.75. His recorded body state agreed across all 180 samples. Both processes replayed all 12 branches in reverse order and reproduced 84 corrected steps per process. Changed parameters naturally change guest RAM across profiles. Other fighters still need live checks for additional multipliers.

The first dash comparison used the same observer before adding the explicit C++ velocity and displacement assertions. The independent offline verifier checked those assertions from the recorded samples.

| Capture | SHA-256 of the private console record |
| --- | --- |
| Stock dash | `c6eb5c8cf5df5b5812efb5d5f67edd8ab7fde90d5ed1b6739c059310bc22d5ea` |
| Legacy dash | `cc66bddbf5206b93fa54db19144166f94682ed5e23e14bb96b0af2a6bb003b12` |
| Stock aerial sweep | `81d12deb9118af3148d038e41b9ad47dabebd336a5a39355afe8b1a4b8310b6c` |
| Shorter aerial sweep | `e3d9c5aa2dbc7ace1fdef88b64192bc05a37eb7e78a9e8e697297a7334779e17` |

The private aerial sweep used 18 branches of 91 steps and three seven-step restores per branch in each profile. Every replay reproduced the original actor samples, picture count, memory, threads, drawing and sound hashes. A separate audit compared 2,184 overlapping rows with the exploratory build. It also verified the expected motion rates from the original parameters, common modifier and animation durations. The eight independent fighter and move pairs were Luigi's neutral, forward and back aerials and Meta Knight's five aerials. Three autocancels and two jumps without attacks kept their prior landing behavior. Luigi's vertical inputs took another route. Both vertical aerials remain unverified.

A neutral-air follow-up jump started after 7 ticks for Luigi and 8 for Meta Knight, down from 14 and 16. Without a follow-up action, the idle transitions occurred after 10 and 11 ticks, down from 19 and 22. Waiting for idle overstates the actionable delay.

## First available jump during a short-hop aerial

The [match program](../../tests/rollback/auto_landing_match.cpp) and [cross-run verifier](../../tests/rollback/auto_landing_compare.py) cover an accelerated descent with the same attack timing as a no-down control. The runtime and test sources in the linked observer match `7c3fbe2`. Its SHA-256 is `19c5962857397369efeb77a6892cf3754a88274c98c85b5cc5f3b3938e528c65`. A later path and diagnostic change is checked separately. All timings below count simulation steps from the first jump tap.

| Input or transition | Luigi on P1 | Meta Knight on P2 |
| --- | ---: | ---: |
| Takeoff | 5 | 4 |
| Neutral-air attack | 25 | 17 |
| Optional down tap | 28 | 20 |
| Contact without down | 52 | 35 |
| Contact with down | 38 | 26 |
| Stock jump squat after the down route | 52 | 42 |
| Legacy jump squat after the down route | 45 | 34 |
| Legacy airborne again after the down route | 50 | 38 |

The two Legacy sessions swapped their zero and ten tick windows. Each used no follow-up, an immediate tap, and taps one and five ticks early. The zero seat rejected early presses, the ten seat accepted both, and both seats jumped on an immediate press. No shoulder or manual cancel input was sent. The verifier checked that the fighter remained in the landing motion up to the expected action boundary. It also checked 446 common Legacy frames before input divergence or on identical branches.

| Mode | Forward steps | Replayed steps | Different predictions before correction | Output SHA-256 |
| --- | ---: | ---: | ---: | --- |
| Vanilla | 608 | 224 | 20 | `8ca60da0db50825c26b6103878e31437770460e0c24e891012d42fd6dd783765` |
| Legacy 0,10 | 608 | 224 | 21 | `a402077dcac7385d284946635770ee22ff3830f11119b8d8304d9e9d31a7b8f4` |
| Legacy 10,0 | 608 | 224 | 21 | `35b68c484b4720bc54849afab786d82898507ed0e6771fc3dc12f09cd0edea2f` |

All 96 seven-step replays agreed with their forward samples, including 62 forecasts that initially diverged. These are repeated branches inside three separate matches. There is no direct observation of the internal fast-fall flag, network link, visual flash, physical controller or player preference here. Full roster parity, profile defaults, manual timing and real peer sessions remain open.

To repeat, build the `auto_landing_match` and `legacy_dash_match` targets with the local title. Run the former with the private image, input script, game directory and mode `stock`, `0,10` or `10,0` in separate processes. Supply the three standard-output files in that order to the Python verifier. Run the latter with modes `stock` and `auto`. Only the `auto` run needs the prepared local `dash.txt` in its working directory.

## Windows host

The follow-up build `185f648` marks modified traces as diagnostic before their frame header. The host emits a message only when the table matches and an overlay actually applies. It reads UTF-8 filenames through a filesystem path on Windows. The Unicode filename test and all eight invalid CLI combinations passed. The three native fixtures checked jump edges, the 325 fields, all 23 dash owners, invalid inputs, and combined updates. The 32 launcher checks include a C++ Options menu writer feeding the Python launcher and native jump filter.

Both optimized binaries linked. The Windows player remains unlaunched here. The linker reported an imported DllMain warning from XInput, and the headless title repeated the earlier stock system-content lookup warning. Neither message establishes working physical devices or display output.

For a direct check of the production command line, use [the script and trace tool](../../tests/rollback/auto_landing_cli.py) to prepare the private route. Select `--profile legacy --legacy-auto-landing yes --legacy-jump-window 0,10` in the headless host with `--frames 3329 --from 3253 --check-restore 15`. Run the tool's `verify` command on the corresponding 0,10 match observer and the resulting trace.

A preliminary export sent down as −1 on a percentage axis. The comparison caught this at tick 20. The corrected export sends −100. The initial mismatch is retained privately and excluded from evidence.

Using both pilots together on revision `185f64893b881791e86e3e24960b35465ff097e2` completed 3,329 frames, 3,069 picture requests and 221 seven-step restores without a replay difference. The three diagnostic headers identified the 0,10 windows, automatic landing, and initial dash. A runtime message confirmed the decoded table was updated. The private trace SHA-256 was `c04aef6bf622f869440cab89a080c6c8d21cbb42bbf56199a0163b529920efd3`. The fast-descent route used scripted inputs in a headless host. This run says nothing about the visible frame rate or two-machine rollback performance.

The corrected production run with only automatic landing and the 0,10 windows matched all 76 recorded frames in the independent observer and passed all 221 restores. Its trace SHA-256 was `6b56ae63c1160081d133802512c970da32fa4219736989da4f79f80aa4b6cdc2`. The run with both options and the corrected landing run agreed on frame numbers, picture counts, thread state, draw and audio hashes for all 76 rows. Memory hashes differed on all 76 rows, as expected with different dash tables.

## Rollback cost

A separate instrumented full-game route compared a stock build (A) and an experimental scalar filter (B) with the same historical host `ec1c6c0`. The private comparison used the same initial state and inputs in each process. No experimental guest object ships with these changes. Each run covered 60 actual seven-step corrections and 480 comparison points. All reference checks passed. Both orderings favored B on the median paired ratio, with 36 of 60 faster corrections in A1/B1 and 48 of 60 in B2/A2.

| Restore plus seven steps | Median | p95 | Worst | Under 12 ms |
| --- | ---: | ---: | ---: | ---: |
| Control | 46.7058 ms | 56.7874 ms | 64.8212 ms | 0/120 |
| Candidate | 45.0061 ms | 53.5814 ms | 59.9007 ms | 0/120 |

The median of the 120 paired ratios was 0.9583. The timing includes the restore and all seven simulation steps. Profiling is enabled. This is a screening test, and the historical host differs from the current landing pilot. It cannot replace the required 10,000-correction test or establish online latency. The next performance work needs to reduce repeated guest simulation. Dropping graphics and audio hashes would break the test.

| Run order | Private output SHA-256 |
| --- | --- |
| A1 | `eb929b427061a162a6ac9a8099097e255a1e5cb89e48c488c912d6fd86c66f9d` |
| B1 | `eee905244dc366bcf60762c780e25db5bca402e01f8259a0aa0ee7fa4647526e` |
| B2 | `47bcace04ea2ae780e9dcf7d433dac122160761db6b2d8b52b759967153d5d37` |
| A2 | `3e974e663ce60fe8b2f92cdddf2574983c2181346f26c24519dca2d52e2a34f8` |
