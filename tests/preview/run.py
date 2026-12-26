"""Check the CPU preview's mesh path with a synthetic triangle and cameras in many directions. No game is needed.

    python3 tests/preview/run.py

Needs Clang and Git. Tried on Linux x86-64 only.
SPDX-License-Identifier: GPL-3.0-or-later
"""
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/native-preview"))
import build_preview

with tempfile.TemporaryDirectory() as folder:
    folder = Path(folder)
    build_preview.stage(ROOT, folder)
    runtime = ROOT / "runtime"
    engine = [runtime / "gfx/surface.cpp", runtime / "sched/fiber_switch.S"]
    for part in ("state", "ppc", "platform", "sched"):
        engine += sorted((runtime / part).glob("*.cpp"))
    subprocess.run(["clang++", "-std=c++20", "-O2", "-ffp-contract=off", "-fno-strict-aliasing", "-w",
                    "-I", folder, "-I", ROOT, "-I", runtime / "gfx", "-I", runtime / "ppc",
                    ROOT / "tests/preview/camera.cpp", *engine, "-o", folder / "camera"], check=True)
    sys.exit(subprocess.run([folder / "camera"], cwd=folder, stdout=subprocess.PIPE, text=True).returncode)
