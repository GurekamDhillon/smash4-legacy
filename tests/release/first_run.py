"""Exercise installed profile actions with an isolated Python stand-in, never a game executable."""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
import json
from pathlib import Path
import sys
import tempfile

from profile_upgrade import archive, install, invoke, package, prompts, require, snapshot


# This subprocess checks what the packaged launcher really sends. Its input
# paths are compared, never used as source code, and the game is not opened.
HOST = r"""
import sys
from pathlib import Path

root, target, game = map(Path, sys.argv[1:4])
mode, outcome = sys.argv[4:6]
profile = root / "private/launcher" / mode
image = root / "private/full/generated/image.bin"
assert target.read_bytes() == b"synthetic launcher target"
assert image.read_bytes() == b"synthetic image placeholder"
assert Path.cwd().parent == profile / "reports"
assert Path.cwd().name.startswith("boot-")
assert (profile / "saves").is_dir()
assert sys.argv[6:] == ["--profile", mode, "--image", str(image), "--game", str(game),
                       "--frames", "60", "--script", "idle.txt", "--log", "frames.txt",
                       "--saves", str(profile / "saves")]
assert Path("idle.txt").read_text().splitlines() == ["s4 input script 1"] + [
    f"0 {player} gamecube none 0 0 0 0 0 0" for player in (1, 2)]
rows = ["s4 frame log 1", "revision synthetic", "build launcher-test", "platform fixture",
        "start_memory 0123456789ABCDEF", "script 0123456789ABCDEF", "start_time 0", "from 0",
        "frames 60", "system_functions_missing 0", "frame pictures memory threads drawn heard"]
rows.extend(f"{frame} 0" + " 0123456789ABCDEF"*4 for frame in range(60))
if outcome != "cut":
    rows.append("complete")
Path("frames.txt").write_text("\n".join(rows) + "\n", encoding="ascii")
if outcome == "fail":
    sys.exit("synthetic host failed")
"""


SAVE = """
from launcher.client import Profile
from launcher.window import run_action
assert Profile().mode == "legacy"
for i, mode in enumerate(("legacy", "vanilla")):
    profile = Profile(mode)
    assert profile.settings() == {}
    run_action(profile, "save", sys.argv[1], (str(51420 + i),), False)
    (profile.directory / "saves/sample.dat").write_bytes(mode.encode())
"""


CHECK = """
from pathlib import Path
from launcher import client
from launcher.window import run_action
root = Path.cwd()
assert client.ROOT == root
game, mode, location, outcome = sys.argv[1:]
profile = client.Profile(mode)
assert profile.settings() == dict(game=game, port=51420 + client.PROFILES.index(mode))
target = root / "private/full/build" / location / ("headless" + client.EXT)
original = client.run
calls = []
def substitute(command, **kwargs):
    calls.append(command[0])
    assert calls == [target]
    # Preserve the production run(), its cwd, timeout and status handling.
    return original([sys.executable, "-IB", "-c", HOST, root, *command[:1],
                     game, mode, outcome, *command[1:]], **kwargs)
client.run = substitute
try:
    result = run_action(profile, "boot", profile.settings()["game"], (), False)
except client.Unavailable as e:
    expected = {"cut": "did not confirm a complete", "fail": "synthetic host failed"}
    assert outcome in expected and expected[outcome] in str(e)
else:
    assert outcome == "complete" and mode.title() in result and "No graphics or match verified" in result
assert calls == [target]
"""


def rehearse(game):
    require(game.is_dir(), "choose a valid extracted US title parent")
    revision = archive.audit.git("rev-parse", "HEAD").decode().strip()
    with tempfile.TemporaryDirectory(prefix="s4 first run ") as temp:
        root = Path(temp).resolve() / "source"
        candidate = install(revision, root, package(revision))
        prompts(root, game)
        storage = root / "private/launcher"
        require(not storage.exists(), "missing target created a profile")
        invoke(root, SAVE, str(game))
        before = snapshot(storage)
        require(len(before) == 4, "profile setup incomplete")
        native = root / "private/full"
        image = native / "generated/image.bin"
        image.parent.mkdir(parents=True)
        image.write_bytes(b"synthetic image placeholder")
        for location in ("peers/driver", "game"):
            target = native / "build" / location / ("headless.exe" if sys.platform == "win32" else "headless")
            target.parent.mkdir(parents=True)
            target.write_bytes(b"synthetic launcher target")
            for mode in ("legacy", "vanilla"):
                for outcome in ("complete", "cut", "fail"):
                    invoke(root, "HOST=" + repr(HOST) + "\n" + CHECK, str(game), mode, location, outcome)
        after = snapshot(storage)
        require(all(after.get(k) == v for k, v in before.items()), "profile settings or saves changed")
        for mode in ("legacy", "vanilla"):
            reports = list((storage / mode / "reports").glob("boot-*"))
            require(len(reports) == 6 and all((p / "frames.txt").is_file() for p in reports),
                    "first-run reports missing or reused")
        return dict(candidate=candidate, profiles=2, missing_prompts=4, synthetic_processes=12,
                    complete=4, truncated_rejected=4, process_failures_rejected=4, preserved=len(before),
                    native_started=False, gameplay_accepted=False)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", type=Path)
    print(json.dumps(rehearse(parser.parse_args().game.resolve())))
