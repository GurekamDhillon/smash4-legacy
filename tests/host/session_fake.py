"""Windows synthetic guest only. Requires llvm-readobj on PATH.

cmake --build build/session --target s4_direct_session s4_session_fake headless
python -B tests/host/session_fake.py
"""
# SPDX-License-Identifier: GPL-3.0-or-later
from pathlib import Path
import os
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
BUILD = ROOT / "build/session"
sys.path.insert(0, str(HERE.parent / "session"))
from direct_session import Trial, check, FRAMES, poll_instead


def imports_xinput(exe):
    # XInput is often imported by ordinal. Inspect imported DLLs as well as
    # named symbols, including delay imports. Refuse unreadable import tables.
    text = subprocess.check_output(["llvm-readobj", "--coff-imports", exe], text=True)
    imports = text.partition("Format: COFF-")[2].lower()
    check("kernel32.dll" in imports, "Missing Windows import table")
    return "xinput" in imports


def isolated_peer():
    # Positive control for the inspection. Never launch the hardware binary.
    check(imports_xinput(BUILD / "s4_direct_session.exe"), "Missing native XInput import")
    exe = BUILD / "s4_session_fake.exe"
    check(not imports_xinput(exe) and b"test reader port" in exe.read_bytes(),
          "Refusing to run a peer without a statically isolated test reader")
    return exe


def expected_changes():
    # A disconnect holds neutral through the next commit. A refresh of
    # the same revision observes the same scripted button or disconnect.
    previous, revised, final, release = None, 0, 0, False
    for poll in range(1, 3 * FRAMES - 1):
        release |= poll % 17 == 0
        button = None if release else poll % 2
        if poll % 3 == 0:
            revised += button != previous
        if poll % 3 == 1:
            final += poll > 1 and button != previous
            release = False
        previous = button
    return revised, final


def main():
    check(os.name == "nt", "Requires a Windows fixture build")
    with tempfile.TemporaryDirectory(dir=BUILD) as tmp:
        exe = isolated_peer()
        trial = Trial(BUILD, Path(tmp))
        for profile in ("legacy", "vanilla"):
            cmds = trial.commands(profile)
            for slot, command in enumerate(cmds):
                command[0] = exe
                i = command.index("--script")
                command[i:i+2] = ["--xinput-port", str(1 + 3 * slot)]
            for synthetic in (False, True):
                other = trial.commands(profile)[1]
                other[0] = exe
                if synthetic:
                    poll_instead(other)
                trial.pair([cmds[0], other], 4)
            results = trial.pair(cmds, 0)
            for result in results:
                check(result["status"] == "simulated" and result["playable"] is False and
                      result["input"] == "xinput" and len(result["games"]) == 2,
                      "Incorrect fixture scope")
                for game in result["games"]:
                    check(game["agreement"] and game["commits"] == game["confirmed"] == FRAMES and
                          game["early_polls"] == game["revisions"] > 0 and
                          (game["revised_changes"], game["final_changes"]) == expected_changes(),
                          "Incomplete native phase coverage")
            for a, b in zip(*(result["games"] for result in results)):
                for field in ("transcript", "state_digest", "output_digest"):
                    check(a[field] == b[field], "Peer mismatch on " + field)
            # The fake reader disconnects on every 17th logical poll. Across both
            # games, overlap must preserve identical committed input effects.
            parallel = trial.pair([cmd + ["--overlap-input"] for cmd in cmds], 0)
            for before, after in zip(results, parallel, strict=True):
                check(after["input"] == "xinput" and after["playable"] is False,
                      "Wrong overlap fixture scope")
                for serial, concurrent in zip(before["games"], after["games"], strict=True):
                    check(serial["overlap_input"] is False and concurrent["overlap_input"] is True and
                          concurrent["agreement"] and concurrent["confirmed"] == FRAMES and
                          concurrent["early_polls"] == concurrent["revisions"] == FRAMES-1,
                          "Incomplete overlap phase coverage")
                    for field in ("commits", "revised_changes", "final_changes", "state_digest", "output_digest"):
                        check(serial[field] == concurrent[field], "Overlap changed " + field)
            for left, right in zip(*(r["games"] for r in parallel), strict=True):
                check(left["transcript"] == right["transcript"], "Overlap peers disagree")
            print("PASS", profile, "two fake XInput peers, capture on/off, rematch and provider refusals")


if __name__ == "__main__":
    main()
