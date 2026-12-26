# Task 4 | Setup and review handoff

**Public source, local data.** The repository owner approved publishing source changes.
The old private-repository requirement is retired. All game files, generated code,
extracted data, screenshots and private reference material stay off GitHub.

## Review split

| Area | Seimy and Codex | Hero |
|---|---|---|
| Repository | Audit tracked content and ignore rules | Check the provenance of public assets and font licenses |
| Menu files | Check exclusions against the layer manifest | Record a v9 design verdict for each of the three screens |
| Verification | Maintain the Windows check and regression tests | Reproduce the checks independently and report the first failure |

This split covers the current review. It does not measure overall project completion.
No review decision or real-game result is implied by these tests.

## Before pushing

Use a full clone and run these from its root. No game data is required.

```text
git status --short
git check-ignore -v private/example.bin private/generated/sample.cpp stats.json
git diff --cached --check
python tests/test_no_game_files.py
python tests/test_privacy_guard.py -v
```

Check that all three probes are ignored, the file audit exits successfully and the
regression suite passes. Review each changed file before publishing. The audit checks
the current branch and index, including versions since deleted. It cannot determine
the origin of arbitrary artwork or find every derivative file. Do not post a failed
audit log containing private paths or data.

## Windows

Run `tools\setup_windows.bat -CheckOnly` from a terminal. It checks Git, Python 3.12,
CMake, Ninja, Clang 23 and Visual Studio 2022 C++ Build Tools. It also runs the
file audit. It does not install packages, clone references or create `private/`.
Portable tools must be on the calling shell's PATH. Use
`tools\setup_windows.bat -CheckReferences` for the same checks plus local
reference verification. This option never installs or downloads anything.
It checks the Git origin, current commit, presence and tracking of two files
per reference, and exclusion from the parent repository.

| Exit | Meaning |
|---|---|
| 0 | The tool checks and file audit passed |
| 1 | A required tool is missing or setup encountered an error |
| 2 | The audit failed or could not run, including when Git or Python is missing |
| 3 | A local reference is missing or failed verification |

Next run `tests\windows\run.bat` from the same shell. It selects Visual Studio
2022 for x64, configures a small CMake project with Ninja, compiles C++20 using
Clang 23 and runs a program that calls the Windows SDK. Its build output is
under `build/windows-smoke/`. Full setup can populate missing reference
directories. The check-only commands leave them alone.

## Evidence at handoff

- The baseline at `d0bed67` contained 11 commits, 216 paths and 277 unique blobs.
  The file checks found no known indicators. Counts change as work lands.
- The v9 manifest listed 55 public layers and six excluded ones. The tracked
  paths matched these declarations. This is a path check only.
- All six tools were detected on Windows x64. The standalone test compiled,
  linked and ran using Clang 23.1.7, CMake 4.5.2, Ninja 1.13.2, Visual Studio
  2022 Build Tools 17.14 and Windows SDK 10.0.26100.0. The probe does not compile
  the game.
- Local sparse checkouts of Melee Unlocked (`ec3fecd`) and doldecomp/melee
  (`80d9ed0`) passed the reference check and Git connectivity checks. Only
  selected tools, documentation and networking sources were checked out.
  These revisions describe the setup test. Existing source credits still refer
  to the revisions originally used by the project.
- [Task 5](TASK-5.md) and [Task 6](TASK-6.md) have separate acceptance tests.
  Synthetic scheduler results do not close Task 7.
