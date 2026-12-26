"""Profile selection, native startup and rollback diagnostics. No GUI dependencies."""
# SPDX-License-Identifier: GPL-3.0-or-later
from dataclasses import dataclass
from ipaddress import IPv4Address
from pathlib import Path
import argparse
import json
import os
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
PROFILES = ("legacy", "vanilla")
EXT = ".exe" if os.name == "nt" else ""
FLAGS = (subprocess.CREATE_NO_WINDOW | subprocess.BELOW_NORMAL_PRIORITY_CLASS) if os.name == "nt" else 0
SESSION = ROOT / "build/session"
PRIVATE = ROOT / "private/launcher"
NATIVE = ROOT / "private/full"


class Unavailable(Exception):
    """Describe what the player needs to finish setting up."""


def child(parent, name):
    entry = parent / name
    if entry.is_symlink() or getattr(entry, "is_junction", lambda: False)():
        raise Unavailable("Profiles must use distinct local folders without redirection.")
    if entry.resolve().parent != parent.resolve():
        raise Unavailable("Profile path leaves the selected folder.")
    return entry


def console_python():
    p = Path(sys.executable)
    return p.with_name("python.exe") if p.name.lower() == "pythonw.exe" else p


def port(text):
    if not re.fullmatch(r"[0-9]{1,5}", str(text)) or not 1 <= int(text) <= 65535:
        raise Unavailable("Choose a UDP port between 1 and 65535.")
    return int(text)


def address(text):
    try:
        host, remote = text.strip().rsplit(":", 1)
        ip = IPv4Address(host)
    except ValueError as e:
        raise Unavailable("Enter the other player’s IPv4 address and UDP port.") from e
    if ip.is_multicast or ip.is_unspecified or ip.is_reserved or str(ip).endswith(".255"):
        raise Unavailable("Use the address of one player.")
    return f"{ip}:{port(remote)}", ip.is_loopback


def run(argv, *, data=None, timeout=180, cwd=ROOT):
    try:
        proc = subprocess.run([str(a) for a in argv], cwd=cwd, input=data, capture_output=True,
                              timeout=timeout, creationflags=FLAGS, shell=False)
    except FileNotFoundError as e:
        raise Unavailable("Build the requested native component first. See launcher/README.md.") from e
    except subprocess.TimeoutExpired as e:
        raise Unavailable("The connection or test timed out.") from e
    if proc.returncode:
        text = (proc.stderr or proc.stdout).decode("utf-8", "replace").strip()
        raise Unavailable(text[-420:] if text else f"Process stopped with status {proc.returncode}.")
    return proc.stdout.decode("utf-8", "replace")


