# Smash 4 Legacy

Smash 4 (Wii U) made to feel like Melee, as a native PC game with rollback online. Working name.

**Private project. Never upload game files, or anything made from them.** Players supply their own dumps.

| Folder | What it holds |
|---|---|
| `recomp/` | The recompiler (Python), writes C++ |
| `runtime/` | Our Wii U system layer: scheduler, graphics, sound, input |
| `third_party/` | zstd, to read the `.wua` |
| `net/` | Rollback code from Melee Unlocked |
| `game/` | Our hand-written gameplay code |
| `mod/` | Menus, skins and stages: our own work only |
| `tools/`, `tests/`, `docs/` | Tools, checks and documents |
| `private/` | Dumps, generated code and stats. **Ignored by git** |

- The plan: [docs/PLAN.md](docs/PLAN.md)
- What is done: [docs/PROGRESS-2026-12-24.md](docs/PROGRESS-2026-12-24.md)

## Set up a Windows PC

Double-click `tools/setup_windows.bat`. It installs only what is missing, writes down what it installed, and downloads the reference source code.

When the project is finished, `tools/cleanup_windows.bat` removes what setup added, and nothing else.

## Status

| Task | Status |
|---|---|
| 1. Check the dump | Done |
| 2. Melee numbers | Done |
| 3. Menus | Design v9 ready. Waiting for Hero, not in the game yet |
| 4. Project setup | Repository done. PC tools pending |
| 5. Code to C++ | Matches Dolphin, and all of the game's code decodes. Compiling it is left: [docs/TASK-5.md](docs/TASK-5.md) |
| 6. Boot | Scheduler, save states, files, controllers and 387 system functions work in test programs. Not the real game yet: [docs/TASK-6.md](docs/TASK-6.md) |
| 7 to 12 | Not started |

License: GPL-3.0-or-later. See [CREDITS.md](CREDITS.md).
