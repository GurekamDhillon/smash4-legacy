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
