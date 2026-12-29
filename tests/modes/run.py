"""Build the isolated stage worker and compare fresh processes using synthetic data."""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--summary", "--emit", type=Path, help="Write portable draw results for comparison")
    parser.add_argument("--compare", type=Path, help="Compare with an independent run from the same revision")
    args = parser.parse_args()
    revision = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip()
    print(f"Testing working tree based on {revision}")
    results = {}
    with tempfile.TemporaryDirectory() as folder:
        exe = Path(folder) / ("stage_restore.exe" if os.name == "nt" else "stage_restore")
        subprocess.run(["clang++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-I",
                        ROOT / "runtime/ppc", HERE / "stage_restore.cpp", "-o", exe], check=True)
        for action in ("write", "read"):
            subprocess.run([exe, action, Path(folder) / "replays"], check=True, timeout=30)
        print("PASS 300 two-seat replay frames across restart, retry, conflicts and damage")
        for seed in (0, 71, 4294967295):
            def worker(action, checkpoint=b""):
                return subprocess.check_output([exe, action, str(seed)], input=checkpoint, timeout=15)

            expected = worker("straight").splitlines()
            if len(expected) != 64:
                raise RuntimeError("missing draws")
            results[str(seed)] = [row.decode("ascii").split() for row in expected]
            for action, checkpoint in (("reverse", b""), ("resume", worker("save"))):
                actual = worker(action, checkpoint).splitlines()
                for i, (a, b) in enumerate(zip(expected, actual, strict=True)):
                    if a != b:
                        raise RuntimeError(f"{action} seed={seed} draw={i} expected={a} actual={b}")
            print(f"PASS seed={seed} 64 draws, reversed and restarted")
    report = {"revision": revision, "seeds": results}
    if args.compare:
        if args.summary and args.compare.resolve() == args.summary.resolve():
            parser.error("use a separate output path")
        expected = json.loads(args.compare.read_text(encoding="utf-8"))
        if expected != report:
            if expected.get("revision") != revision:
                raise RuntimeError("different source revision")
            for seed, draws in results.items():
                other = expected.get("seeds", {}).get(seed, [])
                for i, draw in enumerate(draws):
                    if i >= len(other) or draw != other[i]:
                        raise RuntimeError(f"comparison differs at seed={seed} draw={i}")
            raise RuntimeError("unexpected comparison entries")
        print("PASS comparison at matching revision")
    if args.summary:
        args.summary.write_bytes((json.dumps(report, sort_keys=True) + "\n").encode("utf-8"))


if __name__ == "__main__":
    main()
