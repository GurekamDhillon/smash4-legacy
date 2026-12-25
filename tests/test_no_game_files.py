"""Fails if git would track a game file, or if private/ is not ignored.

    python tests/test_no_game_files.py
"""
import pathlib, subprocess, sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
BAD_ENDINGS = (".wua", ".wud", ".wux", ".rpx", ".rpl", ".iso", ".rvz", ".gcm", ".nut", ".nus3bank", ".dat")
MAGIC = {b"\x7fELF": "ELF/RPX", b"GALE01": "Melee disc", b"RVZ\x01": "RVZ disc", b"NTWU": "Wii U texture", b"NTP3": "Wii U texture"}
MAX_BYTES = 10 * 1024 * 1024


def git(*args):
    return subprocess.run(["git", "-C", str(ROOT), *args], capture_output=True, text=True)


def main():
    problems = []
    for probe in ("private/x.bin", "private/dumps/cross_f.rpx", "private/generated/a.cpp", "stats.json"):
        if git("check-ignore", "-q", probe).returncode != 0:
            problems.append("not ignored by git: " + probe)
    # every file ever committed on this branch, plus what is staged now
    names = set(git("ls-files").stdout.splitlines()) | set(filter(None, git("log", "--name-only", "--pretty=format:").stdout.splitlines()))
    for name in sorted(names):
        low = name.lower()
        if low.startswith("private/") or low.endswith(BAD_ENDINGS) or low.endswith("stats.json"):
            problems.append("must not be in git: " + name)
        path = ROOT / name
        if path.is_file():
            head = path.open("rb").read(8)
            problems += ["%s looks like a %s file" % (name, kind) for magic, kind in MAGIC.items() if head.startswith(magic)]
            if path.stat().st_size > MAX_BYTES:
                problems.append("larger than 10 MB, check it: " + name)
    print("\n".join(problems) if problems else "OK: private/ is ignored and no game files are in git (%d files checked)" % len(names))
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
