# Per-player jump timing after neutral air

The US v304 offline pilot accepts a shorter X buffer on each of two known landings. The title handles takeoff. The host suppresses a fresh early X edge until release when it falls outside that player's window. Window 10 leaves the stock press intact. Window 0 accepts the first actionable tick. This changes which presses take effect, without changing landing lag.

The [wider comparison](landing-windows.md) covered every strictly
post-contact boundary through ten ticks on the same two seats. All 80
early-input pairs with stock recovery and 64 with automatic recovery
produced the expected acceptance and suppression.
The separate X/Y sample passed all 112 corrected steps. The recorded
inputs do not establish custom controller mapping or physical latency.

The [directional landing check](landing-windows.md) used a separate
locally calibrated build for forward, back, up and down air. Standard
builds still use the two neutral-air timings described here.

## Simultaneous zero windows on the standard timing path

Three full US v304 recordings used one Windows x64 diagnostic executable
with the local directional calibration disabled. Compare stock landing,
automatic landing, then automatic landing with X and a zero-tick window
on both seats. The third case exercises the launcher settings through
the driver. This is a scripted GamePad and Pro test with Luigi and
Meta Knight, separate from launching the graphical menu.

Each capture covered 20 aligned cases, 1,725 recorded rows and 25
seven-step checks. All 525 corrected steps matched their uninterrupted
controls. The first two captures each changed 25 forecasts. With both
windows at zero, 23 changed and two early edges were suppressed.
Both seats rejected early neutral-air taps and held inputs until release.
Immediate jumps and fresh presses still worked. The 1,637 pass-through
rows matched the automatic control, including all directional cases.
The independent reader rejected nine altered controls.

The SHA-256 receipt digests in that order are
`78705d46758252cf0e45f5fc6946e64e908f42f23a4f74dc2da7e1c9c16a7beb`,
`a8dd73f8934a5314191653553adb7f021dbe9ff4dbc783b6a5c5c8337967e423`
and `2462ceef32f3af90795c1aa8dd7708dbd502da9f5434ae1da838c9eab34d8af7`.

## Testing the second jump button

The offline `landing_jump_match` runner accepts a final argument of
`x,x`, `x,y`, `y,x` or `y,y`. Omitting it preserves the original X route
and output format. Each letter selects one physical button for both
the initial hop and the follow-up on that port. The filter leaves all
other bits unchanged. It never translates a Y press into X. The title
must already recognize the chosen button as jump.

Run stock, 0,10 and 10,0 with the same selection in separate fresh
processes. Keep the `buttons` line with each receipt. Compare each
port's tap, hold, recovery, correction and window sweep with the matching
stock run. Keep a rejected button suppressed until that controller
releases it, even when the fighter handle changes during the hold.
An actual controller change clears the old input history.

The offline Legacy launcher, player and headless host accept
`--legacy-jump-buttons x,y` with `--legacy-jump-window 0,10`. The launcher
also accepts a pair of default-mapped tags as the source of the windows.
This session-only setting selects which button the timing filter sees.
It does not remap a controller or interpret arbitrary tag mappings. Each
title replay checks the selected pair before loading inputs. The default
X pair retains its original settings format. The previous full-title
receipts below cover only the original X behavior.

Compare the three private stdout captures in stock, 0,10 and 10,0 order.
For example, use `python -B tests/rollback/landing_jump_compare.py STOCK SHORT_P1 SHORT_P2 --buttons x,y`.
Omit the option for older captures without a buttons line. Check the
executable, installation, zero process exits and empty stderr separately.
The reader checks suppression masks and compares every reported fighter
state with the appropriate stock branch. Explicit button selections also
print the seven original and seven restored samples for each boundary.
The reader compares all 924 pairs across the two Legacy runs, including
both suppression masks, swaps, memory, threads, drawing and audio.
Older implicit X runs supply only the sweep counters.

## Candidate recheck

The full installation ran the stock control and both Legacy configurations again in three fresh processes on the gameplay sources at cbe6b13c79693324e737cf54b4c4159622919ae7. The new integrated test executable had SHA-256 0027a10a1e76064ba8b04834efd6ddf70b2ccbea3b4db4c2ac6883398e1a3e23. The stock, 0/10 and 10/0 output digests reproduced all three original receipts in the table below byte for byte. The renewed runs passed the source, executable, input, reference and output checks. Each Legacy process matched 66 independent boundary trials and 462 corrected ticks. Across both runs 4,928 fighter samples agreed with the stock controls. These results retain the same two-seat neutral-air scope and remaining checks.

