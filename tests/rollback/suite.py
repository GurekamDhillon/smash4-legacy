"""Rebuild and verify the synthetic combination. No real game files are required.

Usage: python tests/rollback/suite.py --name check-01
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import sys

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
BUILD = ROOT / "build/driver-fixture"
BINS = BUILD / "out"
IMAGE = BUILD / "gen/image.bin"
EXT = ".exe" if sys.platform == "win32" else ""


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--name", required=True, help="fresh subdirectory of build/")
    args = ap.parse_args()
    if not re.fullmatch(r"[a-zA-Z0-9][a-zA-Z0-9_.-]{0,63}", args.name):
        ap.error("use a plain run name")
    dest = ROOT / "build" / args.name
    dest.mkdir(parents=True, exist_ok=False)
    env = dict(os.environ)
    env.setdefault("CMAKE_BUILD_PARALLEL_LEVEL", "2")
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    checks = []

    def run(label, *cmd, timeout=900):
        print(f"Running {label}", flush=True)
        result = subprocess.run(cmd, cwd=ROOT, env=env, capture_output=True, timeout=timeout)
        (dest / (label + ".txt")).write_bytes(result.stdout)
        (dest / (label + ".log")).write_bytes(result.stderr)
        if result.returncode:
            raise RuntimeError(f"{label} failed ({result.returncode}), see build/{args.name}/{label}.log and .txt")
        checks.append(label)
        return result.stdout

    py = sys.executable
    def git(*args):
        return subprocess.check_output(["git", *args], cwd=ROOT, text=True).strip()

    revision = git("rev-parse", "HEAD")
    if git("status", "--porcelain", "--untracked-files=normal"):
        raise RuntimeError("commit or isolate source changes to label this evidence accurately")
    run("file-audit", py, "tests/test_no_game_files.py")
    run("privacy", py, "tests/test_privacy_guard.py", "-v")
    run("tools", py, "tests/test_tools.py", "-v")
    if (ROOT / "tests/test_build_proof.py").exists():
        run("build-proof", py, "tests/test_build_proof.py", "-v")
    run("fixture", py, "tests/driver/fixture.py", timeout=3600)
    run("label", "cmake", "-S", ".", "-B", BINS, "-DS4_REVISION=" + revision)
    run("rebuild", "cmake", "--build", BINS, timeout=3600)
    run("negative-controls", py, HERE / "test_verify.py", "-v")
    run("history", BINS / ("checkpoint_contract" + EXT), IMAGE)
    clean, discarded = [run("native-" + mode, BINS / ("native_order" + EXT), IMAGE, mode)
                        for mode in ("clean", "discard")]
    if clean != discarded or len(clean.splitlines()) != 24:
        raise RuntimeError("discarded call changed subsequent frame hashes")
    run("wire", BINS / ("input_contract" + EXT))
    run("host", BINS / ("host_contract" + EXT), IMAGE)
    run("training", BINS / ("training_contract" + EXT), IMAGE)
    run("presentation", BINS / ("presentation_contract" + EXT), IMAGE)
    run("devices", BINS / ("device_contract" + EXT))
    run("parameters", py, HERE / "parameter_test.py", BINS / ("parameter_contract" + EXT))
    run("response", BINS / ("response_contract" + EXT), IMAGE)
    run("motion-python", py, "tests/game/test_motion.py", "-v")
    run("motion-driver", py, "tests/game/motion.py", "fixture", BINS / ("motion_contract" + EXT), IMAGE)
    run("release", py, "tests/release/test_audit.py", "-v")
    run("peers", py, HERE / "peers.py", "--frames", "600", "--report", dest / "peers.json", timeout=3600)
    run("rewinds", py, HERE / "verify.py", "--evidence", dest / "trial", timeout=7200)
    run("profile", py, HERE / "profile_replay.py", "--trial", dest / "trial",
        "--report", dest / "profile.json", timeout=7200)
    report = json.loads((dest / "trial/result.json").read_text(encoding="utf-8"))
    paired = json.loads((dest / "peers.json").read_text(encoding="utf-8"))
    if (report["headless"]["revision"] != revision or paired["reference"]["revision"] != revision
            or report["confirmed"] != 10000 or report["differences"] or len(paired["runs"]) != 6
            or git("rev-parse", "HEAD") != revision or git("status", "--porcelain", "--untracked-files=normal")):
        raise RuntimeError("build identity changed or evidence is incomplete")
    summary = {"scope": "synthetic", "revision": revision, "completed": checks,
               "timing": report["load_plus_seven_ms"], "task7_accepted": False, "task10_accepted": False}
    text = json.dumps(summary, indent=2)
    (dest / "summary.json").write_text(text + "\n", encoding="utf-8")
    print(text)


if __name__ == "__main__":
    try:
        main()
    except (OSError, RuntimeError, ValueError, subprocess.SubprocessError) as exc:
        sys.exit(f"Suite incomplete: {exc}")
