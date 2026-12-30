"""Offline launcher upgrade rehearsal using two reviewed Git source trees.

Run with a trusted checkout and a local extracted US game parent. The full
game and build products remain outside both installations.
"""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
from hashlib import sha256
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import zipfile

import source_archive as archive


# Last reviewed launcher before the update media checks. Pin the full ZIP
# identity as well as the revision. A shallow checkout needs its history.
BASE = "0d3452e3abd90953c524cca937e2ea17cc1365c2"
BASE_SHA = "77bc5a31ddd63ef6f6155b88d0cefb9fca3568467de7ecfc0421bc685d7bebcc"


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def package(revision):
    # Build exclusively from reviewed Git objects, never from a supplied ZIP.
    raw = archive.build(revision, archive.entries(revision))
    digest = sha256(raw).hexdigest()
    if revision == BASE:
        require(digest == BASE_SHA, "previous archive changed")
    return raw


def install(revision, root, raw):
    with zipfile.ZipFile(io.BytesIO(raw)) as z:
        require(z.comment == revision.encode("ascii") and z.testzip() is None, "archive mismatch")
        for name in z.namelist():
            path = (root.parent / name).resolve()
            require(path.is_relative_to(root) and not path.is_relative_to(root / "private"),
                    "source entry outside install area")
        z.extractall(root.parent)
        return dict(revision=revision, sha256=sha256(raw).hexdigest(), files=len(z.namelist()))


def invoke(root, code, *args, status=0):
    # A separate interpreter for each version prevents old module caches or
    # the caller's PYTHONPATH from masking a missing packaged dependency.
    result = subprocess.run([sys.executable, "-IB", "-c", 'import sys;sys.path.insert(0,".");' + code,
                             *args], cwd=root, stdin=subprocess.DEVNULL,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=90,
                            creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0) |
                            getattr(subprocess, "IDLE_PRIORITY_CLASS", 0))
    require(result.returncode == status, "unexpected launcher exit")
    return result.stdout


def prompts(root, game):
    require(not (root / "private/full").exists(), "native build in rehearsal")
    for mode in ("legacy", "vanilla"):
        for location, reason in ((root.parent / "missing", b"Select an extracted US title"),
                                 (game, b"Build the native startup target")):
            out = invoke(root, 'import runpy;runpy.run_module("launcher.client",run_name="__main__")',
                         "--profile", mode, "--boot-check", str(location), status=1)
            require(reason in out and b"Traceback" not in out and str(game).encode() not in out,
                    "unexpected startup guidance")


def snapshot(storage):
    return {p.relative_to(storage).as_posix(): sha256(p.read_bytes()).hexdigest()
            for p in storage.rglob("*") if p.is_file()}


def rehearse(game):
    require(game.is_dir(), "choose an extracted game parent")
    head = archive.audit.git("rev-parse", "HEAD").decode().strip()
    require(head != BASE, "expected a different candidate")
    with tempfile.TemporaryDirectory(prefix="s4-upgrade-") as temp:
        parent = Path(temp).resolve()
        fresh = parent / "fresh/source"
        candidate = package(head)
        current = install(head, fresh, candidate)
        prompts(fresh, game)
        require(not (fresh / "private/launcher").exists(), "fresh startup created a profile")
        root = parent / "upgrade/source"
        storage = root / "private/launcher"
        previous = install(BASE, root, package(BASE))
        prompts(root, game)
        require(not storage.exists(), "failed startup created a profile")
        invoke(root, """from launcher.client import Profile
assert Profile().mode == "legacy"
for i, mode in enumerate(("legacy", "vanilla")):
    p = Profile(mode)
    assert p.settings() == {}
    p.configure("test-" + mode, 51420 + i)
    (p.directory / "saves/save.dat").write_bytes(mode.encode())
    (p.report("fixture") / "sample.txt").write_text(mode)
""")
        before = snapshot(storage)
        require(len(before) == 6, "expected two distinct profiles")
        install(head, root, candidate)
        prompts(root, game)
        require(snapshot(storage) == before, "upgrade or failed boot changed saved data")
        invoke(root, """from launcher.client import Profile
assert Profile().mode == "legacy"
for i, mode in enumerate(("legacy", "vanilla")):
    p = Profile(mode)
    assert p.settings() == dict(game="test-" + mode, port=51420 + i)
    assert (p.directory / "saves/save.dat").read_bytes() == mode.encode()
Profile("vanilla").configure("changed", 51422)
assert Profile("vanilla").settings() == dict(game="changed", port=51422)
assert Profile().settings() == dict(game="test-legacy", port=51420)
""")
        after = snapshot(storage)
        require(before.keys() == after.keys() and
                {k for k in before if before[k] != after[k]} == {"vanilla/settings.json"},
                "unexpected changes across profiles")
        return dict(previous=previous, candidate=current, profiles=2, prompts=12,
                    preserved=len(before), native_started=False, gameplay_accepted=False)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", type=Path)
    args = parser.parse_args()
    print(json.dumps(rehearse(args.game.resolve())))
