# Save restart review for Hero

## Private title run

The headless driver accepts an opt-in `--new-test-saves DIRECTORY`
instead of `--saves DIRECTORY`. Use a new child of an existing private
folder. The driver rejects existing directories, conflicting flags and
partial title probes. Only a successful run calls the same disk store
as the windowed host. Failed runs can leave a new scratch directory.
Never use an existing player profile as the output.

On Windows x64, the local optimized build based on 91ee5f1 with this
driver change used the complete US title and the match input script.
The first process ran with `--frames 3201 --from 3200 --new-test-saves
SESSION`. It reported a pending flush before the final store and wrote
107 save files plus the folder marker. Two more processes independently
used `--frames 3201 --from 3190 --saves SESSION`. All three completed
with zero missing system functions. The two reloads matched every
logged row from 3190 through 3200. The first boot and reload had
different state at 3200. The file inventory and all file digests
remained unchanged after each reload.

Run `python -B tests/driver/test_save_target.py HEADLESS` to verify
the seven destination guards without game data.

## Menu host

`python -B tests/presentation/run.py` passed 13 programs. The host
passed 7260 checks in eight original cases plus 292 checks in three
fresh processes with one temporary profile. The first saved manual
landing for player one and buffer 1 for player two. The next process
verified both, edited both settings and exited before pressing Back.
The last process confirmed the original settings on both ports.

## Remaining validation

The title run verified persistence and repeat loading. The two specific
option edits and discarded changes were exercised in the menu host.
For save-roundtrip, repeat a visible setting change inside the title,
relaunch and verify its value, then abandon a second change and check
again. Keep all save files and local input scripts private.

## Full title follow-up on dd035ae

The isolated US title run now covers both named settings in the game's
Controls screen. Windows x64, Intel UHD 630, native Vulkan samples, two
scripted pads, local optimized PSQ build of b20c51f plus the video change
published as dd035ae. Each launch used a new working directory and log.
No user's saves were loaded. Input and screenshots remain private.

1. Start with `--new-test-saves NEW --frames 4611`. In Smash, Controls,
   create two temporary names. With the GamePad turn off Tap Jump for
   the first name. With the Pro controller turn off Smash Attack for
   the second. Leave the other toggle on for each. Choose Save on each
   screen, back out of Controls, and return to the main menu. The driver
   stored 107 files plus its marker. The last sample after leaving the
   menu returned to the movie and missed three draws. The movie remains
   a separate issue in [video checks](../os/video_checks.md).
2. Restart with `--saves NEW --frames 3931`. Inspect both saved names.
   Turn off the remaining enabled toggle for each and back out without
   saving. Reopen both editors within this process to check discard
   independently of the read-only disk policy.
3. Restart again with `--saves NEW --frames 2371`. Check both names and
   both controller types. The inventory and combined digest of all 108
   files were unchanged across the reloads. All three runs exited zero
   with zero missing system functions.

Use `--draw card --sample-only --pictures LIST` with each private script.
The table identifies TV frames in the three respective runs. The two
settings in each original panel matched the reload, in-process reopen
and final restart exactly. The intervening edits changed only one row
per player. Both names and controller icons were inspected separately.

| Pad | Save | Reload | Edit | Discard | Cold restart |
| --- | ---: | ---: | ---: | ---: | ---: |
| GamePad | 2755 | 2580 | 2720 | 3410 | 2370 |
| Pro | 3870 | 1790 | 1900 | 3930 | 1790 |

Run `python -B tools/presentation/check_saved_controls.py --player A1 A2 A3 A4 A5 --player B1 B2 B3 B4 B5`
with the ten distinct BMP paths in table order. The comparison uses
the two fixed 1920x1080 layout regions, including their visible values.
It does not validate prompt text or physical input. The middle of the
discard dialog was blank although its buttons were visible. Confirm
the outcome by reopening the editor. This run covers the stock title's
named controls and does not establish Legacy-specific menu approval.
