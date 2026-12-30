"""Offline check of an extracted US title parent. Print aggregate counts only.

python -B tests/release/mount_provenance.py "<US title parent>"
Requires clang++ with C++20. Builds only a small temporary filesystem test.
Does not start a title, check purchases or change any mounted files.
"""
# SPDX-License-Identifier: GPL-3.0-or-later
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
from xml.etree.ElementTree import ParseError

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[1] / "tools"))
import dlc_inventory as inv


def run(command, cwd):
    flags = getattr(subprocess, "CREATE_NO_WINDOW", 0) | getattr(subprocess, "IDLE_PRIORITY_CLASS", 0)
    return subprocess.run(command, cwd=cwd, stdin=subprocess.DEVNULL, capture_output=True,
                          env=dict(os.environ, TEMP=str(cwd), TMP=str(cwd), TMPDIR=str(cwd)),
                          creationflags=flags, timeout=120)


def build(cwd):
    compiler = shutil.which("clang++")
    if not compiler and os.name == "nt":
        llvm = Path(os.environ.get("ProgramFiles", "C:/Program Files")) / "LLVM/bin/clang++.exe"
        if llvm.is_file():
            compiler = llvm
    if not compiler:
        raise RuntimeError("clang++ required")
    exe = cwd / ("mount-check.exe" if os.name == "nt" else "mount-check")
    result = run([compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror",
                  HERE / "mount_provenance.cpp", "-o", exe], cwd)
    if result.returncode:
        raise RuntimeError("mount probe build failed")
    return exe


def mounted(exe, game, base, update):
    probe = run([exe, game, base, update], exe.parent)
    inv.require(probe.returncode == 0, "mount or source mismatch")
    lower, upper, samples = map(int, probe.stdout.split())
    inv.require(lower >= 3 and upper >= 4 and samples == 7, "coverage incomplete")
    return dict(base_files=lower, update_files=upper, sampled_files=samples,
                sampled_reads=2*samples, add_on_files_mounted=0)


def inspect(exe, game):
    game = game.absolute()
    inv.require(inv.base._plain(game, True) and game.resolve(strict=True) == game,
                "invalid title parent")
    base = inv.title(game, "base", 16)
    update = inv.title(game, "update", 304)
    # Check the real merged paths for aliases and unintended extra layers
    # before opening the update index. Neither probe nor partial mode is used.
    counts = mounted(exe, game, base, update)
    layout = inv.base.inspect(game)
    inv.require(layout["route"] == "layout_candidate", "incomplete layout")
    # Keep the marker inventory separate from the mounted namespace.
    inventory = inv.inventory(game, base)
    return dict(base_version=16, update_version=inventory["update"],
                add_on_version=inventory["dlc"], **counts,
                **{key:inventory[key] for key in ("markers", "shop_referenced_markers",
                   "fighter_rows", "stage_rows", "shared_fighter_stage_markers",
                   "distinct_fighter_stage_markers")})


def main(args):
    result = dict(passed=False, gameplay_accepted=False, entitlement_checked=False,
                  scope="Extracted layer paths, sampled file reads and separate marker inventory")
    if len(args) != 1:
        result["error"] = "expected one US title parent"
    else:
        try:
            with tempfile.TemporaryDirectory(prefix="s4-layer-test-") as folder:
                result.update(inspect(build(Path(folder)), Path(args[0])))
            result["passed"] = True
        except (RuntimeError, subprocess.SubprocessError):
            result["error"] = "could not build or run the filesystem test"
        except (OSError, ValueError, LookupError, ParseError, struct.error, OverflowError):
            result["error"] = "extracted layers or catalog could not be verified"
    print(json.dumps(result, sort_keys=True))
    return 0 if result["passed"] else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
