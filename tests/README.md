# tests

No game file is needed for any of these.

| Test | What it proves |
|---|---|
| `python tests/test_no_game_files.py` | Checks ignore rules, paths, file signatures and sizes in HEAD history, the index and tracked edits. Run before every push |
| `python tests/test_privacy_guard.py` | Exercises the file checks in temporary repositories using synthetic data |
| `tests\windows\run.bat` | Windows x64 only. Uses CMake and Ninja to compile, link and run a C++20 probe with Clang 23, Visual Studio 2022 and the Windows SDK |
| `tests/oracle/run.sh <dolphin source> 3000` | Every instruction gives the same bits as Dolphin's interpreter |
| `tests/program/run.sh` | A whole PowerPC program gives the same output through our recompiler and in qemu |
| `tests/sched/run.sh [frames]` | The scheduler keeps its rules, runs always go the same way, and rollback changes nothing |

The last three need Linux, or WSL on Windows, with clang, python3, libfmt-dev, gcc-powerpc-linux-gnu and qemu-user.
With g++-aarch64-linux-gnu, g++-mingw-w64-x86-64-posix and wine64, `tests/sched` also checks ARM64 and Windows.
Dolphin commit used: `232654f2b72d27f84bd72951233a5c822f126ee2`.

The file check needs a full clone. It checks the current branch's reachable history, index and tracked edits. It also rejects any tracked layer marked `in_repo: false` in the committed or staged menu manifests, even after a manifest is removed. Exit 1 means a policy finding and 2 means the audit could not finish. Review assets manually too. A clean scan cannot establish provenance or detect every renamed file.
