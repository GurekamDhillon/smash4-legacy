"""Read-only Task 12 evidence audit. A clean report never authorizes publication.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import stat
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / "tools"), str(ROOT / "tests/rollback")]
from melee_stats import FILES
import verify as replay
import shootout
import crossplay
import source_archive

VETERANS = frozenset(FILES.values())
PILOTS = {FILES[n] for n in ("Fox", "Falco", "Marth", "Sheik", "Captain Falcon", "Mario")}
LABELS = {"windows-x64": "windows x86-64", "linux-x64": "linux x86-64",
          "mac-arm64": "macos arm64", "ios-arm64": "ios arm64"}
PLATFORMS = set(LABELS)
PARTS = ("costume", "portrait", "stock")
GEOMETRY = ("collision", "camera", "blast")
REVIEWS = {"credits", "licenses", "source_audit", "integration", "presentation"}
RESERVED = re.compile(r"con|prn|aux|nul|com[0-9]|lpt[0-9]", re.I)


class Invalid(Exception):
    def __init__(self, where, problem):
        super().__init__(f"{where} — {problem}")
        self.problem = problem


def need(condition, where, problem):
    if not condition:
        raise Invalid(where, problem)


def exact(value, expected, where):
    need(type(value) is dict and value.keys() == set(expected), where, "missing or unexpected keys")


def ids(value, where):
    need(type(value) is list and value, where, "expected a nonempty ID list")
    need(all(type(k) is str and re.fullmatch("[A-Za-z0-9_-]{1,48}", k)
             and not RESERVED.fullmatch(k) for k in value), where, "invalid ID")
    need(len({s.casefold() for s in value}) == len(value), where, "duplicate ID")
    return set(value)


def mapping(value, where):
    need(type(value) is dict, where, "expected an ID map")
    return ids(list(value), where)


def text(value):
    return type(value) is str and bool(value.strip())


def count(value, minimum=1):
    return type(value) is int and value >= minimum


def zero(value):
    return type(value) is int and value == 0


def check_file(path, where, *, folder=False):
    # Check every directory component before opening any descendant.
    try:
        attrs = path.lstat()
    except OSError:
        raise Invalid(where, "missing or inaccessible file or directory") from None
    valid = stat.S_ISDIR if folder else stat.S_ISREG
    need(valid(attrs.st_mode) and not (getattr(attrs, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT),
         where, "expected local regular paths without links")
    if not folder:
        need(attrs.st_size > 0, where, "empty file")


def strict(data, where):
    def unique(items):
        result = dict(items)
        need(len(items) == len(result), where, "duplicate JSON field")
        return result

    def nonfinite(_):
        raise Invalid(where, "non-finite number")

    try:
        return json.loads(data.decode("utf-8"), object_pairs_hook=unique, parse_constant=nonfinite)
    except (ValueError, RecursionError):
        raise Invalid(where, "invalid UTF-8 JSON") from None


def catalog(data):
    doc = strict(data, "catalog")
    exact(doc, ("schema", "fighters", "stages", "targets", "regressions"), "catalog")
    need(doc["schema"] == "s4-catalog-1", "catalog", "wrong catalog version")
    fighters = mapping(doc["fighters"], "fighters")
    need(len(VETERANS) == 23 and len(PILOTS) == 6 and VETERANS < fighters,
         "fighters", "catalog must cover all 23 veterans and the newcomer roster")
    for code, row in doc["fighters"].items():
        exact(row, ("costumes", "moves"), code)
        need(len(ids(row["costumes"], code)) >= 10, code, "fewer than ten costume slots")
        ids(row["moves"], code)
    mapping(doc["stages"], "stages")
    for code, alts in doc["stages"].items():
        if alts != []:
            ids(alts, code)
            need(all(a.casefold() != "legal" for a in alts), code, "reserved alternate ID")
    need(any(doc["stages"].values()), "stages", "no alternate stages to compare")
    need(ids(doc["targets"], "targets") <= PLATFORMS, "targets", "unknown target")
    ids(doc["regressions"], "regressions")
    return doc


def children(parent, names, where):
    check_file(parent, where, folder=True)
    actual = {child.name: child for child in parent.iterdir()}
    missing = sorted(set(names) - actual.keys())
    if missing:
        raise Invalid(where + "/" + missing[0], "missing catalog item")
    need(actual.keys() == set(names), where, "extra item outside catalog")
    return actual


def content(root, doc):
    """Hash actual files in stable path order. Keep raw hashes in memory only."""
    digest = hashlib.sha256()
    seen = set()
    counts = {"costumes": 0, "alternates": 0}
    for family, parts in (("fighters", PARTS), ("stages", GEOMETRY)):
        entries = children(root / family, doc[family], family)
        for code in sorted(entries):
            row = doc[family][code]
            slots = sorted(row["costumes"]) if family == "fighters" else ["legal", *sorted(row)]
            base = family + "/" + code
            leaves = children(entries[code], slots, base)
            for slot in slots:
                where = base + "/" + slot
                check_file(leaves[slot], where, folder=True)
                files = list(leaves[slot].iterdir())
                need(len(files) == len(parts) and {p.stem for p in files} == set(parts)
                     and all(re.fullmatch(r"\.[a-zA-Z0-9]{1,16}", p.suffix) for p in files),
                     where, "missing or ambiguous component")
                hashes = {}
                for path in sorted(files, key=lambda p: p.name):
                    label = where + "/" + path.name
                    check_file(path, label)
                    with path.open("rb") as stream:
                        value = hashlib.file_digest(stream, "sha256").digest()
                    digest.update(label.encode("ascii") + b"\0" + value)
                    hashes[path.stem] = value
                    if family == "fighters":
                        need(value not in seen, label, "duplicate costume, portrait or icon data")
                        seen.add(value)
                if family == "fighters":
                    counts["costumes"] += 1
                elif slot == "legal":
                    reference = hashes
                else:
                    for part in GEOMETRY:
                        need(hashes[part] == reference[part], where + "/" + part, "stage geometry differs")
                    counts["alternates"] += 1
    return digest.hexdigest(), counts


def motion(report, doc, revision):
    where = "motion.json"
    exact(report, ("schema", "scope", "candidate", "fighters", "accepted"), where)
    need(report["schema"] == "s4-motion-1" and report["scope"] == "extended" and
         report["candidate"] == revision and report["accepted"] is False,
         where, "expected the complete extended comparison for this revision")
    exact(report["fighters"], doc["fighters"], where)
    total, duration = 0, None
    for code, row in report["fighters"].items():
        at = where + "/" + code
        exact(row, ("movement", "moves", "move_ids", "frames", "differences"), at)
        moves = ids(row["move_ids"], at)
        need(moves == set(doc["fighters"][code]["moves"]) and count(row["moves"]) and
             row["moves"] == len(moves), at, "move inventory mismatch")
        need(count(row["movement"]) and row["movement"] == 24 and count(row["frames"]) and
             zero(row["differences"]), at, "incomplete or mismatched comparison")
        frames, remainder = divmod(row["frames"], row["movement"] + row["moves"])
        need(not remainder and 60 <= frames <= 3600 and duration in (None, frames),
             at, "inconsistent capture duration")
        duration = frames
        total += len(moves)
    return total


def check_build(platform, build):
    # Comparing identical logs does not catch two runs of the same diagnostic
    # executable. Check the declared flags before normalizing platform labels.
    tokens = build.split()
    need(not any(t.startswith("local-jump-") for t in tokens), platform, "private jump calibration")
    local = {"local-hot-units", "local-step-math", "local-single-transfer",
             "-march=native", "-mcpu=native"}
    need(not local.intersection(tokens), platform, "host-specific CPU experiment")
    need(not {"generated-code-O0", "profiled-slices"}.intersection(tokens),
         platform, "boot or instrumented build")
    arches = [t for t in tokens if t.startswith("-march=")]
    if platform.endswith("-arm64"):
        need(not any(a.startswith("-march=x86-64") for a in arches),
             platform, "x64 target on ARM64")
    if "legacy-cpu" in tokens:
        need(platform.endswith("-x64") and arches == ["-march=x86-64"] and
             [t for t in tokens if t.startswith("-ffp-contract=")] == ["-ffp-contract=off"],
             platform, "inconsistent baseline x64 build")


def platforms(report, doc, revision):
    exact(report, PLATFORMS, "platforms.json")
    tested = 0
    for platform, row in report.items():
        need(type(row) is dict and row.get("revision") == revision, platform, "wrong platform revision")
        if row.get("status") == "untested":
            exact(row, ("status", "revision", "reason"), platform)
            need(platform not in doc["targets"] and text(row["reason"]), platform, "target has no test result")
            continue
        exact(row, ("status", "revision", "build", "scope", "runs"), platform)
        need(row["status"] == "passed" and row["scope"] == "real-match" and text(row["build"]),
             platform, "missing real-match platform evidence")
        check_build(platform, row["build"])
        exact(row["runs"], doc["regressions"], platform)
        for name, run in row["runs"].items():
            exact(run, ("frames", "differences"), platform + "/" + name)
            need(count(run["frames"]) and zero(run["differences"]), platform + "/" + name,
                 "regression failed or incomplete")
        tested += 1
    return tested


def traces(root, report, doc, revision, evidence, *, paired=None):
    """Check two native runs per row, then compare platforms frame for frame."""
    tested = sorted(k for k, v in report.items() if v["status"] == "passed")
    folders = children(root / "traces", tested, "traces")
    names = [f"{key}-{i}.txt" for key in doc["regressions"] for i in (0, 1)]
    for platform in tested:
        children(folders[platform], names, platform)
    total = 0
    for key in sorted(doc["regressions"]):
        reference = None
        for platform in tested:
            row = report[platform]
            at = platform + "/" + key
            pair = []
            for i in (0, 1):
                path = folders[platform] / f"{key}-{i}.txt"
                check_file(path, at)
                # Pin the declared duration independently of either log.
                with path.open("r", encoding="ascii") as stream:
                    stream.readline()
                    fields = {name: stream.readline().strip().partition(" ")[2] for name in replay.HEADERS}
                need(fields["from"].isdigit() and fields["start_time"].isdigit(), at, "invalid start point")
                first = int(fields["from"])
                end = first + row["runs"][key]["frames"]
                ticks = int(fields["start_time"])
                need(end <= 100000000 and ticks < 2**64, at, "invalid frame or tick range")
                try:
                    meta, rows = replay.read_trace(path, first, end, ticks)
                except replay.Failed as exc:
                    raise Invalid(at + f"/{i}", str(exc)) from None
                need(meta["revision"] == revision and meta["platform"] == LABELS[platform] and
                     meta["build"] == row["build"] and meta["build"] != "unknown",
                     at, "wrong trace build or platform")
                pair.append((meta, rows))
                canonical = json.dumps((meta, rows), separators=(",", ":"), sort_keys=True).encode("ascii")
                evidence.update(at.encode("ascii") + bytes([i]) + hashlib.sha256(canonical).digest())
            try:
                replay.compare(*pair)
                # The host labels and compiler flags differ. Keep all other metadata.
                normalized = ({**pair[0][0], "platform": "", "build": ""}, pair[0][1])
                if reference is None:
                    reference = normalized
                else:
                    replay.compare(reference, normalized)
            except replay.Failed as exc:
                raise Invalid(at, str(exc)) from None
            if paired is not None:
                # Let fixture checks inspect the exact pair included in the digest.
                paired(platform, key, *pair[0])
            total += len(pair[0][1])
    return total


def reviews(report, revision, documents):
    exact(report, ("revision", "checks", "open_defects"), "reviews.json")
    need(report["revision"] == revision and report["open_defects"] == [],
         "reviews.json", "stale review or unresolved defects")
    exact(report["checks"], REVIEWS, "reviews.json")
    for name, row in report["checks"].items():
        fields = ("checked", "failed", "record")
        exact(row, (*fields, "archive") if name == "source_audit" else fields, name)
        need(count(row["checked"]) and zero(row["failed"]) and text(row["record"]),
             name, "review incomplete or failed")
    # The full receipt is bound by the reviews.json hash in evidence_sha256.
    # A matching digest in a self-reported row alone cannot establish that
    # the archive still exists or corresponds to the current committed tree.
    claim = report["checks"]["source_audit"]["archive"]
    need(type(claim) is dict and claim.get("revision") == revision and
         count(claim.get("files")) and count(claim.get("bytes")),
         "source_audit", "incomplete or stale source archive receipt")
    try:
        verified = source_archive.review(revision, documents=documents)
    except source_archive.NoticeMismatch as exc:
        raise Invalid(str(exc), "candidate notices differ from source archive") from None
    except (OSError, ValueError, subprocess.SubprocessError):
        raise Invalid("source_audit", "source archive or history verification failed") from None
    need(claim == verified, "source_audit", "source archive receipt differs from verified ZIP")


def inspect(root, catalog_path, revision):
    need(type(revision) is str and re.fullmatch("[a-f0-9]{40}", revision) and int(revision, 16),
         "revision", "expected full commit ID")
    check_file(root, "candidate", folder=True)
    check_file(catalog_path, "catalog")
    need(not catalog_path.resolve().is_relative_to(root.resolve()), "catalog", "supply an independent catalog")
    data = catalog_path.read_bytes()
    doc = catalog(data)
    fingerprint = hashlib.sha256(data).hexdigest()
    evidence = hashlib.sha256()

    def read(name):
        check_file(root / name, name)
        raw = (root / name).read_bytes()
        evidence.update(name.encode("ascii") + b"\0" + hashlib.sha256(raw).digest())
        return raw

    total = motion(strict(read("motion.json"), "motion.json"), doc, revision)
    matrix = strict(read("platforms.json"), "platforms.json")
    tested = platforms(matrix, doc, revision)
    frames = traces(root, matrix, doc, revision, evidence)
    report = strict(read("reviews.json"), "reviews.json")
    comparison = strict(read("shootout.json"), "shootout.json")
    try:
        result = shootout.grade(comparison, revision)
    except ValueError as exc:
        raise Invalid("shootout.json", str(exc)) from None
    need(result["target_met"], "shootout.json", "PC benchmark target missed")
    platforms_run = sorted(k for k, v in matrix.items() if v["status"] == "passed")
    interop = strict(read("crossplay.json"), "crossplay.json")
    try:
        paired = crossplay.grade(interop, revision, comparison["candidate"], platforms_run)
        shootout.match_partner(comparison["controls"], interop)
    except ValueError as exc:
        raise Invalid("crossplay.json", str(exc)) from None
    documents = {}
    for name in ("CREDITS.md", "LICENSE", "NOTES.md"):
        raw = read(name)
        body = raw.decode("utf-8")
        need(text(body), name, "empty release document")
        if name in source_archive.DOCUMENTS:
            documents[name] = raw
        if name == "CREDITS.md":
            need(all(n in body for n in ("Melee Unlocked", "doldecomp/melee", "Dolphin", "Cemu")),
                 name, "missing project credits")
    reviews(report, revision, documents)
    tree, counts = content(root, doc)
    counts.update(pilots=len(PILOTS), veterans=len(VETERANS), newcomers=len(doc["fighters"]) - len(VETERANS),
                  moves=total, legal_stages=len(doc["stages"]), tested_platforms=tested,
                  untested_platforms=len(PLATFORMS) - tested, compared_frames=frames,
                  platformPairs=tested * (tested - 1) // 2, bothRoles=True, crossplay=paired)
    return counts, {"revision": revision, "catalog_sha256": fingerprint,
                    "content_sha256": tree, "evidence_sha256": evidence.hexdigest()}


def decisions(root, identity):
    name = "candidate.json"
    check_file(root / name, name)
    doc = strict((root / name).read_bytes(), name)
    exact(doc, ("schema", *identity), name)
    need(doc == {"schema": "s4-candidate-1", **identity}, name, "stale candidate or changed evidence")
    name = "decisions.json"
    check_file(root / name, name)
    records = strict((root / name).read_bytes(), name)
    exact(records, ("pilot_playtest", "release"), name)
    approved = 0
    for action, record in records.items():
        if record is None:
            continue
        exact(record, ("by", "action", "decision", "record", *identity), action)
        need(all(record[k] == v for k, v in identity.items()), action, "decision for a different candidate")
        need(record["by"] == "Hero" and record["action"] == action and
             record["decision"] == "approved" and text(record["record"]),
             action, "missing or negative manual decision")
        approved += 1
    need(approved == 2, name, "manual decisions pending")


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--catalog", type=Path, required=True)
    parser.add_argument("--candidate", type=Path, required=True)
    parser.add_argument("--revision", required=True)
    parser.add_argument("--details", action="store_true", help="include the local failing row")
    parser.add_argument("--measure", action="store_true", help="local identity only, skip approval checks")
    args = parser.parse_args(argv)
    result = {"status": "incomplete", "release_authorized": False}
    try:
        counts, identity = inspect(args.candidate, args.catalog, args.revision)
        result["counts"] = counts
        if args.measure:
            result.update(status="identity_only", identity=identity)
        else:
            try:
                live = strict(crossplay.release_bytes(), "4Glory public release feed")
                crossplay.require_current(counts["crossplay"]["version"], live)
            except ValueError as exc:
                raise Invalid("4Glory public release feed", str(exc)) from None
            decisions(args.candidate, identity)
            result.update(status="records_consistent", revision=args.revision)
    except Invalid as exc:
        result["error"] = str(exc) if args.details else exc.problem
    except (OSError, ValueError, RuntimeError):
        result["error"] = "unreadable files, links or invalid text"
    print(json.dumps(result, indent=2))
    return int(result["status"] == "incomplete")


if __name__ == "__main__":
    sys.exit(main())
