# tests

No game file is needed for any of these.

| Test | What it proves |
|---|---|
| `python tests/test_no_game_files.py` | git ignores `private/` and tracks no game file. Run before every push |
| `tests/oracle/run.sh <dolphin source> 3000` | Every instruction gives the same bits as Dolphin's interpreter |
| `tests/program/run.sh` | A whole PowerPC program gives the same output through our recompiler and in qemu |

The last two need Linux, or WSL on Windows, with clang, python3, libfmt-dev, gcc-powerpc-linux-gnu and qemu-user.
Dolphin commit used: `232654f2b72d27f84bd72951233a5c822f126ee2`.
