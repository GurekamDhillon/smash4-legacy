"""Exercise the table reader without including any disc data.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import json
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "game"))
import prepare


def rejection(call):
    try:
        call()
    except ValueError:
        return
    raise RuntimeError("expected validation error")


def main(binary):
    rejection(lambda: json.loads('{"a": 1, "a": 2}', object_pairs_hook=prepare.unique))
    for value in (True, -1, float("inf"), float("nan"), "0", None):
        rejection(lambda: prepare.bits(value))
    data = {"rules": prepare.EXPECTED.copy(), "fighters": {}}
    for i, name in enumerate(prepare.FILES):
        stats = {key: (float(i + n + 1) if "landing" in key else (i + n + 1) / 11)
                 for n, key in enumerate(prepare.FLOATS)}
        stats.update(max_jumps=2 + i % 4, jump_startup_time=i % 6 + 1)
        # Distinct launch velocities in physical order for the opt-in height conversion.
        stats.update(gravity=(i + 3) / 128, jump_v_initial_velocity=2 + i / 16,
                     hop_v_initial_velocity=1 + i / 32)
        data["fighters"][name] = stats
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp) / "synthetic.txt"
        path.write_text("\n".join(prepare.encode(data)) + "\n", encoding="ascii")
        subprocess.run([binary, path], check=True, timeout=60)
    for key in prepare.RULES:
        data["rules"][key] += 1
        rejection(lambda: list(prepare.encode(data)))
        data["rules"][key] = prepare.EXPECTED[key]
    data["fighters"].popitem()
    rejection(lambda: list(prepare.encode(data)))


if __name__ == "__main__":
    main(sys.argv[1])
