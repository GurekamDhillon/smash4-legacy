# Windows presentation and mode review

Tested on Windows x64 with Clang 23.1.7 against 11de4d0 plus the
test-only change to host.cpp in this commit. All inputs were synthetic.
No controller, display, title assets or network peer were used.

The first run failed both portrait-path assertions in
both_players_on_screen. Windows can supply a short TEMP alias, while
FileCatalog resolves the list parent. Resolve the test root in the
expectation and keep the exact fighter, slot, filename, port and layout
checks. No catalog or link protection was changed.

| Command | Result |
| --- | --- |
| python -B tests/presentation/run.py | 13/13 programs, 26410 checks in the 12 counted suites |
| python -B tests/presentation/test_dump.py | 14/14 passed |
| python -B tests/presentation/test_roster.py | 15/15 passed on native Windows including the symbolic link case |
| python -B tests/test_legacy_te_inventory.py | 7/7 passed |
| python -B tests/modes/run.py | 300 two-seat replay frames and 64 draws per seed for 0, 71 and 4294967295 across reversal and restart |

Evidence for review covers menu-navigation, costume-selection,
te-outfits, te-friendlies, te-training, te-replays and te-stages at
the fixture level. The roster link test skipped under restricted
permissions and passed on the native rerun. These tests do not
establish real portrait or stage parity, physical P2 reconnect,
in-game save persistence, approval or cross-machine compatibility.
Seimy still needs matched screen captures and the second-machine
comparison. Hero reviews results and retains sign-off.
