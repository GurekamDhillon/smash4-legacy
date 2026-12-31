# Ground jump timing and the roster match runner

## Use the movement setting

Prepare a private movement file with [the existing converter](legacy-parameters.md). Use `--profile legacy --legacy-movement FILE` with the full installation in the optimized headless host or player. This choice uses both the initial dash velocity and the ground jump startup time. The earlier `--legacy-dash FILE` still changes only the dash. The two flags are mutually exclusive. Neither changes the source files, Vanilla or the network rules. These controls are still opt-in. The [launcher](../../launcher/README.md) exposes both choices for offline Legacy play.

The loader validates each imported count as a whole number from 1 through 9. It checks signed integer field 12 of all 65 decoded US v304 rows before writing anything and keeps the existing length, CRC, Adler and row identity checks. An invalid reload leaves the earlier settings intact. The 23 returning fighters are matched by kind. The local reference changes 18 startup counts and leaves five equal to stock. It makes no timing change for the other 42 rows. The timing change uses the game's takeoff logic without forcing a particular animation or translating controller events.

## Reproduce a two-seat test

Build [roster_match](../../tests/rollback/roster_match.cpp) from the same sources as the game. Use the two-player US v304 recording that reaches neutral at frame 3253. Each recording requires its own script ID and its actual two fighter kinds. Supply expected startup ticks separately from the installation or prepared reference before running. The executable refuses a mismatched recording, selection or timing. Keep the image, installation, pads, local dash.txt and console output private.

```text
roster_match IMAGE PADS GAME stock SCRIPT_ID_HEX KIND1 KIND2 NATIVE1 NATIVE2
roster_match IMAGE PADS GAME dash SCRIPT_ID_HEX KIND1 KIND2 NATIVE1 NATIVE2
roster_match IMAGE PADS GAME movement SCRIPT_ID_HEX KIND1 KIND2 TARGET1 TARGET2
```

The two opt-in runs look for dash.txt in their own working directory. Give the stock test its own clean folder. The runner boots once per pair and mode. It replays each branch for 18 ticks, repeats the batch in reverse order and checks a seven-step correction per branch. The aerial cases rewind to tick 7 from the first input. Other cases rewind to the neutral start. A complete result must match fighter identity, action, animation, position, kinetic state, memory, threads, drawing, picture count and sound after correction.

For jumps the test checks every release from tick 1 to 9 plus a sustained press. Tick zero is the first press. A release at tick 4 means held for ticks 0 through 3. Takeoff requires a status change, the matching motion, positive velocity and increased height together. The release threshold also has to separate the two takeoff speeds. Other actions record their actual transitions for review. Repeating a move perfectly does not establish accuracy against another game.

## Local results

The optimized Windows tests ran in separate muted processes using a full local US v304 installation. The first sweep used an instrumented test program with 39 branches before adding the three stage controls below. It used the same updated movement implementation as the final runner. The incremental build retained its earlier compiler banner. Private source and object digests identify the tested inputs.

| Fighters | Script ID | Stock ticks | Legacy ticks observed | First full jump if released at |
| --- | --- | --- | --- | --- |
| Luigi and Meta Knight | `38B97129C0872D9C` | 5, 4 | 4, 4 | 5, 5 |
| Mario and Kirby | `3F6A94B2EB3A12EE` | 5, 4 | 4, 3 | 5, 4 |
| Bowser and Pikachu | `398FBB2FB30E2771` | 8, 4 | 8, 3 | 9, 4 |
| Luigi and Sheik | `AFDEA1EAA998F78D` | 5, 4 | 4, 3 | 5, 4 |
| Luigi and Fox | `E21A6BD711FB5780` | 5, 4 | 4, 3 | 5, 4 |
| Luigi and Captain Falcon | `091EFE88F8D2D5CF` | 5, 5 | 4, 4 | 5, 5 |
| Peach and Zelda | `DDB13500780F99BC` | 5, 6 | 5, 6 | 6, 7 |

Seven independent runs covered 11 distinct fighters and 140 jump sequences. The observed last short release matched the Legacy takeoff tick for each seat. The stock column uses the installed reference. Separate control runs confirmed the original timing on the first three pairs. The seven movement runs matched 1,911 corrected steps. A preliminary selection intended for Sheik and Ganondorf loaded King Dedede and Ganondorf. The runner rejected it before testing moves. A revised route loaded Sheik with Luigi.


## Expanded checks

The table lists ten successful 42-branch runs. The last two columns show the last press length that produced a short hop for each player, in ticks. Each player also produced a full hop with one additional tick. The independent reader verified the two fighter identities, release thresholds, impulse, first rise, height and every corrected observation.

