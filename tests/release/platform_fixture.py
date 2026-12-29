"""Collect or compare isolated, repeatable headless traces. Never write a release manifest."""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
import hashlib
import json
from pathlib import Path
import platform
import re
import subprocess
import sysconfig
import tempfile

import audit
from audit import replay

FRAMES = 300
CASES = ("neutral", "exchange")


def host():
    if sysconfig.get_platform() == "win-amd64":
        return "windows-x64"
    key = (platform.system(), platform.machine().lower())
    return {("Windows", "amd64"): "windows-x64", ("Linux", "x86_64"): "linux-x64",
            ("Darwin", "arm64"): "mac-arm64"}.get(key)


def collect(binary, out, revision):
    target = host()
    if not target:
        raise ValueError("unsupported fixture host")
    image = replay.FIXTURE / "gen/image.bin"
    folder = out / "traces" / target
    folder.mkdir(parents=True, exist_ok=False)
    with tempfile.TemporaryDirectory() as tmp:
        script = Path(tmp) / "pads.txt"
        for case in CASES:
            script.write_text(replay.fixture_script(FRAMES if case == "exchange" else 0),
                              encoding="ascii", newline="\n")
            for attempt in range(2):
                path = folder / f"{case}-{attempt}.txt"
                subprocess.run([binary, "--image", image, "--script", script, "--log", path,
                                "--frames", str(FRAMES)], stdin=subprocess.DEVNULL, check=True,
                               timeout=90, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0)
                               | getattr(subprocess, "BELOW_NORMAL_PRIORITY_CLASS", 0))
                meta, _ = replay.read_trace(path, 0, FRAMES, 0)
                if meta["revision"] != revision or meta["platform"] != audit.LABELS[target]:
                    raise ValueError("wrong fixture revision or platform")


def compare(out, revision):
    if not re.fullmatch("[0-9a-f]{40}", revision):
        raise ValueError("expected full source revision")
    table = {}
    audit.check_file(out / "traces", "traces", folder=True)
    for folder in sorted((out / "traces").iterdir()):
        target = folder.name
        if target not in ("windows-x64", "linux-x64", "mac-arm64"):
            raise ValueError("unexpected platform")
        audit.check_file(folder, target, folder=True)
        runs = {}
        first = None
        for case in CASES:
            path = folder / f"{case}-0.txt"
            audit.check_file(path, target)
            meta, rows = replay.read_trace(path, 0, FRAMES, 0)
            if first is None:
                first = (meta, rows)
            elif (first[0]["script"] == meta["script"] or first[1] == rows or
                  first[0]["build"] != meta["build"]):
                raise ValueError("expected distinct fixture inputs and outputs from one build")
            runs[case] = {"frames": FRAMES}
        audit.check_build(target, first[0]["build"])
        table[target] = {"scope": "synthetic", "status": "passed", "build": first[0]["build"],
                         "runs": runs}
    if not table:
        raise ValueError("no traces")
    evidence = hashlib.sha256()
    frames = audit.traces(out, table, {"regressions": CASES}, revision, evidence)
    return dict(scope="synthetic", platforms=sorted(table), paired_frames=frames,
                reference_comparisons=(len(table)-1)*FRAMES*len(CASES),
                revision=revision, digest=evidence.hexdigest(), release_authorized=False)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--out", type=Path, required=True)
    cli.add_argument("--revision", required=True)
    cli.add_argument("--collect", type=Path, help="Synthetic headless binary. Omit to compare only.")
    args = cli.parse_args()
    if args.collect:
        collect(args.collect.resolve(strict=True), args.out, args.revision)
    print(json.dumps(compare(args.out, args.revision), sort_keys=True))
