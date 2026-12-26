"""Two independent native launcher peers and an offline oracle. Loopback only."""
# SPDX-License-Identifier: GPL-3.0-or-later
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import argparse
import hashlib
import json
import secrets
import socket
import struct
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "rollback"))
sys.path.insert(0, str(HERE.parents[1]))
from peers import IMAGE, EXT, scripts
from launcher.client import FLAGS, SESSION, Profile, Unavailable, simulation_summary

FRAMES = 60


def check(ok, reason):
    if not ok:
        raise RuntimeError(reason)


def local_ports():
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as a, socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as b:
        for sock in a, b:
            sock.bind(("127.0.0.1", 0))
        return a.getsockname()[1], b.getsockname()[1]


def offline_digest(trace):
    h = hashlib.blake2b(digest_size=32)
    for frame, pictures, *hashes in trace:
        h.update(struct.pack("<IIQQQQ", int(frame), int(pictures), *(int(x, 16) for x in hashes)))
    return h.hexdigest()


def invoke(command, key):
    check("--loopback" in command and "--direct" not in command and key not in str(command),
          "Expected an explicit local test with no invitation in argv")
    p = subprocess.run(command, input=key + "\n", capture_output=True, text=True, timeout=60,
                       creationflags=FLAGS)
    check(key not in p.stdout + p.stderr, "Private invitation in helper output")
    return p


class Trial:
    def __init__(self, bins, tmp):
        self.bins = bins
        self.tmp = tmp
        self.paths, _, trace = scripts(tmp, FRAMES, bins / "driver")
        self.oracle = offline_digest(trace)

    def commands(self, profile="legacy", stress=False):
        ports = local_ports()
        return [[self.bins / ("s4_direct_session" + EXT), "--slot", str(i), "--profile", profile,
                 "--port", str(ports[i]), "--peer", f"127.0.0.1:{ports[1-i]}", "--loopback",
                 "--session", "--image", IMAGE, "--script", script, "--frames", str(FRAMES),
                 "--games", "2"] + (["--stress"] if stress else [])
                for i, script in enumerate(self.paths)]

    def pair(self, cmds, expect):
        key = secrets.token_hex(32)
        with ThreadPoolExecutor(max_workers=2) as pool:
            runs = list(pool.map(invoke, cmds, (key, key)))
        codes = [p.returncode for p in runs]
        check(codes == [expect, expect], f"Expected both peers to exit {expect}, got {codes}")
        if expect:
            check(all(not p.stdout and p.stderr for p in runs), "Partial success after rejection")
            return []
        return [json.loads(p.stdout) for p in runs]

    def success(self, profile, stress):
        results = self.pair(self.commands(profile, stress), 0)
        rows = []
        for slot, receipt in enumerate(results):
            simulation_summary(receipt, profile, slot)
            for game in receipt["games"]:
                check(game["state_digest"] == self.oracle, "Confirmed frames differ from offline simulation")
                check(game["samples"] > 0, "No provisional samples received")
                check(0 <= game["depth"] <= 7 and game["rewinds"] <= game["replayed"],
                      "Invalid rollback depth or replay count")
                rows.append(game)
        check([g["transcript"] for g in results[0]["games"]] ==
              [g["transcript"] for g in results[1]["games"]], "Peer transcript mismatch")
        totals = {k: sum(g[k] for g in rows) for k in ("rewinds", "replayed", "dropped", "reordered")}
        if stress:
            check(all(totals.values()), "No measured loss, reordering or recovery")
        else:
            check(not totals["dropped"] and not totals["reordered"], "Unexpected injected faults")
        print("PASS", profile, "two games matched offline and each other", totals, flush=True)
        # Prove the launcher fails closed even if the child returns status 0.
        for field, bad in (("agreement", False), ("confirmed", FRAMES-1), ("checksums", 0),
                           ("transcript", results[0]["games"][0]["transcript"])):
            altered = dict(results[0])
            altered["games"] = [results[0]["games"][0], {**results[0]["games"][1], field: bad}]
            try:
                simulation_summary(altered, profile, 0)
            except Unavailable:
                continue
            raise RuntimeError("Incomplete receipt accepted for " + field)

    def mismatches(self):
        other = self.tmp / "other.bin"
        other.write_bytes(b"synthetic mismatched image")
        for flag, value in (("--profile", "vanilla"), ("--image", other),
                            ("--frames", "61"), ("--games", "1"), ("--stress", None),
                            ("--preflight", None)):
            cmds = self.commands()
            right = cmds[1]
            if flag == "--preflight":
                right[0] = self.bins / ("s4_direct" + EXT)
                del right[right.index("--session"):]
            elif value is None:
                right.append(flag)
            else:
                right[right.index(flag) + 1] = value
            self.pair(cmds, 4)
            print("PASS both rejected", flag, "mismatch", flush=True)

    def invalid(self):
        base = self.commands()[0]
        bad = self.tmp / "bad.txt"
        key = secrets.token_hex(32)
        def reject(command):
            result = invoke(command, key)
            check(result.returncode == 2 and result.stderr and not result.stdout, "Bad arguments accepted")
        reject([arg for arg in base if arg != "--session"])
        reject(base + ["--session"])
        for flag, value in (("--games", "0"), ("--games", "6"), ("--frames", "15"),
                            ("--frames", "10001"), ("--script", self.paths[1]),
                            ("--image", self.tmp / "absent.bin")):
            cmd = base.copy()
            cmd[cmd.index(flag) + 1] = value
            reject(cmd)
        base[base.index("--script") + 1] = bad
        row = "0 1 gamecube none 0 0 0 0 0 0\n"
        for text in ("", row + row, "1" + row, row + "6" + row, row + "2 2 pro a 0 0 0 0 0 0\n"):
            bad.write_text("s4 input script 1\n" + text, encoding="ascii")
            reject(base)
        print("PASS 13 invalid arguments, image and script cases", flush=True)

    def guest_failure(self):
        # Start waits forever, Start+A exits. Trigger after normal frames
        # to check that a successful prefix is never reported as a game.
        stuck = self.tmp / "stuck.txt"
        for buttons in ("plus", "plus+a"):
            stuck.write_text("s4 input script 1\n0 1 gamecube none 0 0 0 0 0 0\n"
                             f"12 1 gamecube {buttons} 0 0 0 0 0 0\n", encoding="ascii")
            cmds = self.commands()
            cmds[0][cmds[0].index("--script") + 1] = stuck
            self.pair(cmds, 6)
        print("PASS stalled and exited guests produced no success or rematch", flush=True)

    def launcher(self):
        storage = self.tmp / "profiles"
        ports = local_ports()
        key = secrets.token_hex(32)
        def peer(slot):
            return Profile("legacy", storage).session(
                ports[slot], f"127.0.0.1:{ports[1-slot]}", slot, key, self.bins)
        with ThreadPoolExecutor(max_workers=2) as pool:
            summaries = list(pool.map(peer, (0, 1)))
        check(all("120 confirmed frames" in msg and key not in msg for msg in summaries),
              "Incomplete launcher confirmation")
        check(not storage.exists(), "Simulation persisted private data")
        print("PASS launcher connected with independent temporary local scripts", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin-dir", type=Path, default=SESSION)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        run = Trial(args.bin_dir.resolve(), Path(tmp))
        run.invalid()
        run.success("legacy", True)
        run.success("vanilla", False)
        run.launcher()
        run.mismatches()
        run.guest_failure()
