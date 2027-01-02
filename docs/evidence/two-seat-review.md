# Two-seat movement, peer and simulator checks

## Two-seat movement

The archived Windows build used the timing and probe sources at `cbe6b13` with an existing private guest build. Both seats had the same fighter. The review checked the saved starting states, controls and corrected rows across 57 trials. All 399 corrected rows matched. The corrections cover seven ticks per trial, not every tick in the following observations.

* In trial 17 a single tick of ZR input started standing grab on both seats at tick 0. The installation catalog distinguished motion 114 from running grab, pivot grab and pummel. Both motion clocks advanced through frame 17 at rate one without displacement. The control stayed idle. Only ticks 0 through 6 were corrected. Contact and throw outcomes were outside this trial.
* Trial 33 and its jump control matched through tick 9. Neutral R on tick 10 produced EscapeAir on both seats through tick 17. All eight positions on each seat matched jump-only, with zero horizontal speed. This comparison includes the correction over ticks 7 through 13.
* Trials 34 and 35 matched the stationary guard control through tick 4. Inward and down inputs on tick 5 produced separate action and motion pairs on both ports. The first motion was on tick 6. By tick 17 the roll had moved 19.519554 units inward and the spot dodge 1.999996 units outward.
* Trial 38 matched the forward run control through tick 4. Reversing on tick 5 took signed inward speed from 1.5 through 0.988920 to -0.429680 on tick 6. Position receded on each tick from 7 through 17. The control never reversed.

For trials 34, 35 and 38 the correction covers ticks 0 through 6. These are observations on a single matchup. Invulnerability, other input windows, Legacy tuning and full reference comparisons remain open.

## Vanilla loopback

Two Windows processes on one PC at `4061b48` confirmed 3,126 scripted ticks apiece with a local title installation. Both agreed with a separate offline trace on controller streams, state and output. The peers reported 2,866 swaps and 16,734 blocks per audio device each. The two sides rewound 31 and 34 times, replayed 31 and 35 ticks and reached depths one and two respectively. This tests the peer protocol over local UDP. Direct launcher transport, independent PCs and a full rematch still need verification.

## iOS simulator

The [iOS 18.5 simulator run](https://github.com/seiiimy/smash4-legacy/actions/runs/53219828295) compiled synthetic training and movement programs from `27d66bc` and ran them in an isolated iPhone 11 simulator. Training options and replay passed. Two movement runs matched the [native trace](native-platforms.md) for both seats, 17 fields per seat across 1,120 ticks. The comparison used the full trace and checked its digest. This run never launched the title or contacted a physical device. Rendering, audio, input, suspend and resume, and a network match remain open.

## Rematch recovery

Peace reviewed the two-seat loader on Linux. A retry through a new stage confirmation lost the previous score. A button pressed during file I/O could immediately skip the refusal. An extra rotation could also consume the next stage.

The [combined test run](https://github.com/seiiimy/smash4-legacy/actions/runs/53222267111) on `0286ab0` exercises Same, Random and Round Robin, with results visible and skipped, and both seats. Each case refuses three starts before comparing eight subsequent games with an uninterrupted set. The menu suite passed 4,558 checks including 2,580 for rematch recovery. The host suite passed 3,317 checks including a repaired outfit on one seat and reuse of the other seat.

The old migration code overwrote a newer list in a controlled staging test. The upgrade now checks the source list again after writing its temporary file. The tests covered 8 upgrades, 8 installed-folder cases and 19 recolor cases. These are synthetic cases with a single writer expected in production. Full match display and physical disconnects still need verification.

## Scheduler comparison

The [scheduler experiment](https://github.com/seiiimy/smash4-legacy/actions/runs/53221816945) compared the reference scan and proposed runnable and waiter indexes on the same Linux runner. Each arm produced 3,362,278 switch entries, matched 1,000 frame hashes and detected both injected differences at frame 500. All 56 rule checks passed. The six interleaved runs compared a total of 3,000 synthetic corrections without a difference.

The median of the three run medians moved from 33.71 to 33.64 ms. That test includes eight saves, eight frames and a hash. It cannot establish the restore plus seven-step budget or justify changing the production scheduler.
