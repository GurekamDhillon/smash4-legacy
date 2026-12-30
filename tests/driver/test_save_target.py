"""Exercise the headless save destination guards without any game data.

python -B tests/driver/test_save_target.py path/to/headless
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("headless", type=Path)
    program = parser.parse_args().headless.resolve(strict=True)
    with tempfile.TemporaryDirectory() as folder:
        root = Path(folder)
        (root / "input.txt").write_text("s4 input script 1\n0 1 gamepad none 0 0 0 0 0 0\n", encoding="ascii")
        (root / "existing").mkdir()
        marker = root / "existing" / "smash4-legacy-saves.txt"
        marker.write_bytes(b"unchanged")
        (root / "empty").mkdir()
        base = [program, "--image", "absent", "--script", "input.txt", "--frames", "1", "--log", "frames.txt"]
        new = "--new-test-saves"
        cases = [
            ([new, "unused"], "requires a complete game"),
            (["--game", "absent", "--probe-update-only", new, "unused"], "requires a complete game"),
            (["--game", "absent", new, "empty"], "requires a new directory"),
            (["--game", "absent", new, "existing"], "requires a new directory"),
            (["--game", "absent", new, "unused", "--saves", "existing"], "wrong argument"),
            (["--game", "absent", "--saves", "existing", new, "unused"], "wrong argument"),
            (["--game", "absent", new, "unused", new, "existing"], "wrong argument"),
        ]
        for args, reason in cases:
            run = subprocess.run(base + args, cwd=root, capture_output=True, timeout=15,
                                 creationflags=subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0)
            if run.returncode != 2 or reason.encode() not in run.stderr:
                raise RuntimeError(f"expected {reason} for {args}, got {run.stderr!r}")
            if (root / "unused").exists() or (root / "frames.txt").exists() or any((root / "empty").iterdir()):
                raise RuntimeError("rejected invocation created output")
            if list(marker.parent.iterdir()) != [marker] or marker.read_bytes() != b"unchanged":
                raise RuntimeError("existing save directory changed")
        print(f"PASS {len(cases)} save destination checks")


if __name__ == "__main__":
    main()
