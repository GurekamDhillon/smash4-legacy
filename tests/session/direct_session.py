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
from peers import IMAGE, EXT, scripts, read_trace
from launcher.client import FLAGS, SESSION, Profile, Unavailable, simulated_script, simulation_summary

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
    delivered = hashlib.blake2b(digest_size=32)
    for frame, pictures, *hashes in trace:
        h.update(struct.pack("<IIQQQQ", int(frame), int(pictures), *(int(x, 16) for x in hashes)))
        delivered.update(struct.pack("<IQQ", int(frame), int(hashes[2], 16), int(hashes[3], 16)))
    return h.hexdigest(), delivered.hexdigest()


def poll_instead(cmd):
    i = cmd.index("--script")
    cmd[i:i+2] = ["--synthetic-pads"]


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
        # Build the independently scripted final positions of the polling
        # providers. Neither network peer sees this file or its output.
        rows = [row for i in range(2) for row in simulated_script(i).splitlines()[1:]]
        rows.sort(key=lambda row: int(row.split()[0]))
        script = tmp / "polled.txt"
        script.write_text("s4 input script 1\n" + "\n".join(rows) + "\n", encoding="ascii")
        log = tmp / "polled.log"
        subprocess.run([bins / "driver" / ("headless" + EXT), "--image", IMAGE, "--script", script,
                        "--frames", str(FRAMES), "--log", log], check=True, timeout=60, creationflags=FLAGS)
        self.polled = offline_digest(read_trace(log, 0, FRAMES, 0)[1])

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
            if expect == 5:
                check(all("requires its original synthetic fixture image" in p.stderr for p in runs),
                      "Wrong refusal phase for matching non-fixture images")
            return []
        return [json.loads(p.stdout) for p in runs]

    def success(self, profile, stress, synthetic=False, overlap=False):
        cmds = self.commands(profile, stress)
        if synthetic:
            for cmd in cmds:
                poll_instead(cmd)
                if overlap:
                    cmd.append("--overlap-input")
        expected = self.polled if synthetic else self.oracle
        results = self.pair(cmds, 0)
        rows = []
        for slot, receipt in enumerate(results):
            simulation_summary(receipt, profile, slot, synthetic_pads=synthetic)
            for game in receipt["games"]:
                check(game["overlap_input"] is overlap, "Wrong controller capture mode")
                check((game["state_digest"], game["output_digest"]) == expected,
                      "Confirmed state or presented graphics/audio differ from offline simulation")
                check(game["revised_changes"] == ((11 if slot else 15) if synthetic else 0) and
                      game["final_changes"] == ((3 if slot else 4) if synthetic else 0),
                      "Missing controller updates between sample deadlines")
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
        print("PASS", profile, results[0]["input"], "two games matched offline state and output", totals, flush=True)
        # Prove the launcher fails closed even if the child returns status 0.
        for field, bad in (("agreement", False), ("confirmed", FRAMES-1), ("checksums", 0),
                           ("presented", FRAMES+1), ("pad_blocks", 0), ("replaced", -1),
                           ("output_digest", ""), ("commits", 0), ("revisions", -1),
                           ("transcript", results[0]["games"][0]["transcript"])):
            altered = dict(results[0])
            altered["games"] = [results[0]["games"][0], {**results[0]["games"][1], field: bad}]
            try:
                simulation_summary(altered, profile, 0, synthetic_pads=synthetic)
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
        cmds = self.commands()
        poll_instead(cmds[1])
        self.pair(cmds, 4)
        print("PASS mixed input providers rejected", flush=True)
        cmds = self.commands()
        for cmd in cmds:
            poll_instead(cmd)
        cmds[1].append("--overlap-input")
        self.pair(cmds, 4)
        print("PASS mixed controller capture timing rejected", flush=True)
        for polled in (False, True):
            cmds = self.commands()
            for cmd in cmds:
                cmd[cmd.index("--image") + 1] = other
                if polled:
                    poll_instead(cmd)
            self.pair(cmds, 5)
        print("PASS both refused matching non-fixture images with both providers", flush=True)

    def invalid(self):
        base = self.commands()[0]
        bad = self.tmp / "bad.txt"
        key = secrets.token_hex(32)
        def reject(command):
            result = invoke(command, key)
            check(result.returncode == 2 and result.stderr and not result.stdout, "Bad arguments accepted")
        reject([arg for arg in base if arg != "--session"])
        reject(base + ["--session"])
        reject(base + ["--synthetic-pads"])
        reject([arg for arg in base if arg != "--script" and arg != self.paths[0]])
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
        print("PASS 15 invalid arguments, image and script cases", flush=True)

    def native_args(self):
        base = self.commands()[0]
        pos = base.index("--script")
        bare = base[:pos] + base[pos + 2:]
        native = bare + ["--xinput-port", "1"]
        def parse(command, valid=False):
            # No invitation, so even valid switches must exit before network
            # setup or any device query. Check the precise rejection stage.
            result = subprocess.run(command, input="", capture_output=True, text=True,
                                    timeout=10, creationflags=FLAGS)
            check(result.returncode == 2 and not result.stdout and
                  ("invitation" if valid else "Usage:") in result.stderr,
                  "Unexpected XInput parser result: " + result.stderr)
        for value in ("", "0", "-1", "01", "5", "65536", "1.0", "2x"):
            parse(bare + ["--xinput-port", value])
        parse(bare + ["--xinput-port"])
        parse(native + ["--xinput-port", "2"])
        parse(native + ["--synthetic-pads"])
        parse(base + ["--overlap-input"])
        parse(native + ["--overlap-input"], valid=sys.platform == "win32")
        parse(native + ["--overlap-input", "--overlap-input"])
        parse(base + ["--xinput-port", "2"])
        direct = native.copy()
        direct[direct.index("--peer") + 1] = "192.0.2.1:40000"
        parse(direct)
        direct[direct.index("--loopback")] = "--direct"
        parse(direct)
        parse(direct + ["--overlap-input"])
        parse([*direct[:-2], "--synthetic-pads", "--overlap-input"])
        parse(native + ["--direct"])
        for port in range(1, 5):
            parse(bare + ["--xinput-port", str(port)], valid=sys.platform == "win32")
        print("PASS XInput parser and loopback restrictions without hardware", flush=True)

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

    def launcher(self, synthetic=False):
        storage = self.tmp / "profiles"
        ports = local_ports()
        key = secrets.token_hex(32)
        def peer(slot):
            return Profile("legacy", storage).session(
                ports[slot], f"127.0.0.1:{ports[1-slot]}", slot, key, self.bins, synthetic_pads=synthetic)
        with ThreadPoolExecutor(max_workers=2) as pool:
            summaries = list(pool.map(peer, (0, 1)))
        check(all("120 confirmed frames" in msg and key not in msg for msg in summaries),
              "Incomplete launcher confirmation")
        check(not storage.exists(), "Simulation persisted private data")
        print("PASS launcher used", "polled pads" if synthetic else "temporary scripts", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin-dir", type=Path, default=SESSION)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        run = Trial(args.bin_dir.resolve(), Path(tmp))
        run.invalid()
        run.native_args()
        run.success("legacy", True)
        run.success("vanilla", False)
        run.success("legacy", True, True)
        run.success("vanilla", False, True)
        run.success("legacy", True, True, overlap=True)
        run.success("vanilla", False, True, overlap=True)
        run.launcher()
        run.launcher(True)
        run.mismatches()
        run.guest_failure()