| Fighters | Script ID | P1 | P2 |
| --- | --- | --- | --- |
| Luigi and Meta Knight | `38B97129C0872D9C` | 4 | 4 |
| Mario and Kirby | `3F6A94B2EB3A12EE` | 4 | 3 |
| Yoshi and Pit | `A4DC6D3F321ED34E` | 5 | 5 |
| Luigi and Samus | `3D93732B0DE229AE` | 4 | 3 |
| Luigi and Ganondorf | `EBD8E027963B7082` | 4 | 6 |
| Rosalina and Jigglypuff | `29F461ACFD456928` | 5 | 5 |
| King Dedede and Marth | `A974496D09310978` | 6 | 4 |
| King Dedede and Donkey Kong | `015B0D3950D3FB01` | 6 | 5 |
| King Dedede and Ness | `0944F85C74BBD00A` | 6 | 4 |
| Luigi and Link | `20687EC114C9366D` | 4 | 6 |

- All 420 branches repeated in reverse order. The 410 non-idle predictions diverged, and all 2,940 corrected steps matched. The first two pairs also matched all 1,482 shared samples from the earlier runner. Counting overlapping fighters once gives 22 across both sweeps, including 18 of the 23 returning fighters with a private reference.
- Each pair uses 3,253 initial simulation steps plus 2,100 for both visits, prediction and correction. Booting once for each branch would require 138,726 steps instead of 5,353. That comparison counts requested steps only. It does not measure frame rate or rollback latency.
- The stage matters. P1 grabbed a ladder on vertical inputs in the tested setup, including with the right stick. P2 produced up and down aerials in the Yoshi, Luigi and Rosalina pairings with Pit, Samus and Jigglypuff respectively. An earlier attack during a dash produced a forward smash. A platform edge can also interrupt the later attack. Retest across fighters on level ground before accepting those actions.
- The separate initial dash regression matched all 84 corrections. An optimized headless launch with movement enabled reached 3,329 frames, 3,069 picture requests and 221 matching restores. The player linked before the final Link correction. The corrected roster runner ran headlessly. The 33 launcher and profile tests ran without opening the player's window. There is no claim here of on-screen feedback or a controller test.

### Recording controls

Aiming P1 at Zero Suit Samus, Wii Fit Trainer, Link or Charizard in the compact menu script selected King Dedede each time. P2 selected Marth, Donkey Kong, Palutena and Ness as intended. All four runs stopped at frame 3253 before taking data. Reject the affected P1 routes. The dedicated Yoshi and Rosalina routes succeeded. For Marth, Donkey Kong and Ness, the table counts only new launches with King Dedede explicitly requested and the same recordings checked again. No result from those launches applies to an intended but absent fighter. The Palutena pairing still needs its own run.

Two attempts to reposition both players with controller input failed the idle check at 3253 and were discarded. A third attempt moved P1 only and also failed the idle check. Keep those routes outside the table.

### Link's takeoff

Link initially stayed grounded for seven ticks on all ten inputs. The game divided the seven-frame animation by the requested six ticks. Its single-precision increments reached 6.9999995 at the deadline. The correction advances only the preceding clock sample by one representable float when the validated owner, action, motion, rate, offset and two adjacent clocks match that case in the offline movement mode. The title still decides whether to jump and selects the motion. The write goes through the tracked memory page so it rewinds with the rest of the frame.

The table includes the successful Link run on the corrected build. All 294 steps matched after prediction and correction. The first nine recordings used the build before the precision correction. A second Luigi and Meta Knight run on the corrected build matched the entire earlier output byte for byte and is excluded from the table totals. In a separate stock run, the identical recording produced the original five-tick startup for Luigi and seven for Link, with another 294 matching corrections. The fixtures exercised both seat addresses, all 56 missing reads and one-field errors in the clock conditions. The remaining returning fighters to check are Mr. Game & Watch, Falco, Dr. Mario, Mewtwo and Roy.

## Timing diagnostics

A separate instrumented run on the earlier host at `ec1c6c0` traced 60 real seven-step corrections with 480 matching reference checks across starts 3132, 3139, 3142, 3147, 3210 and 3288. Scheduler slots 8, 25 and 18 accounted for 93.8% of the observed slice time. The same five busiest end sites appeared in every combination of start and step. These locations group work by where a slice finished. They do not identify the instructions responsible for its cost.

In the paired transfer experiment (120 corrections per version) the candidate took 43.51 ms median, 51.71 ms at the 95th percentile, 54.75 ms at the 99th percentile and 57.40 ms worst. The control median was 43.68 ms. The simulation portion alone took 41.84 ms at the median. Reversing the run order changed the winner. Neither version had a single result under 12 ms. Keep the existing path and profile the work inside the guest ticks. The 12 ms budget, full match timing on a release candidate, online acceptance and roster parity remain open.
