"""Add the SHA-256 column to an older parts.txt, from files that are still the ones roster.json recorded.

    python tools/presentation/upgrade_parts.py --manifest private/full/roster.json

The list is beside the manifest, and so is review/ unless --content says otherwise. Slots, kinds and their order stay. It is
written only if every file, the old list and the manifest agree, and is left as it was otherwise. Running it again changes nothing.
Prints counts only. --details adds the fighter and slot of each finding: keep that output private.
Exit 0 means the list has its digests, 1 findings, 2 an input that cannot be used. See docs/presentation/HOST.md.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
import collections
import hashlib
import json
from pathlib import Path
import sys

from recolor import publish
from dump import Invalid as Refused
import roster
from roster import Invalid, audit, need

NAME = "s4-parts-1"
STORED = {"costume": "costume.zip", "portrait": "portrait.zip", "stock": "stock.nut"}      # as the menus look for them
PART = dict(roster.KINDS)


def read(data):
    """The rows, all with four columns or all with five."""
    try:
        lines = data.decode("utf-8").replace("\r\n", "\n").split("\n")
    except UnicodeDecodeError:
        raise Invalid("parts.txt", "not text") from None
    need(lines.pop() == "" and lines[:1] == [NAME] and len(lines) > 1, "parts.txt", "damaged or empty")
    rows = [tuple(line.split("\t")) for line in lines[1:]]
    need({len(row) for row in rows} in ({4}, {5}), "parts.txt", "damaged, or only partly upgraded")
    need(all(row[2] in PART for row in rows), "parts.txt", "unknown kind")
    return rows


def stored(content, code, slot, part):
    """The digest of the file the menus would load. Nothing if it is missing, empty or a link."""
    try:
        path = content
        for step in ("fighters", code, slot):
            path = path / step
            audit.check_file(path, slot, folder=True)
        path = path / STORED[part]
        audit.check_file(path, slot)
        with path.open("rb") as stream:
            return hashlib.file_digest(stream, "sha256").hexdigest()
    except (Invalid, OSError):
        return None


def check(doc, rows, content):
    """The rows with their digests, and what is wrong. A digest is never taken from a file alone: that would bless a wrong one."""
    findings, done, digests = [], [], {}
    kinds = collections.defaultdict(collections.Counter)
    for code, slot, kind, *_ in rows:
        kinds[code, slot][kind] += 1
    for (code, slot), found in kinds.items():
        findings += [("duplicate", f"{code}/{slot}/{kind}", "more than one row") for kind, n in found.items() if n > 1]
        findings += [("missing", f"{code}/{slot}/{kind}", "no row") for kind in PART if kind not in found]
    for code, slot, kind, made, *old in rows:
        where, part = f"{code}/{slot}", PART[kind]
        record = doc["fighters"].get(code, {}).get("outfits", {}).get(slot, {}).get(part)
        if record is None:
            findings.append(("provenance", f"{where}/{kind}", "not in the manifest"))
            continue
        if made != where or record["for"] != where:
            findings.append(("mismatch", f"{where}/{kind}", "made for another slot"))
        if (code, slot, part) not in digests:
            digests[code, slot, part] = digest = stored(content, code, slot, part)
            if digest != record["sha256"]:
                findings.append(("changed" if digest else "missing", f"{where}/{part}", "not the file that was recorded" if digest else "no usable file"))
        if old and old != [record["sha256"]]:
            findings.append(("changed", f"{where}/{kind}", "another digest than the manifest"))
        done.append((code, slot, kind, made, record["sha256"]))
    return done, findings


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--manifest", type=Path, required=True, help="the roster.json that recolor.py --all wrote")
    parser.add_argument("--content", type=Path, help="the review folder, if it is not beside the manifest")
    parser.add_argument("--details", action="store_true", help="list each finding. Private")
    args = parser.parse_args(argv)
    path, content = args.manifest.parent / "parts.txt", args.content or args.manifest.parent / "review"
    try:
        for file in (args.manifest, path):
            audit.check_file(file, file.name)
        audit.check_file(content, "content", folder=True)
        doc = roster.manifest(args.manifest.read_bytes())
        before = path.read_bytes()
        rows = read(before)
        done, findings = check(doc, rows, content)
        new = len(rows[0]) == 4
        if new and not findings:
            need(path.read_bytes() == before, "parts.txt", "changed meanwhile")
            publish(path, roster.text(NAME, done))
    except (Invalid, Refused) as error:
        print(json.dumps({"status": "unusable", "error": str(error) if args.details else getattr(error, "problem", "refused")}, indent=2))
        return 2
    except (OSError, ValueError):
        print(json.dumps({"status": "unusable", "error": "unreadable input, or the list could not be replaced"}, indent=2))
        return 2
    result = {"status": "findings, nothing written" if findings else "upgraded" if new else "already upgraded",
              "slots": len({row[:2] for row in rows}), "rows": len(rows),
              "findings": dict(sorted(collections.Counter(kind for kind, _, _ in findings).items()))}
    if args.details:
        result["details"] = [f"{kind}: {where}: {problem}" for kind, where, problem in findings]
    print(json.dumps(result, indent=2, ensure_ascii=False))
    return int(bool(findings))


if __name__ == "__main__":
    sys.exit(main())
