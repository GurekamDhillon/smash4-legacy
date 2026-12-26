# Smash 4 Legacy

Smash 4 (Wii U) made to feel like Melee, as a native PC game with rollback online. Working name.

**This source repository is public. Keep game files and anything made from them local.**
Use `private/` for dumps, generated code, extracted assets and stats. Never attach them to issues or pull requests.
Before pushing, run `python tests/test_no_game_files.py` in a full clone and review the staged changes.

The [optional Windows CPU preview](tools/native-preview/README.md) can sample a scripted match in a local build. It does not provide continuous video. Two samples after pausing had no image. The fix passes a synthetic test and has not been run on the game yet.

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
- [Handoff for Hero](docs/HANDOFF-HERO.md)
- [Setup and review handoff](docs/TASK-4.md)
- [Earlier progress report](docs/PROGRESS-2026-12-24.md)

## Set up a Windows PC

Run `tools\setup_windows.bat -CheckOnly` in a terminal for a read-only tool and file check. It accepts portable tools on PATH. Use `-CheckReferences` to include local reference checkouts. Then run `tests\windows\run.bat` to verify compilation, linking and execution on Windows x64.

Double-clicking `tools/setup_windows.bat` starts the full installer. It uses WinGet for missing packages and downloads reference sources. Review the prompts in `tools/cleanup_windows.bat` carefully. They include deletion of local reference and generated folders.

## Status

| Task | Status |
|---|---|
| 1. Check the dump | Done |
| 2. Melee numbers | Done |
| 3. Menus | Design v9 ready. Waiting for Hero, not in the game yet |
| 4. Project setup | [File checks, local reference checks and Windows x64 compiler test passed](docs/TASK-4.md) |
| 5. Code to C++ | Matches Dolphin, and all of the game's code decodes. Compiling it is left: [docs/TASK-5.md](docs/TASK-5.md) |
| 6. Boot | Scheduler, save states, files, controllers, sound, the offline account and network, and 767 of the 841 system functions and variables work in test programs. Not the real game yet: [docs/TASK-6.md](docs/TASK-6.md) |
| 7 to 12 | Not started |

License: GPL-3.0-or-later. See [CREDITS.md](CREDITS.md).
