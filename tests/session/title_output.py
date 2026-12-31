"""Local synthetic test for the full-title mount, input and confirmed output path."""
# SPDX-License-Identifier: GPL-3.0-or-later
from direct_session import Trial, FRAMES, IMAGE, SESSION, EXT, check, invoke
from pathlib import Path
import argparse
import asyncio
import secrets
import struct
import tempfile
import zlib
import title_pair
import title_reference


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

    def commands(stress=False, full_ticks=False):
        return title_pair.commands(bins / ("s4_title_output_test" + EXT), IMAGE,
                                   roots, trial.paths, FRAMES, stress, full_ticks)

    def refused(cmd):
        p = invoke(cmd, secrets.token_hex(32))
        check(p.returncode == 2 and not p.stdout and p.stderr and "S4_TITLE_READY" not in p.stderr,
              "unexpected preflight result")

    for key, value in (("--games", "2"), ("--profile", "legacy")):
        cmd = commands()[0]
        cmd[cmd.index(key) + 1] = value
        refused(cmd)
    refused(commands()[0][:-2])
    for value in ("1", "-40", "040", "160", "65536"):
        refused(commands()[0] + ["--delay-ms", value])
    refused(commands()[0] + ["--delay-ms", "0", "--delay-ms", "40"])
    refused(commands(True)[0] + ["--delay-ms", "40"])
    refused(commands(False, True)[0] + ["--overlap-input"])
    refused(commands()[0] + ["--overlap-input", "--overlap-input"])
    refused(commands()[0] + ["--gesture-probe"])
    refused(commands(True)[0] + ["--overlap-input", "--gesture-probe"])
    refused(commands()[0] + ["--overlap-input", "--gesture-probe", "--gesture-probe"])
    mismatch_gesture = commands()
    for cmd in mismatch_gesture:
        cmd.append("--overlap-input")
    mismatch_gesture[0].append("--gesture-probe")
    trial.pair(mismatch_gesture, 4)
    mismatch_overlap = commands()
    mismatch_overlap[0].append("--overlap-input")
    trial.pair(mismatch_overlap, 4)
    mismatched = commands()
    mismatched[0].extend(["--delay-ms", "40"])
    trial.pair(mismatched, 4)
    for length in ("13000", "65535", "65536"):
        cmd = commands()[0]
        cmd[cmd.index("--frames")+1] = length
        probe = invoke(cmd, "invalid")
        check(probe.returncode != 0 and ("S4_TITLE_READY" in probe.stderr) == (length != "65536"),
              "incorrect title frame range")
    # Disconnected intervals must fail before waiting on the other peer.
    disconnected = tmp / "unplug.txt"
    disconnected.write_text("s4 input script 1\n0 2 pro none 0 0 0 0 0 0\n"
                            "31 2 none none 0 0 0 0 0 0\n", encoding="ascii")
    cmd = commands()[1]
    cmd[cmd.index("--script")+1] = disconnected
    refused(cmd)
    wrong_slot = commands()[0]
    wrong_slot[wrong_slot.index("--script")+1] = trial.paths[1]
    refused(wrong_slot)
    try:
        asyncio.run(title_pair.run([wrong_slot, commands()[1]], FRAMES, "synthetic-title-test", 20))
    except RuntimeError as error:
        check("slot 0 failed title preflight" in str(error), "unexpected startup failure")
    else:
        raise RuntimeError("paired startup ignored wrong slot")
    stale = tmp / "old-image.bin"
    stale.write_bytes(Path(IMAGE).read_bytes() + b"!")
    wrong_image = commands()[0]
    wrong_image[wrong_image.index("--image")+1] = stale
    refused(wrong_image)
    waiting = invoke(commands()[0], "invalid")
    check("S4_TITLE_READY" in waiting.stderr and waiting.returncode != 0 and not waiting.stdout,
          "missing title readiness barrier")
    # A retail base may have no loose resource. Exercise the native preflight
    # before an invitation is provided, including the masking override case.
    stock = roots[0] / "stock/content"
    resource = stock / "resource"
    index = stock / "ls"
    originals = {p: p.read_bytes() for p in (index, resource, stock/"dt00", stock/"dt01")}
    resource.unlink()
    refused(commands()[0])
    tag = zlib.crc32(b"resource", 0xffffffff)
    def row(part=0, offset=7, size=129, key=tag):
        return struct.pack("<IIIHxx", key, offset, size, part)
    def table(*rows):
        return struct.pack("<4sI", b"of\x02\x00", len(rows)) + b"".join(rows)
    for part in (0, 1):
        archive = stock / f"dt0{part}"
        index.write_bytes(table(row(part)))
        archive.write_bytes(b"." * 7 + b"RF" + bytes(127))
        probe = invoke(commands()[0], "invalid")
        check("S4_TITLE_READY" in probe.stderr and probe.returncode != 0 and not probe.stdout,
              "valid embedded resource refused")
        resource.write_bytes(b"")
        refused(commands()[0])
        resource.unlink()
        archive.write_bytes(b"." * 136)
        refused(commands()[0])
        archive.write_bytes(b"." * 7 + b"RF" + bytes(127))
    for bad in (table(), table(row())[:-1], table(row()) + b"!", table(row(2)),
                table(row(), row(1)), table(row(offset=8)), table(row(offset=0xffffffff)),
                table(row(size=128)), table(row(key=tag ^ 1)), b"xx" + table(row())[2:]):
        index.write_bytes(bad)
        refused(commands()[0])
    for path, original in originals.items():
        path.write_bytes(original)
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
    mismatch = commands()
    mismatch[0].append("--full-ticks")
    trial.pair(mismatch, 4)
    # Both scripts are individually connected, but the guest only exposes
    # one VPAD reader. Reject overlap even if it starts well into the game.
    shared = commands()
    for i, cmd in enumerate(shared):
        pad = tmp / f"vpad-{i}.txt"
        pad.write_text(f"s4 input script 1\n0 {i+1} pro none 0 0 0 0 0 0\n"
                       f"{9+i} {i+1} gamepad none 0 0 0 0 0 0\n", encoding="ascii")
        cmd[cmd.index("--script")+1] = pad
    trial.pair(shared, 6)
    # A different pad buffer alone could change memory. Require each pad
    # to change the fixture's actual delivered output when neutralized.
    for slot, kind in enumerate(("gamecube", "pro")):
        neutral = tmp / f"neutral-{slot}.txt"
        neutral.write_text(f"s4 input script 1\n0 {slot+1} {kind} none 0 0 0 0 0 0\n", encoding="ascii")
        cmds = commands()
        cmds[slot][cmds[slot].index("--script")+1] = neutral
        altered = asyncio.run(title_pair.run(cmds, FRAMES, "synthetic-title-test", 60))
        check(altered[0]["games"][0]["output_digest"] != trial.oracle[1],
              f"slot {slot} had no effect on output")
    # Prefix each change with an overwritten pad. Last write must still
    # reproduce the independent headless digest of the original recording.
    recorded = tmp / "recorded.txt"
    with recorded.open("x", encoding="ascii") as out:
        print("s4 input script 1", file=out)
        for line in (tmp / "both.txt").read_text("ascii").splitlines()[1:]:
            frame, seat = line.split()[:2]
            print(frame, "+0"+seat, "pro x 20 0 0 0 0 0", file=out)
            print(line, file=out)
        print(FRAMES, "1 none none 0 0 0 0 0 0", file=out)
    paths = title_pair.split_recording(recorded, FRAMES, tmp)
    expected_controls = title_reference.controls(recorded, FRAMES)
    def pair(full, delay, overlap=False, gesture=False):
        cmds = title_pair.commands(bins / ("s4_title_output_test" + EXT), IMAGE,
                                   roots, paths, FRAMES, False, full, delay, overlap=overlap)
        if gesture:
            for cmd in cmds:
                cmd.append("--gesture-probe")
        peers = asyncio.run(title_pair.run(cmds, FRAMES, "synthetic-title-test", 60))
        check(all(p["games"][0]["controls_digest"] == expected_controls for p in peers),
              "confirmed controls differ from independent wire encoding")
        game = peers[0]["games"][0]
        check((game["state_digest"], game["output_digest"]) == trial.oracle,
              "incorrect delayed replay")
        return peers
    for result in title_pair.delay_matrix(pair):
        print("PASS fixed one-way delay", result["delay_ms"], "ms", "frames replayed (full/early)",
              *(counts["replayed"] for counts in result["comparison"].values()), "gameplay_accepted=0")
        delay = result["delay_ms"]
        overlapped = pair(False, delay, True)
        check(all(r["games"][0].get("overlap_receive_polls") == (0 if delay else 2 * (FRAMES - 1))
                  for r in overlapped), "incorrect overlap receiver poll count")
        counts = title_pair.compare(result["baseline"], overlapped, overlap=True)["early_inputs"]
        print("PASS worker capture", delay, "ms, polls", counts["early_polls"],
              "replayed", counts["replayed"], "gameplay_accepted=0")
        if delay == 0:
            changing = pair(False, delay, True, True)
            check(all("overlap_receive_polls" not in r["games"][0]
                      for r in [*changing, *result["baseline"]]), "unexpected overlap poll report")
            title_pair.compare(result["baseline"], changing, overlap=True, gesture=True)
            # Poll timing is host-dependent. A zero count is a valid negative,
            # never proof that a changed hint beat its final commit.
            leads = [r["games"][0]["sample_lead"]["gestures"] for r in changing]
            check(all(type(r["games"][0].get("probe_rebases")) is int and
                      r["games"][0]["probe_rebases"] >= 0 for r in changing),
                  "missing gesture cadence report")
            check(all(r["games"][0].get("probe_worker_polls") == 2 * (FRAMES - 1)
                      for r in changing), "incorrect receiver poll count")
            check(all("probe_worker_polls" not in r["games"][0] and
                      "probe_rebases" not in r["games"][0]
                      for r in [*overlapped, *result["baseline"]]),
                  "ordinary input timing must stay independent of the probe")
            print("PASS provisional changes preserved confirmed output, gestures", leads,
                  "gameplay_accepted=0")
    early_pair = None
    for stress, full_ticks in ((False, False), (True, False), (True, True)):
        receipts = asyncio.run(title_pair.run(commands(stress, full_ticks), FRAMES, "synthetic-title-test", 60))
        if stress and not full_ticks:
            early_pair = receipts
        if full_ticks:
            title_pair.compare(receipts, early_pair, stress=stress)
            fault_cmds = commands(True)
            for cmd in fault_cmds:
                cmd.append("--overlap-input")
            fault_pair = asyncio.run(title_pair.run(fault_cmds, FRAMES, "synthetic-title-test", 60))
            title_pair.compare(receipts, fault_pair, stress=True, overlap=True)
            check(all(r["games"][0].get("overlap_receive_polls") == 0 for r in fault_pair),
                  "worker serviced injected faults")
            print("PASS overlapped capture with owner-only fault polling, gameplay_accepted=0")
        for key in ("controls_digest", "state_digest", "output_digest", "transcript"):
            altered = receipts[1]["games"][0]
            original = altered[key]
            altered[key] = ("0" if original[0] != "0" else "1") + original[1:]
            try:
                title_pair.validate(receipts, FRAMES, "synthetic-title-test", full_ticks, stress=stress)
            except RuntimeError as error:
                check(key in str(error), "unexpected mismatch")
            else:
                raise RuntimeError("accepted changed " + key)
            altered[key] = original
        games = []
        for slot, receipt in enumerate(receipts):
            check(receipt["status"] == "synthetic-title-test" and receipt["playable"] is False
                  and receipt["slot"] == slot and len(receipt["games"]) == 1, "bad evidence type")
            game, = receipt["games"]
            check(game["confirmed"] == game["acknowledged"] == game["swaps"] == FRAMES
                  and game["presented"] == 0, "unconfirmed output")
            check((game["state_digest"], game["output_digest"]) == trial.oracle, "incorrect replay")
            if not full_ticks:
                check(game["early_polls"] and game["samples"], "expected live early sample exchange")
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
            check(any(g["depth7_call_ns"]["samples"] for g in games), "no full-depth correction")
        print("PASS synthetic title loopback", FRAMES, "frames per peer, stress", stress,
              "full_ticks", full_ticks,
              "rewinds", sum(g["rewinds"] for g in games),
              "depth7", sum(g["depth7_call_ns"]["samples"] for g in games), "gameplay_accepted=0")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin-dir", type=Path, default=SESSION)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        run(args.bin_dir.resolve(), Path(tmp))
