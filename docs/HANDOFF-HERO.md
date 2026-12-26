# Handoff for Hero

**You can start your half now.** Rollback tests, timing, networking and input can be written against
`runtime/driver/driver.h` with a made-up game. They keep working when the real game replaces it.
**Still blocked:** accepting Task 7 with the real game. It has never been compiled or started.

## Start here (Windows)

Use the terminal and tools you used for `tests\windows\run.bat os`.

```
python tests/driver/fixture.py
```

It builds a small two-player game and `headless`, plays the same input twice for 600 frames, goes back 7 frames
every 7, and must end with `PASS`. Then put your tests in `tests/rollback/`: **every `.cpp` there becomes a program**
linked with the engine. Run the same command again to build them. They end up in `build/driver-fixture/out/`.

```cpp
#include "../../runtime/driver/driver.h"
#include <cstdio>
int main(int argc, char** argv) {                    // argv[1]: build/driver-fixture/gen/image.bin
  if (argc != 2 || !driver::start(argv[1], {})) return 2;
  driver::Pads pads;
  pads.player[0] = {os::PadKind::GameCube, os::PAD_A, 0.8f};
  pads.player[1] = {os::PadKind::Pro};
  for (int i = 0; i < 60; ++i) { driver::capture(); if (driver::step(pads) != driver::Step::Done) return 1; }
  const driver::Hashes before = driver::hashes();
  if (!driver::restore(53)) return 1;                // the start of frame 53
  while (driver::frame() < 60) { driver::capture(); if (driver::step(pads) != driver::Step::Done) return 1; }
  puts(driver::hashes() == before ? "same" : "DIFFERENT");
}
```

## The boundary you asked for

| You asked for | Here |
|---|---|
| Deterministic start | `start(image, options)`. Same image, saves and `start_time` give the same run |
| Step one completed frame with both inputs | `step(pads)`. `Done`, `Ended` or `Stuck` |
| Capture and restore the start of a frame | `capture()`, `restore(n)`. The last 16 are kept |
| Completed frame number | `frame()`. `pictures()` is how many the game itself has shown |
| State hashes | `hashes()`: memory, threads, drawing commands, sound |

A frame is 1001/60000 s of counted time, never a real clock. `threads()` lists what every game thread waits for.

**Start-of-match checkpoint.** Captures cannot be saved to a file: they hold thread stacks. The checkpoint is an input
script plus a frame number. `headless --script input.txt --from N` replays to the match and logs from there. The log
starts with revision, build options, platform, script identifier, start time and run length. Two runs must give
identical files. The script format is in `runtime/driver/script.h`.

## Your five missed cases

| Case | Now |
|---|---|
| Input sent to an unused slot | Fails. One player's stick changes for one frame, the controller words are made equal again, and the rest of memory must differ. Checked for each player |
| Wrong image signature | Refused, as are cut and empty images. The engine and the test share one loader, `runtime/ppc/image.h` |
| Wrong update file only warned | Exit 1. The Fox check too, and it no longer writes the wrong numbers |
| File check missed renamed generated C++ | Found by its banner at the start of any line, also in history |
| File check missed a renamed memory image | Found by `S4IM`. Melee stats under another name are also found |

`tests/test_tools.py` and `tests/test_privacy_guard.py` (23 tests) cover these. We do not have your
`check_baseline.py`, so please run it again.

## State of the first half

| Task | State |
|---|---|
| 1, 2, 4 | Done |
| 3. Menus | Design v9 ready. The three private Cemu comparisons are not made, and it is not in the game |
| 5. Code to C++ | Decodes and matches Dolphin. **Not compiled** |
| 6. Boot | 767 of 841 system functions and variables. **Not started once.** 74 are missing: [TASK-6.md](TASK-6.md) |

On a PC with the game, one command does the full build and the two runs, and writes a report without game data:

```
tools\build_game.bat --game "D:\path\to\game.wua"
```

It has only run on made-up games, on Linux. The first real run will probably stop at a missing function and name it.

## File ownership

Your proposed paths match the code. Two additions:

- **Seimy** also keeps `runtime/driver/`, `runtime/sound/`, `CMakeLists.txt`, `tests/driver/` and `tools/`.
- **Hero** starts in `tests/rollback/`, then takes `runtime/state/` and `runtime/sched/` as you proposed.

If the driver needs to change, ask, and Seimy's side changes it. For audio output, use `sound::sink` in
`runtime/sound/output.h`: 144 stereo pairs at 48 kHz every 3 ms. For real controllers, fill `driver::Pads`.

## Please look at this

- **The sound mix runs again when frames are played again**, because the game's own effects read it. As section 6 of
  the plan says, only the output is skipped. It adds to the 12 ms, and we have not measured it with real music.
- The timing you measured is for the made-up game. The 12 ms goal needs the real one.
- The unpublished `2c71167` is not part of this. We changed one line of `tests/windows/CMakeLists.txt`, the list of source
  files, so a small conflict there is possible.
- **Known fault:** see `os::native()` at the end of [TASK-6.md](TASK-6.md). It can make two online players' memory differ
  if they first use sound or background downloads in a different order. It does not affect one program compared with itself.

## What was tested, and where

- Linux, everything together: all six system tests, the driver and one command from a made-up `.wua`.
- Windows build, in Wine: everything compiles, and the made-up game gives the same log as on Linux. The full three-platform
  run passed before the account, network and Miiverse functions were added. It has not been repeated since.
- **Not tested on a real Windows PC:** everything after `f87d483`. Please run `tests\windows\run.bat rollback` and `os`.
