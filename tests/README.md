# tests

No game file is needed for any of these.

| Test | What it proves |
|---|---|
| `python tests/test_no_game_files.py` | git ignores `private/` and tracks no game file. Run before every push |
| `tests/oracle/run.sh <dolphin source> 3000` | Every instruction gives the same bits as Dolphin's interpreter |
| `tests/program/run.sh` | A whole PowerPC program gives the same output through our recompiler and in qemu |
| `tests/sched/run.sh [frames]` | The scheduler keeps its rules, runs always go the same way, and rollback changes nothing |

The last three need Linux, or WSL on Windows, with clang, python3, libfmt-dev, gcc-powerpc-linux-gnu and qemu-user.
With g++-aarch64-linux-gnu, g++-mingw-w64-x86-64-posix and wine64, `tests/sched` also checks ARM64 and Windows.
Dolphin commit used: `232654f2b72d27f84bd72951233a5c822f126ee2`.
