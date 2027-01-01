# Manual landing in an offline match

## Running the pilot

This option is for a complete US v304 installation. It covers neutral aerials by Luigi and Meta Knight. Keep the default build for other rules. The menu, network and renderer still need separate integration.

1. Configure the existing game build with `-DS4_NEUTRAL_LANDING=ON` and `-DS4_SOURCE_SLOTS=OFF`. The two pilots both replace one translation unit. The build checks the original inputs and creates private copies of two units in the build tree. Keep both the generated and build directories private.
2. Build `neutral_landing_match`, `headless` or `play`. Use the normal complete local profile with `--profile legacy --legacy-neutral-landing manual,auto`. The left value selects player one. The right selects player two. Each can be `manual` or `auto`. Explicit per-seat rules and the automatic parameter table cannot be used together.
3. For the [controlled test](../../tests/rollback/neutral_landing_match.cpp), pass the image, recorded pad script, game path and mode as four arguments. Use the original private recording with ID `38B97129C0872D9C`. Run a separate process for each mode. `stock` keeps the pilot disabled. The test is compiled out of ordinary builds.
4. Run [the standalone checks](../../tests/game/manual_landing.cpp) with C++20, exact floating-point behavior and `runtime/ppc` on the include path. Run `python tests/test_neutral_overlay.py` to check that the adapter refuses changed or ambiguous inputs.

## What the driver does

The input history and feedback timer follow the fighter and controller identity on each seat. Rewinding restores the history and the chosen settings. The first step after a restore resolves the live owners again. During a tick the pilot requires the eligibility flag, a matching status transition, neutral attack ID and the expected lag parameter, in that order on one fighter. Other values keep their original behavior. The pilot changes the base duration returned to the landing initializer and preserves that answer on subsequent reads during the same landing. The title still applies its own modifier, animation duration and playback rate.

The timing check includes the contact frame and the six preceding frames. Holding a shoulder does not renew the window. A fresh press one frame later cannot rescue a miss. With automatic settings, eligible landings use half lag and suppress the flash. The current feedback check reads RGB and strength from the simulation. It does not confirm that the game displayed the flash.

## Integrated results

The local match used the real title in an optimized, muted Windows process. The build reused unchanged optimized objects and rebuilt the driver, test, player, headless host and two adapter units. The private manifests identify the inputs. The inherited compiler banner identifies the older host baseline. The CMake and private build paths produced byte-identical adapter sources. The interactive player linked and was not launched.

The driver received the canonical digital shoulder input and checked the two active fighters, including the eight-slot registry on this installation. The title asks for a duration on contact and again while deciding whether the fighter can act. The driver retains the first decision for the same seat and landing, restores it with each checkpoint, and clears it on a status transition. It never reuses a press to create a second contact.

In the first driver experiment the animation rate changed, yet a second query returned the original duration. The first discrepancy against the fast-descent control was in thread state on frame 3287. Across 76 samples, 42 thread hashes, 11 draw hashes and 37 audio hashes differed. Those results were excluded.

After the fix, the two automatic seats followed the same 0,10 jump-window input as the earlier [parameter-table test](legacy-parameters.md). All 76 picture counts and thread, draw and audio hashes agreed. The per-contact build left the table alone, so the memory hashes of both approaches differed on every sample. Each build separately passed 221 restores over 3,329 frames. The final contact trace SHA-256 was `b54d5b4bb68f3c4dfebaca835660a0e5d0fff56c9bb6b2959b02c3ae054d31db`. The host still reported the system-content lookup warning. Five disallowed command lines were rejected.

The [comparison tool](../../tests/rollback/neutral_landing_compare.py) takes seven paths. Supply the original automatic landing observation for 0,10, the corresponding automatic table trace, the new per-contact trace for auto,auto and the four match test outputs in the order below. Keep all inputs private. It checks the two different approaches against the real title route. It rejected the first experiment and ten more invalid controls.

The four separate match runs covered 15 branches each. Each branch runs for 81 ticks and repeats in reverse branch order. Saved states at offsets 32 and 49 precede landing. Two more at 40 and 57 carry an active decision. After injecting predicted inputs the test restores each snapshot and compares every corrected frame, including the timing history, simulation state, draw stream and sound. Each process checked 840 corrected ticks. The last two branches require jump squat and takeoff after a success or a miss. A matching playback rate alone cannot satisfy them.

The source revision is `16e38b3a10e87ccdaaff68febfd6d83393e75ced`. Each run produced 58 distinct prediction results. These hashes cover the short individual test receipts. They identify the runs and cannot substitute for replaying the test on a new build.

| Mode | SHA-256 of result |
| --- | --- |
| stock | `a44a2e234c8d6f0782f3c9a66434ddd73df8cfd297574ead1ce4b079e17fcd07` |
| manual,manual | `b29fbeb8fa43cd605f5cc382ea9a48e0e4137be033da0ffdf421de487d21f262` |
| manual,auto | `98bb598dc231a9275a11f16dc2b60b7f6aa881a9b2d6d2e2c5df7e0343fe7c2d` |
| auto,manual | `b6075964892853caa435296ea73be09f317269e52558c1a8808ed92d75aa00a9` |

## Earlier observation and prototype

An independent stock observation of eight landings recorded six pre-contact decisions and four original rate calculations. A private experiment then used a separate copy of the timer. It matched 129 control frames, repeated 18 branches of 88 ticks in reverse order and matched all 504 replay steps across 72 seven-tick restores. It recorded 14 successful manual cancels, 12 misses, two automatic landings and eight bypass or disabled controls. An independent reader matched 260 colored and 2,908 clear feedback samples and rejected 23 altered recordings.

