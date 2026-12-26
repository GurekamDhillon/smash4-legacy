"""Fails if git would track a game file, or if private/ is not ignored.

    python tests/test_no_game_files.py
"""
import json
import pathlib
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
BAD_ENDINGS = (".wua", ".wud", ".wux", ".rpx", ".rpl", ".iso", ".rvz", ".gcm", ".nut", ".nus3bank", ".dat")
BUILD_ENDINGS = (".exe", ".dll", ".pdb", ".obj", ".o")
MAGIC = {b"\x7fELF": "ELF/RPX", b"GALE01": "Melee disc", b"RVZ\x01": "RVZ disc", b"NTWU": "Wii U texture", b"NTP3": "Wii U texture"}
MAX_BYTES = 10 * 1024 * 1024
MENU = "mod/menus/"
LAYOUT = MENU + "layers/layout.json"


def git(*args):
    return subprocess.check_output(["git", "-C", str(ROOT), *args])


def entries(*args):
    # Both ls-files --stage and ls-tree have three fields before the tab.
    for record in git(*args).split(b"\0"):
        if record:
            fields, name = record.split(b"\t", 1)
            yield fields.split(), name.decode("utf-8", "backslashreplace")


def excluded_layers(data):
    """Read only manifest paths. Never open a layer on disk."""
    try:
        groups = json.loads(data)["assets"]
        return {MENU + item["file"] for group in groups.values()
                for item in group.values() if item.get("in_repo", True) is False}
    except (AttributeError, TypeError, KeyError, ValueError) as exc:
        raise ValueError("invalid menu layout") from exc


def scan():
    if git("rev-parse", "--is-shallow-repository").strip() != b"false":
        raise ValueError("incomplete history (shallow clone)")
    problems = set()
    if git("diff", "--name-only", "--", ".gitignore"):
        problems.add("unstaged .gitignore differs from the index")
    git("ls-files", "--error-unmatch", "--", ".gitignore")
    for probe in ("private/x.bin", "private/dumps/cross_f.rpx", "private/generated/a.cpp",
                  "generated/a.cpp", "stats.json", "test.gcm", "test.dat"):
        try:
            git("check-ignore", "-q", "--", probe)
        except subprocess.CalledProcessError as exc:
            if exc.returncode != 1:
                raise
            problems.add("not ignored by git: " + probe)

    blobs = {}
    names = set()
    layouts = set()
    excluded = set()

    def add(name, oid):
        names.add(name)
        low = name.lower()
        if (low.startswith(("private/", "generated/", "build/"))
                or low.endswith(BAD_ENDINGS + BUILD_ENDINGS + ("stats.json",))):
            problems.add("must not be in git: " + repr(name))
        if low == LAYOUT:
            layouts.add(oid)
        blobs.setdefault(oid, name)

    commits = git("rev-list", "HEAD").splitlines()
    for commit in commits:
        for (_, kind, oid), name in entries("ls-tree", "-rz", commit.decode("ascii")):
            if kind == b"blob":
                add(name, oid)
            else:
                problems.add("cannot audit nested repository: " + repr(name))
    for (mode, oid, stage), name in entries("ls-files", "--stage", "-z"):
        if stage != b"0" or mode == b"160000":
            problems.add("unmerged or nested repository: " + repr(name))
        else:
            add(name, oid)

    # Inspect the actual index and history objects even after a local rewrite or deletion.
    # Request one object at a time so a large blob can be rejected before reading it.
    with subprocess.Popen(["git", "-C", str(ROOT), "cat-file", "--batch"],
                          stdin=subprocess.PIPE, stdout=subprocess.PIPE) as proc:
        try:
            for oid, name in blobs.items():
                proc.stdin.write(oid + b"\n")
                proc.stdin.flush()
                got, kind, raw_size = proc.stdout.readline().split()
                if got != oid or kind != b"blob":
                    raise ValueError("unexpected Git object for " + repr(name))
                size = int(raw_size)
                label = f"{name!r} ({oid[:12].decode('ascii')})"
                if size > MAX_BYTES:
                    raise ValueError("larger than 10 MB, check it: " + label)
                data = proc.stdout.read(size)
                if len(data) != size or proc.stdout.read(1) != b"\n":
                    raise ValueError("incomplete Git object for " + label)
                if oid in layouts:
                    excluded.update(excluded_layers(data))
                for magic, file_type in MAGIC.items():
                    if data.startswith(magic):
                        problems.add(f"{label} looks like a {file_type} file")
            proc.stdin.close()
            if proc.wait() != 0:
                raise ValueError("git cat-file failed")
        finally:
            if proc.poll() is None:
                proc.kill()

    # A later manifest edit must not hide an earlier private file.
    blocked = {name.casefold() for name in excluded}
    for name in names:
        if name.casefold() in blocked:
            problems.add("private menu layer in git: " + repr(name))

    # Preserve the original warning for tracked files edited after staging.
    for raw_name in git("diff", "--name-only", "-z", "--diff-filter=M").split(b"\0"):
        if not raw_name:
            continue
        path = ROOT / raw_name.decode("utf-8")
        if path.is_symlink() or not path.is_file():
            continue
        if path.stat().st_size > MAX_BYTES:
            problems.add("larger than 10 MB, check it: " + repr(raw_name))
        with path.open("rb") as file:
            head = file.read(8)
        for magic, file_type in MAGIC.items():
            if head.startswith(magic):
                problems.add(f"{raw_name!r} looks like a {file_type} file")

    if problems:
        print("\n".join(sorted(problems)))
        return 1
    print(f"OK: ignore probes passed, no known file indicators "
          f"({len(commits)} commits, {len(names)} paths, {len(blobs)} distinct blobs including index)")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(scan())
    except (OSError, ValueError, subprocess.CalledProcessError) as exc:
        print("Audit incomplete:", exc, file=sys.stderr)
        sys.exit(2)
