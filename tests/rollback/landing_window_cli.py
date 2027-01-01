"""Reject invalid landing runner arguments before the game can be opened.

    python -B tests/rollback/landing_window_cli.py LANDING_WINDOW_MATCH
"""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
from pathlib import Path
import subprocess
import tempfile


def invalid():
    good = ["missing-image", "missing-pads", "missing-game", "stock",
            "1234567890ABCDEF", "11", "23", "5", "4", "n:25:17"]
    yield []
    yield good[:-1]
    for extra in ("n:30:22", "f:5:9", "hi:9:4", "lw:88:10", "foo:9:10", "b:22:13:21"):
        yield [*good, extra]
    for index, token in ((3, "both"), (4, "0"), (4, "junk"), (5, "58"), (6, "-1"),
                         (7, "0"), (8, "10"), (9, "n:0:0"), (9, "n:25:")):
        yield [*good[:index], token, *good[index + 1:]]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("runner", type=Path)
    runner = parser.parse_args().runner.resolve(strict=True)
    with tempfile.TemporaryDirectory() as folder:
        for count, args in enumerate(invalid(), 1):
            p = subprocess.run([runner, *args], cwd=folder, timeout=20,
                               stdin=subprocess.DEVNULL, capture_output=True)
            if p.returncode != 2 or p.stdout or p.stderr or any(Path(folder).iterdir()):
                raise SystemExit(f"case {count} failed before launch check, exit {p.returncode}")
    print(f"PASS {count} argument checks before game startup")


if __name__ == "__main__":
    main()