## Reproduce the original control

Use the full base installation and matching local reference files. Build the optimized native host with the [integration check](../../tests/rollback/landing_jump_match.cpp) at `ce144cbb098f5a6c687f98ab8126a3aae9fb6284`. Use fresh processes and isolated saves for each run. The input route and original reference capture stay local. The integration executable was built just before the source commit. The compiler flag still named the parent 78c974d. Only the regular headless entry point consumes that flag. We verified the integration sources against the cited commit using file hashes and a direct source comparison.

```
landing_jump_match IMAGE SCRIPT TRACE GAME stock
landing_jump_match IMAGE SCRIPT TRACE GAME 0,10
landing_jump_match IMAGE SCRIPT TRACE GAME 10,0
```

For a manual check use **Legacy** and default controls. Select **Stock** landing to match the timings below. Leave **After nair · only if X jumps for both** checked, set P1 to 0 and P2 to 10, then select **Play offline**. Swap the values to test the opposite assignment. Offline Legacy starts with automatic landing and both windows at zero. Uncheck the filter and save if X is remapped. Vanilla does not enable it.

The native test warms up through tick 3260, checking 129 intact reference rows. Restore tick 3253. Use the recorded GamePad and Pro inputs with Luigi in seat one and Meta Knight in seat two. Jump together at offset 0 and tap A at offsets 50 and 30 respectively. Neutral-air landing starts at offsets 52 and 35. The first jump squat occurs at 66 and 51 and the first rising animation at 71 and 55. Test the second X press on time, one through eleven ticks early, absent and held.

## Evidence for `input-buffer`

Each receipt is the SHA-256 of a separate process's original standard output. All three runs used one native test executable with digest `689fc76433ccaaaf09e81c3ba94d7f2acbe537ce99b53dc2f6e43a8910aebaeb`.

| Profile | Starting windows | Receipt |
| --- | --- | --- |
| Legacy | 0,10 | `9f53248a5c207882a2cbc5bd785c5fd1691dc7939886284d161e14da9f174119` |
| Legacy | 10,0 | `145f9cc1ddb82c9046aa214e86ee3a0f2ffbf156522202b34292a3e13aef1211` |
| Stock control | Unfiltered | `6f1c4c20dc942f789d09b7879797ade7ba01d023ca17272a7d2cca351379dd9a` |

Both Legacy launches reproduced the original immediate squat and rise times. At ten ticks early only the seat set to ten jumped. Swapping the windows swapped the result. Across 1,232 reported branch ticks per launch, all 4,928 fighter status and motion pairs matched the expected stock tap or no-tap branch. These ticks include repeated branches from the same checkpoint.

Both launches started each sweep at zero for both seats. Changing only one window through 10 preserved immediate jumps and the other seat. All 66 boundary checks and 462 replay steps matched in each run. This includes the coincident on-time and boundary cases at zero. We restored the earlier setting after changing a future window. Each launch also matched 24 seven-step input corrections and 24 seven-step post-press replays. Holding a rejected press never created a late jump.

## Limits and follow-up

An independent review checked the build, the two captures and the control comparison. The demo covers default X after neutral air for Luigi P1 and Meta Knight P2 with recorded GamePad and Pro input. Test other actions, mappings, fighters, real controllers, respawns and peer play separately. Seat swaps and an interactive match also remain open. The tests do not establish an L-cancel, a latency budget, general rollback acceptance or complete Legacy gameplay. Recheck against the next candidate before carrying the demonstration forward.

Separate practice tests reproduced stale saved damage after a rewind and recapture at the same frame. Abandoned future slots now rebuild from their own input histories. The corrected practice suite passed 2,586 assertions. This is a synthetic regression check and still needs a live training session.

## Tracker review for input-buffer

A fresh stock control and both reversed Legacy settings reproduced all 4,928 fighter comparisons, 132 boundary cases and 924 corrected steps. A ten-tick early X jumped only on the seat configured for ten.

The pilot covers neutral air on Luigi and Meta Knight with recorded GamePad and Pro inputs. Mappings, respawns, other actions, physical devices and peers remain open.
