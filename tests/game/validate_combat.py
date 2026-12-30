"""Repeatable offline checks. Supply the optional private inputs together.
No roster files, title or network needed for the default run.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
from contextlib import contextmanager
import hashlib
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
FLAGS = ("-std=c++20", "-Wall", "-Wextra", "-Werror", "-O2", "-ffp-contract=off", "-I", "runtime/ppc")
SUFFIX = ".exe" if os.name == "nt" else ""


def sources(name):
    if name == "peer_controls":
        return ["tests/host/peer_controls.cpp", "net/input_transport.cpp"]
    return ["tests/game/" + name + ".cpp"]


def build_ninja(directory, compiler, ninja, targets, run):
    # All names below are internal constants. Neither private paths nor
    # user-supplied data belong in Ninja's persistent build graph.
    base = directory.relative_to(ROOT).as_posix()
    cxx = subprocess.list2cmdline([compiler]) if os.name == "nt" else shlex.quote(compiler)
    fingerprint = hashlib.sha256()
    with open(compiler, "rb") as source:
        for chunk in iter(lambda: source.read(1024 * 1024), b""):
            fingerprint.update(chunk)
    for key in ("PATH", "INCLUDE", "LIB", "CPATH", "CPLUS_INCLUDE_PATH", "SDKROOT", "LIBRARY_PATH"):
        fingerprint.update(repr((key, os.environ.get(key))).encode("utf8", "surrogatepass"))
    # The depfile name participates in Ninja's command signature. Rebuild
    # after an in-place compiler replacement even if its timestamp is older.
    depfile = "$out." + fingerprint.hexdigest() + ".d"
    lines = ["builddir = " + base, "cxx = " + cxx.replace("$", "$$"),
             "rule compile", "  command = $cxx " + " ".join(FLAGS) +
             " -MD -MF " + depfile + " -MT $out -c $in -o $out",
             "  depfile = " + depfile, "  deps = gcc",
             "rule link", "  command = $cxx $in -o $out"]
    for name in targets:
        objects = []
        for index, src in enumerate(sources(name)):
            obj = f"{base}/{name}-{index}.o"
            lines.append(f"build {obj}: compile {src}")
            objects.append(obj)
        lines.append(f"build {base}/{name}{SUFFIX}: link " + " ".join(objects))
    manifest = directory / "build.ninja"
    manifest.write_text("\n".join(lines) + "\n", encoding="utf8")
    run(ninja, "-j1", "-f", manifest, *(f"{base}/{name}{SUFFIX}" for name in targets),
        timeout=120 * len(targets))


@contextmanager
def binaries(build, incremental, targets, run):
    compiler = incremental and shutil.which("clang++")
    ninja = incremental and shutil.which("ninja")
    if compiler and ninja:
        directory = build / "combat-ninja"
        if directory.resolve() != directory:
            raise ValueError("Expected a local build/combat-ninja directory")
        directory.mkdir(exist_ok=True)
        lock = directory / "in-use"
        try:
            lock.mkdir()
        except FileExistsError:
            pass  # Another suite still owns these binaries.
        else:
            try:
                if any(path.is_symlink() or path.resolve() != path for path in directory.iterdir()):
                    raise ValueError("Unexpected link inside build/combat-ninja")
                build_ninja(directory, compiler, ninja, targets, run)
                yield directory, True
            finally:
                lock.rmdir()
            return
    with tempfile.TemporaryDirectory(dir=build, prefix="combat-") as directory:
        yield Path(directory), False


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--incremental", action="store_true", help="reuse Ninja builds, always rerun every test")
    parser.add_argument("--sources", nargs=3, metavar=("ROSTER", "MOVES", "STATS"), type=Path)
    parser.add_argument("--drift-disc", type=Path, help="compare air drift using the local Melee disc and --sources")
    args = parser.parse_args()
    if args.drift_disc:
        args.drift_disc = args.drift_disc.resolve()
        if not args.sources or not args.drift_disc.is_file():
            parser.error("Expected --sources and an existing local disc for air drift")
    if args.sources:
        args.sources = [p.resolve() for p in args.sources]
        if not all(p.is_relative_to(ROOT / "private") and p.is_file() for p in args.sources):
            parser.error("Expected three local source reports under private/")
    targets = ["runtime_adapter", "hitstun", "fall", "jump_squat", "ground_motion", "defense_cases", "damage_gate",
               "peer_controls", "launch_decay", "air_launch_replay", "throw_launch", "attack_modifiers", "hit_replay",
               "air_drift", "air_jump",
               "shffl", "dash_dance", "training_feedback", "shield", "platform_drop",
               "tech_contact", "power_shield", "defense_replay", "ground_evade", "ledge", "amsah", "support"]
    if args.sources:
        targets.extend(["roster_pairs", "roster_motion"])
    build = ROOT / "build"
    build.mkdir(exist_ok=True)
    def run(*cmd, timeout=120):
        result = subprocess.run(cmd, cwd=ROOT, timeout=timeout, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, text=True,
                                creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0) |
                                getattr(subprocess, "BELOW_NORMAL_PRIORITY_CLASS", 0))
        print(result.stdout, end="", flush=True)
        result.check_returncode()

    with binaries(build, args.incremental, targets, run) as (directory, built):
        for name in targets:
            binary = directory / (name + SUFFIX)
            if not built:
                run("clang++", *FLAGS, *sources(name), "-o", binary)
            if name == "roster_pairs":
                run(sys.executable, "-B", "tests/game/roster_landings.py", "--pairs",
                    binary, *args.sources[:2])
            elif name in ("fall", "jump_squat", "ground_motion", "shffl") and args.sources:
                # Keep the deliberately different fixture in the matrix too.
                run(binary)
                with tempfile.TemporaryDirectory(dir=ROOT / "private", prefix=name + "-") as tmp:
                    params = Path(tmp) / "params.txt"
                    run(sys.executable, "-B", "game/prepare.py", args.sources[2], params)
                    run(binary, params)
            elif name == "roster_motion":
                run(sys.executable, "-B", "tests/game/roster_motion.py", binary, args.sources[2])
            elif name == "air_drift" and args.drift_disc:
                run(binary)
                run(sys.executable, "-B", "tests/game/air_drift.py", binary, args.sources[2], args.drift_disc)
            else:
                run(binary)


if __name__ == "__main__":
    main()
