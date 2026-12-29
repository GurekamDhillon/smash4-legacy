"""What the files on this PC can prove by themselves, without starting the game. Read only, no window, no input devices.

    python tools/local_checks.py --game "<.wua or extracted title parent>" --melee "<Melee 1.02 .iso>" [--stats private/stats.json]

Extracted layout: USA base v16, update v304 and DLC v96. Reads the runtime's
code, content and meta trees only. This verifies local readability, not a boot
or a comparison with a full, independently published file inventory.

Give what you have. It answers three checks of the tracker:
  base-content   the USA base game is there, and its program, content and metadata can be read, every byte of it once
  dlc-content    the add-on title belongs to the same game, and which packs are in it
  global-rules   the seven shared values agree with the disc, with the place of each one

Names, places and values go to private/local-checks/record.json and must stay on this PC. What it prints holds only counts
and can be sent to the team. On Windows run it in the x64 Visual Studio developer shell, like tools/build_game.py.
Reading a whole .wua takes a few minutes. Exit code: 0 all that was asked passed, 1 something did not, 2 it could not run.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
import json
import os
from pathlib import Path
import re
import stat
import struct
import subprocess
import sys
import xml.etree.ElementTree as ET
import zlib

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / "tools"), str(ROOT / "recomp")]
import base_readiness  # noqa: E402
import check_smash4_dump  # noqa: E402
import melee_stats  # noqa: E402
from rpx import Rpx, RpxError  # noqa: E402

FOLDER = ROOT / "private/local-checks"
EXE = ".exe" if os.name == "nt" else ""


def build(folder):
    """The reader, compiled once."""
    tools = folder / "tools"
    for command in (["cmake", "-S", ROOT, "-B", tools, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_C_COMPILER=clang", "-DCMAKE_CXX_COMPILER=clang++"],
                    ["cmake", "--build", tools, "--target", "content_inventory"]):
        r = subprocess.run([str(a) for a in command], capture_output=True, text=True, errors="replace")
        if r.returncode:
            raise RuntimeError("the reader does not compile:\n" + (r.stdout + r.stderr)[-1500:])
    return tools / ("content_inventory" + EXE)


def program(path):
    """Reads all sections of a program. Returns its sha1 or None."""
    try:
        return Rpx(path.read_bytes()).sha1
    except (OSError, RpxError, zlib.error, struct.error, ValueError, LookupError):
        return None


def title(titles, key):
    wanted = base_readiness.TITLE_IDS[key]
    same_kind = [t for t in titles if t["folder"][:8].upper() == wanted[:8]]
    return same_kind[0] if len(same_kind) == 1 else None, wanted


def judge_game(titles, programs):
    """(passed, sentence without names) for the base game and the add-on."""
    def identity(t, wanted):
        if t is None:
            return "exactly one such title is not in the archive"
        if t["folder"][:16].upper() != wanted or t["title_id"].upper() != wanted:
            return "it is not the USA title"
        if t["unreadable"] or not t["whole_tree"] or not t["files"]:
            return "%d files cannot be read" % t["unreadable"]
        return None

    base, wanted = title(titles, "base")
    wrong = identity(base, wanted)
    if not wrong:
        # The table of files is inside the archives in the base game. Only the update, and some extractions, have it loose
        inside = ("content/", "code/cross_f.rpx") + (("content/resource",) if base["resource_in_archives"] else ())
        missing = [p for p in base_readiness.EXPECTED["base"] if p not in inside and p not in base["entries"]]
        if missing:
            wrong = "%d of the expected parts are missing" % len(missing)
        elif not program(programs / (base["folder"].lower() + ".rpx")):
            wrong = "its program cannot be read"
        elif not base["parts"].get("meta") or not base["region"]:
            wrong = "its metadata cannot be read"
    update, wanted = title(titles, "update")
    known = update and program(programs / (update["folder"].lower() + ".rpx")) == check_smash4_dump.KNOWN
    results = {"base-content": (not wrong, "USA base game: " + (wrong or "%d files read to the end, program, content and metadata included" % base["files"]) +
                                (". The update is v304 with the expected program" if known else ". The update is NOT the expected one"))}
    results["base-content"] = (results["base-content"][0] and bool(known), results["base-content"][1])
    dlc, wanted = title(titles, "dlc")
    wrong = identity(dlc, wanted)
    packs = {k: v for k, v in dlc["entries"].items() if k.startswith("content/") and k.endswith("/")} if dlc else {}
    if not wrong and not packs:
        wrong = "no packs in it"
    results["dlc-content"] = (not wrong, "USA add-on title: " + (wrong or "%d packs with %d files, all read to the end" % (len(packs), sum(v[0] for v in packs.values()))))
    return results, packs


VERSIONS = {"base": 16, "update": 304, "dlc": 96}


def metadata(root, kind):
    """Check the independent menu manifest. The update menu names the base."""
    path = root / "meta/meta.xml"
    if not base_readiness._has(root, "meta/meta.xml") or path.stat().st_size > 1 << 20:
        return False
    try:
        xml = path.read_bytes()
        if b"<!" in xml or b"\0" in xml:
            return False
        menu = ET.fromstring(xml)
        expected = {"title_id": base_readiness.TITLE_IDS["base" if kind == "update" else kind],
                    "region": "00000002", "title_version": str(VERSIONS[kind])}
        for key, value in expected.items():
            entries = menu.findall(key)
            if len(entries) != 1 or len(entries[0]) or (entries[0].text or "").upper() != value:
                return False
        return menu.tag == "menu"
    except (ET.ParseError, ValueError, LookupError):
        return False


def manifest(root):
    """Exactly the three mounted trees. Reject links, collisions and unsupported sizes."""
    entries = {}

    def walk(path, prefix, depth):
        if depth > 32 or not base_readiness._plain(path, True):
            raise ValueError("invalid directory")
        with os.scandir(path) as children:
            for child in children:
                name = child.name.lower()
                if not prefix and name not in ("code", "content", "meta"):
                    continue
                key = prefix + name
                if key in entries or ":" in name or "\\" in name or len(entries) >= 1000000:
                    raise ValueError("ambiguous or invalid file tree")
                file = Path(child.path)
                info = file.lstat()
                if getattr(info, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT:
                    raise ValueError("unsupported reparse point")
                if stat.S_ISDIR(info.st_mode):
                    entries[key] = None
                    walk(file, key + "/", depth+1)
                elif prefix and stat.S_ISREG(info.st_mode) and info.st_size <= 0xffffffff:
                    entries[key] = (file, info.st_size, info.st_mtime_ns, info.st_dev, info.st_ino)
                else:
                    raise ValueError("unsupported entry")
    walk(root, "", 0)
    return entries


def whole(file, size, modified, device, inode):
    with file.open("rb") as stream:
        total = 0
        while total < size:
            block = stream.read(min(1 << 20, size-total))
            if not block:
                return False
            total += len(block)
        if stream.read(1):
            return False
        info = os.fstat(stream.fileno())
        return (info.st_size, info.st_mtime_ns, info.st_dev, info.st_ino) == (size, modified, device, inode)


def inventory(root, kind):
    """No title overlay. A patch cannot fill a missing base file."""
    wanted, version = base_readiness.TITLE_IDS[kind], VERSIONS[kind]
    t = dict(folder=root.name, title_id=wanted, version=version, whole_tree=False, unreadable=0,
             files=0, bytes=0, bytes_read=0, folders=0, first_unreadable=[], entries={}, parts={}, manifest={})
    try:
        before = manifest(root)
        t["app_matches"] = base_readiness._title(root) == (wanted, version)
        t["metadata_matches"] = metadata(root, kind)
        t["missing"] = base_readiness.missing_entries(root, kind)
        t["resource_in_archives"] = (kind == "base" and "content/resource" not in before
                                     and "content/resource" not in t["missing"])
        if kind == "update":
            for name in base_readiness.ARCHIVES:
                if base_readiness._layer_entry(root, "content/" + name) is False:
                    t["missing"].append("content/" + name)
        if kind == "base" and not t["resource_in_archives"] and "content/resource" not in t["missing"]:
            with (root / "content/resource").open("rb") as stream:
                if os.fstat(stream.fileno()).st_size <= 0x80 or stream.read(2) != b"RF":
                    t["missing"].append("content/resource")
        for key, entry in before.items():
            if entry is None:
                t["folders"] += 1
                continue
            size = entry[1]
            t["files"] += 1
            t["bytes"] += size
            t["manifest"][key] = size
            parts = key.split("/", 2)
            name = "/".join(parts[:2]) + ("/" if len(parts) == 3 else "")
            for group, sub in (("parts", parts[0]), ("entries", name)):
                item = t[group].setdefault(sub, [0, 0])
                item[0] += 1
                item[1] += size
            try:
                read = whole(*entry)
            except OSError:
                read = False
            if read:
                t["bytes_read"] += size
            else:
                t["unreadable"] += 1
                if len(t["first_unreadable"]) < 20:
                    t["first_unreadable"].append(key)
        # An empty directory is not evidence of a pack, media or patch payload.
        for folder in base_readiness.EXPECTED[kind]:
            if folder.endswith("/") and not any(v and k.startswith(folder) for k, v in t["manifest"].items()):
                if folder not in t["missing"]:
                    t["missing"].append(folder)
        if kind != "dlc":
            digest = program(root / "code/cross_f.rpx") if "code/cross_f.rpx" not in t["missing"] else None
            t["program_sha1"] = digest
            t["program_matches"] = bool(digest) if kind == "base" else digest == check_smash4_dump.KNOWN
        t["whole_tree"] = before == manifest(root)
    except (OSError, ValueError):
        t["invalid_tree"] = True
    t["passed"] = bool(t["whole_tree"] and t["app_matches"] and t["metadata_matches"] and not t["missing"]
                       and t["files"] and not t["unreadable"] and t["bytes"] == t["bytes_read"]
                       and (kind == "dlc" or t["program_matches"]))
    return t


def extracted(game):
    if not base_readiness._plain(game, True):
        raise RuntimeError("expected a regular extracted title parent")
    found = {kind: [] for kind in VERSIONS}
    paths = [game] if base_readiness._title(game) else list(game.iterdir())
    for root in paths:
        identity = base_readiness._title(root)
        if identity:
            for kind, title_id in base_readiness.TITLE_IDS.items():
                if identity[0][:8] == title_id[:8]:
                    found[kind].append((root, identity))
    titles = {}
    for kind, rows in found.items():
        if len(rows) == 1 and rows[0][1] == (base_readiness.TITLE_IDS[kind], VERSIONS[kind]):
            titles[kind] = inventory(rows[0][0], kind)
    base, update, dlc = (titles.get(k, {}) for k in ("base", "update", "dlc"))
    packs = {k: v for k, v in dlc.get("entries", {}).items() if re.fullmatch(r"content/[0-9a-f]{4}/", k) and v[1]}
    valid = bool(base.get("passed") and update.get("passed"))
    results = {
        "base-content": (valid, "USA base v16 and update v304: " +
                         ("%d files read to the end, programs, content and metadata included" %
                          (base["files"] + update["files"]) if valid else "missing, ambiguous or invalid title or files")),
        "dlc-content": (bool(dlc.get("passed") and packs), "USA add-on v96: " +
                        ("%d packs, %d files read to the end" % (len(packs), dlc["files"])
                         if dlc.get("passed") and packs else "missing, ambiguous or invalid title or packs")),
    }
    return results, dict(layout="extracted", titles=list(titles.values()), dlc_packs=packs,
                         candidates={k: len(v) for k, v in found.items()})


def judge_rules(sources, stats):
    """The value from the disc's four bytes against the converted ones."""
    if len(sources) != 7 or any(len(s["bytes"]) != 8 for s in sources):
        return False, "shared values: not all seven are on the disc"
    if stats is None:
        return False, "shared values: seven found with their places. Give --stats to compare them"
    ours = stats.get("rules", {})
    off = [s["rule"] for s in sources if ours.get(s["rule"]) != round(struct.unpack(">f", bytes.fromhex(s["bytes"]))[0], 6)]
    return not off and len(ours) == 7, "shared values: %d of 7 equal the disc, each with its place on record" % (7 - len(off))


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--game", type=Path)
    ap.add_argument("--melee", type=Path)
    ap.add_argument("--stats", type=Path, help="the converted values, made by tools/melee_stats.py")
    ap.add_argument("--folder", type=Path, default=FOLDER, help=argparse.SUPPRESS)
    args = ap.parse_args(argv)
    if not args.game and not args.melee:
        ap.error("give --game, --melee or both")
    folder = args.folder
    if folder == FOLDER and subprocess.run(["git", "check-ignore", "-q", str(folder)], cwd=ROOT).returncode:
        print("git does not ignore %s: nothing private may be written there" % folder.name)
        return 2
    folder.mkdir(parents=True, exist_ok=True)
    (folder / "record.json").unlink(missing_ok=True)     # an answer from before must not pass for this one
    record, results = {}, {}
    try:
        if args.game and args.game.is_dir():
            results, record = extracted(args.game)
        elif args.game:
            if not args.game.is_file():
                raise RuntimeError("--game must be a .wua or extracted title parent")
            programs = folder / "programs"
            programs.mkdir(exist_ok=True)
            for old in programs.glob("*.rpx"):
                old.unlink()
            r = subprocess.run([str(build(folder)), str(args.game), str(programs)], capture_output=True)
            if not r.stdout:
                raise RuntimeError(r.stderr.decode("utf-8", "replace").strip() or "the reader stopped with %d" % r.returncode)
            titles = json.loads(r.stdout.decode("utf-8", "replace"))["titles"]
            results, packs = judge_game(titles, programs)
            record["titles"], record["dlc_packs"] = titles, packs
        if args.melee:
            sources = melee_stats.rule_sources(args.melee)
            stats = json.loads(args.stats.read_text("utf-8")) if args.stats else None
            results["global-rules"] = judge_rules(sources, stats)
            record["global_rules"] = sources
    except SystemExit as e:                              # the disc tool says why
        print("STOPPED: %s" % e)
        return 2
    except (RuntimeError, OSError, ValueError, struct.error, LookupError) as e:
        print("STOPPED: %s" % e)
        return 2
    record["results"] = {k: {"passed": ok, "said": text} for k, (ok, text) in results.items()}
    (folder / "record.json").write_text(json.dumps(record, indent=1), encoding="utf-8")
    for name, (ok, text) in results.items():
        print("%s %s: %s" % ("PASS" if ok else "NOT YET", name, text))
    print("The private record is in %s. Do not send that file." % (folder.relative_to(ROOT) / "record.json" if folder.is_relative_to(ROOT) else "record.json"))
    return 0 if all(ok for ok, _ in results.values()) else 1


if __name__ == "__main__":
    sys.exit(main())