| Fighter | Base duration on miss | On success | Ticks to idle on miss | On success |
| --- | ---: | ---: | ---: | ---: |
| Luigi | 14 | 7 | 19 | 10 |
| Meta Knight | 16 | 8 | 22 | 11 |

Returning to idle takes longer than the first opportunity to act. See [the earlier follow-up jump check](legacy-parameters.md) for a different measurement. The observation and prototype SHA-256 values are `03f000203fa6ef2c74ad095b58bcedf598be34bebf5321f365c8844f0a5ecb09` and `678cf4a6b492cc7d8c0d257f5ea221226b1a7222dec94ce7b1c6b256275519d6`.

## Remaining checks

The offline pilot and the gameplay adapter now discard the timing window,
hitlag edge, flash and duration on an ownership change. A shoulder held on
the same device must be released before it can start another window.
An unowned sample tracks only the physical hold. Recheck both seats with
a held shoulder, a release during the gap and a new press on return. Repeat
from the same pre-change checkpoint with corrected inputs. The synthetic
cases in `manual_landing.cpp` and `runtime_adapter.cpp` use supplied
ownership changes. They cannot establish when an actual respawn occurs.

Both held-input regressions failed against the original code. The first
gave the replacement fighter a short landing. The second gave it the
wrong duration and flash result. With the change, the Windows fixtures
passed the contact permutations, 5,717,261 adapter checks and 3,191
landing checks. The adapter also drops the old stock's queued actions.
A held R cannot become a fresh dodge or buffered press, but a concurrent
new A still works. The correction test rewinds directly from frame five
to the input for frame two. Losing the shared registry still invalidates
both seats until the driver can validate both owners again.

`History::push` accepts a hitlag observation for each seat on the current
tick. The synthetic `hitlag_edges` test holds a shoulder on each seat for
three ticks, freezes one seat and releases during the freeze. Replaying seven
ticks with the last frozen tick changed should move contact between age
six (green) and age seven (red) without changing the partner. It also
checks an older hold and loss of ownership during hitlag. The offline
driver still supplies no hitlag flags. Verify a per-fighter hitlag source
against actual impacts before enabling that path in a match.

The neutral pilot is off by default. Additional fighter kinds and aerials, mapped analog input, hitlag retention in live play, respawn resets, menu preferences, visible on-model feedback and two PCs remain open. A new controller or fighter handle resets a timer, but a true stock loss with the same handle still needs independent observation. No approval or final pass follows from this pilot.

## Rollback performance

A separate comparison on the historical host `ec1c6c0` compared the scalar filter to the same filter with eight additional units using paired memory transfers. Both variants kept all seven simulation steps, the same reference states and the full comparison. All 1,920 reference points matched. The transfer variant was quicker in 64 of 120 pairs. Reversing the execution order changed which variant had the better paired median. Neither experiment is part of the landing pilot.

| Restore plus seven simulation steps | Median | p95 | Maximum | Under 12 ms |
| --- | ---: | ---: | ---: | ---: |
| Scalar control | 43.6835 ms | 52.8711 ms | 61.3677 ms | 0/120 |
| Additional transfer optimization | 43.5111 ms | 51.7120 ms | 57.4014 ms | 0/120 |

The candidate's median for guest simulation alone was 41.8399 ms. Capturing and hashing were measured separately. Even eliminating the entire restore time would leave the simulation over budget. A 10,000-correction pass on the reviewed release build remains open.

## Initial dash across four fighter pairs

This separate experiment used the [dash parameters](legacy-parameters.md) with the neutral landing pilot off. It selected the fighters with recorded menu inputs and confirmed the loaded identities. Each pair ran the same 12 branches in stock and Legacy, with 84 corrected steps per mode. The four pairs accounted for 672 corrected steps. Each seat had eight signed dash entries. The table shows magnitudes at entry and the number of sampled horizontal positions that changed after entry with the stick held.

| Private recording ID | Fighter | Stock | Legacy | Changed positions |
| --- | --- | ---: | ---: | ---: |
| `E21A6BD711FB5780` | Luigi | 1.28 | 1.30 | 53/53 |
| `E21A6BD711FB5780` | Fox | 2.40 | 1.90 | 53/53 |
| `091EFE88F8D2D5CF` | Luigi | 1.28 | 1.30 | 53/53 |
| `091EFE88F8D2D5CF` | Captain Falcon | 1.70 | 2.00 | 53/53 |
| `3F6A94B2EB3A12EE` | Mario | 1.60 | 1.50 | 0/53 |
| `3F6A94B2EB3A12EE` | Kirby | 1.50 | 1.40 | 53/53 |
| `DDB13500780F99BC` | Peach | 1.50 | 1.20 | 53/53 |
| `DDB13500780F99BC` | Zelda | 1.60 | 1.10 | 53/53 |

The held-stick test failed for Mario. All eight impulses changed, but on the first movement tick both profiles reached a speed of 1.60. This is consistent with his title acceleration and speed cap. Adding 0.0998 and 0.04 to 1.50 already exceeds that cap. Position alone would hide this difference. Keep this case open alongside dash duration, reference positions and the eighth changed entry, Dr. Mario, who was unavailable on the fresh selection screen.

A second Mario and Kirby test returned each stick to neutral immediately after dash entry. It ran in both modes with another 168 corrected steps. Their positions now differed between profiles on all eight first movement ticks and all 53 samples per fighter. In the positive direction, Mario moved at 1.555 in stock and 1.455 in Legacy. Kirby moved at 1.4507 and 1.3507. The direction reversed as expected on the opposite input. Releasing the stick exposed a real difference that holding it masked. This test has its own outcome and leaves the original held-stick failure intact.