@dataclass(frozen=True)
class Profile:
    mode: str = "legacy"
    storage: Path = PRIVATE

    def __post_init__(self):
        if self.mode not in PROFILES:
            raise ValueError("Unknown gameplay profile")

    @property
    def directory(self):
        return child(self.storage, self.mode)

    def prepare(self):
        self.directory.mkdir(parents=True, exist_ok=True)
        for name in ("saves", "reports"):
            child(self.directory, name).mkdir(exist_ok=True)

    def settings(self):
        p = child(self.directory, "settings.json")
        if not p.is_file():
            return {}
        try:
            val = json.loads(p.read_text("utf-8"))
            if not isinstance(val, dict) or val.get("profile") != self.mode:
                raise ValueError
            return {"game": str(val.get("game", "")), "port": port(val.get("port", 51420))}
        except (ValueError, TypeError) as e:
            raise Unavailable("Invalid or cross-profile settings. Check this profile’s settings file.") from e

    def configure(self, game, local_port):
        # Only game path and local port persist. Peer, invite and mode selection never do.
        values = {"profile": self.mode, "game": str(game), "port": port(local_port)}
        self.prepare()
        dest = child(self.directory, "settings.json")
        with tempfile.NamedTemporaryFile("w", encoding="utf-8", dir=self.directory,
                                         delete=False, suffix=".tmp") as out:
            json.dump(values, out, indent=2)
        os.replace(out.name, dest)

    def report(self, name):
        self.prepare()
        return Path(tempfile.mkdtemp(dir=child(self.directory, "reports"), prefix=name + "-"))

    def rollback(self, binaries=SESSION, full=False):
        report = self.report("rollback") / "result.json"
        cmd = [console_python(), ROOT / "tests/session/pair.py",
               "--profile", self.mode, "--frames", 300 if full else 60, "--report", report,
               "--bin-dir", binaries]
        if not full:
            cmd.append("--quick")
        run(cmd, timeout=600)
        record = json.loads(report.read_text("utf-8"))
        if (record.get("profile") != self.mode or record.get("protocol") != "0x5304"
                or record.get("descriptor_format") != 4 or record.get("quick") != (not full)
                or not any(x.get("test") == "profile_mismatch" and x.get("refused_by_both")
                           for x in record.get("runs", []))):
            raise Unavailable("The native report did not prove the selected profile.")
        return f"{self.mode.title()} passed local rollback and mixed-mode rejection. Synthetic game only."

    def connect(self, local, peer, slot, invite, binaries=SESSION):
        target, loopback = address(peer)
        if slot not in (0, 1):
            raise Unavailable("Choose player 1 or player 2.")
        if not re.fullmatch(r"[0-9a-f]{64}", invite.strip()):
            raise Unavailable("Both players need the same 64-character invitation code.")
        command = [binaries / ("s4_direct" + EXT), "--profile", self.mode, "--port", port(local),
                   "--peer", target, "--slot", slot]
        command.append("--loopback" if loopback else "--direct")
        answer = json.loads(run(command, data=(invite.strip() + "\n").encode("ascii"), timeout=20))
        if (answer.get("profile") != self.mode or answer.get("slot") != slot
                or answer.get("status") != "acknowledged" or answer.get("playable") is not False):
            raise Unavailable("The peer did not acknowledge the selected mode and slot.")
        return f"{self.mode.title()} peer check passed. Connection closed after setup. No match started."

    def boot(self, game, native=NATIVE):
        if not game or not Path(game).exists():
            raise Unavailable("Select an extracted US title folder or a complete WUA.")
        if Path(game).is_dir():
            sys.path.insert(0, str(ROOT / "tools"))
            try:
                from base_readiness import inspect
                if inspect(game).get("route") != "layout_candidate":
                    raise Unavailable("The US base and update are both required. Check the title folder.")
            finally:
                sys.path.pop(0)
        elif Path(game).suffix.lower() != ".wua":
            raise Unavailable("Choose an extracted title folder or WUA.")
        target = native / "build/game" / ("headless" + EXT)
        image = native / "generated/image.bin"
        if not target.is_file() or not image.is_file():
            raise Unavailable("Build the native startup target with tools/build_game.py first.")
        folder = self.report("boot")
        (folder / "idle.txt").write_text("s4 input script 1\n0 1 gamecube none 0 0 0 0 0 0\n"
                                        "0 2 gamecube none 0 0 0 0 0 0\n", encoding="ascii")
        # This target only tests the common, unmodified guest startup. Never
        # load Legacy overlays or apply assists to the owner's original game.
        run([target.resolve(), "--image", image.resolve(), "--game", Path(game).resolve(),
             "--saves", child(self.directory, "saves").resolve(), "--frames", 60,
             "--script", "idle.txt", "--log", "frames.txt"], cwd=folder, timeout=240)
        if not (folder / "frames.txt").is_file():
            raise Unavailable("No frame log was produced.")
        return f"Common engine startup passed using the {self.mode.title()} save folder. No graphics or match verified."


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--profile", choices=PROFILES, default="legacy")
    parser.add_argument("--bin-dir", type=Path, default=SESSION)
    actions = parser.add_mutually_exclusive_group()
    actions.add_argument("--rollback-check", action="store_true")
    actions.add_argument("--full-check", action="store_true")
    actions.add_argument("--boot-check", type=Path)
    actions.add_argument("--connect", metavar="IP:PORT")
    parser.add_argument("--port", type=port, default=51420)
    parser.add_argument("--slot", type=int, choices=[0, 1], default=0)
    args = parser.parse_args()
    client = Profile(args.profile)
    if args.rollback_check or args.full_check:
        print(client.rollback(args.bin_dir, args.full_check))
    elif args.boot_check:
        print(client.boot(args.boot_check))
    elif args.connect:
        import getpass
        print(client.connect(args.port, args.connect, args.slot, getpass.getpass("Private invite code: "), args.bin_dir))
    else:
        from .window import open_launcher
        open_launcher(client)


if __name__ == "__main__":
    try:
        main()
    except (Unavailable, OSError, ValueError) as exc:
        raise SystemExit(str(exc))
