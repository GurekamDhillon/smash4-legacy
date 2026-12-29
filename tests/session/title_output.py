"""Local synthetic test for the full-title mount, input and confirmed output path."""
# SPDX-License-Identifier: GPL-3.0-or-later
from direct_session import Trial, FRAMES, IMAGE, SESSION, EXT, check, invoke
from pathlib import Path
import argparse
import secrets
import tempfile


def make_mount(folder):
    def put(path, data=b"placeholder"):
        dst = folder / path
        dst.parent.mkdir(parents=True, exist_ok=True)
        dst.write_bytes(data)
    for prefix, kind in (("stock", "00"), ("patch", "0e")):
        put(prefix + "/code/app.xml", f"<title_id>000500{kind}10144f00</title_id>".encode())
    put("patch/code/cross_f.rpx", (Path(IMAGE).parents[1] / "guest.rpx").read_bytes())
    for name in ("dt00", "dt01", "ls", "resource", "movie/crs-f_mov_01_OP_EN.mp4",
                 "sound/bgm/snd_bgm_CRS01_Menu.nus3bank", "sound/bgm/snd_bgm_Z57_J_Youso01.nus3bank"):
        put("stock/content/" + name)
    for name in ("resource", "patchlist", "data/piece"):
        put("patch/content/patch/" + name)


def run(bins, tmp):
    trial = Trial(bins, tmp)
    roots = [tmp / "left", tmp / "right"]
    for path in roots:
        make_mount(path)

    def commands(stress=False):
        cmds = trial.commands("vanilla", stress)
        for i, cmd in enumerate(cmds):
            cmd[0] = bins / ("s4_title_output_test" + EXT)
            cmd[cmd.index("--games") + 1] = "1"
            cmd.extend(["--game", roots[i]])
        return cmds

    def refused(cmd):
        p = invoke(cmd, secrets.token_hex(32))
        check(p.returncode == 2 and not p.stdout and p.stderr and "S4_TITLE_READY" not in p.stderr,
              "unexpected preflight result")

    for key, value in (("--games", "2"), ("--profile", "legacy")):
        cmd = commands()[0]
        cmd[cmd.index(key) + 1] = value
        refused(cmd)
    refused(commands()[0][:-2])
    wrong_slot = commands()[0]
    wrong_slot[wrong_slot.index("--script")+1] = trial.paths[1]
    refused(wrong_slot)
    stale = tmp / "old-image.bin"
    stale.write_bytes(Path(IMAGE).read_bytes() + b"!")
    wrong_image = commands()[0]
    wrong_image[wrong_image.index("--image")+1] = stale
    refused(wrong_image)
    waiting = invoke(commands()[0], "invalid")
    check("S4_TITLE_READY" in waiting.stderr and waiting.returncode != 0 and not waiting.stdout,
          "missing title readiness barrier")
    cmd = commands()[0]
    cmd[cmd.index("--game")+1] = roots[0] / "patch"
    refused(cmd)
    for path in ("stock/content/movie/crs-f_mov_01_OP_EN.mp4", "patch/code/cross_f.rpx"):
        file = roots[0] / path
        backup = file.read_bytes()
        file.write_bytes(b"" if "movie" in path else b"different executable")
        refused(commands()[0])
        file.write_bytes(backup)
    # The first 256 KiB agree. A later difference must fail negotiation.
    files = [path / "stock/content/dt01" for path in roots]
    for i, path in enumerate(files):
        path.write_bytes(bytes(262144) + bytes([i]))
    trial.pair(commands(), 4)
    files[1].write_bytes(files[0].read_bytes())
    for stress in (False, True):
        receipts = trial.pair(commands(stress), 0)
        games = []
        for slot, receipt in enumerate(receipts):
            check(receipt["status"] == "synthetic-title-test" and receipt["playable"] is False
                  and receipt["slot"] == slot and len(receipt["games"]) == 1, "bad evidence type")
            game, = receipt["games"]
            check(game["confirmed"] == game["acknowledged"] == game["swaps"] == FRAMES
                  and game["presented"] == 0, "unconfirmed output")
            check((game["state_digest"], game["output_digest"]) == trial.oracle, "incorrect replay")
            times = game["depth7_call_ns"]
            check(game["timed_rewinds"] == game["rewinds"] and
                  0 <= times["with_forward"] <= times["samples"] <= game["rewinds"] and
                  0 <= times["misses_12ms"] <= times["samples"] and
                  bool(times["samples"]) == (game["depth"] == 7), "bad timing coverage")
            quantiles = [times[key] for key in ("p50", "p95", "p99", "max")]
            if times["samples"]:
                check(quantiles == sorted(quantiles) and quantiles[0] >= 0 and
                      bool(times["misses_12ms"]) == (times["max"] >= 12000000), "bad timing")
            else:
                check(quantiles == [None]*4, "missing measurements must not look fast")
            games.append(game)
        check(games[0]["transcript"] == games[1]["transcript"], "different transcripts")
        if stress:
            for name in ("dropped", "reordered", "rewinds", "replayed"):
                check(sum(g[name] for g in games) > 0, "missing " + name)
        print("PASS synthetic title loopback", FRAMES, "frames per peer, stress", stress,
              "rewinds", sum(g["rewinds"] for g in games), "gameplay_accepted=0")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin-dir", type=Path, default=SESSION)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        run(args.bin_dir.resolve(), Path(tmp))
