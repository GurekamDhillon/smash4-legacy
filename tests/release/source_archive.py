"""Build or verify a local source review ZIP for an exact Git commit.

No working-tree files are packaged. Excludes the website, original artwork,
private captures, platform builds and optional preview controls. This is not
an installer, proof of licensing, or authorization to distribute.
"""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
import contextlib
import hashlib
import io
import json
from pathlib import Path, PurePosixPath
import re
import subprocess
import sys
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import test_no_game_files as audit


TOP = {"README.md", "CREDITS.md", "LICENSE", "CMakeLists.txt", "Smash4Legacy.pyw",
       ".gitignore", ".gitattributes"}
# Reviewed Git texts. A different license or a change to an upstream
# notice needs fresh review before updating the corresponding digest.
NOTICES = {
    "LICENSE": "3972dc9744f6499f0f9b2dbf76696f2ae7ad8af9b23dde66d6af86c9dfb36986",
    "third_party/vulkan/LICENSE.txt": "cfc7749b96f63bd31c3c42b5c471bf756814053e847c10f3eb003417bc523d30",
    "third_party/zstd/LICENSE": "7055266497633c9025b777c78eb7235af13922117480ed5c674677adc381c9d8",
    "tests/oracle/LICENSE-smash4pc.txt": "3b3d03cea2d1aa6bd1450c2a10d598c2f6b09482eb6434dbf6cf42f86bf17127",
}
REQUIRED = TOP.union(NOTICES)
DOCUMENTS = {"CREDITS.md", "LICENSE"}
TREES = {"game", "host", "launcher", "net", "recomp", "runtime", "sourceport",
         "tests", "third_party", "tools", "docs"}
SUFFIXES = {".py", ".md", ".cpp", ".h", ".c", ".S", ".bat", ".sh", ".ps1"}
SPECIAL = {"docs/mechanics.tsv", "runtime/ppc/ppc_estimates.inc",
           "tests/gfx/uhd630-psq.cmake",
           "tests/oracle/PowerPC.h.in", "tests/program/link.ld",
           "tests/oracle/LICENSE-smash4pc.txt", "tests/session/CMakeLists.txt",
           "tests/windows/CMakeLists.txt", "third_party/vulkan/LICENSE.txt",
           "third_party/zstd/LICENSE"}
SKIP = ("tracker/", "mod/", "tools/native-preview/", "tools/check_game/page/")
SKIP_FILES = ("AGENTS.md", "CLAUDE.md", "tools/presentation/recolors.json")


def select(name, seen):
    parts = name.split("/")
    if any(not re.fullmatch(r"[a-zA-Z0-9_.+-]+", p) or p.endswith(".")
           or re.fullmatch(r"CON|PRN|AUX|NUL|(?:COM|LPT)[0-9]", p.split(".")[0].upper())
           for p in parts):
        raise ValueError("non-portable archive name")
    if name.casefold() in seen:
        raise ValueError("duplicate archive entry")
    seen.add(name.casefold())
    if name in TOP or name in SPECIAL:
        return True
    if name.startswith(SKIP) or name in SKIP_FILES:
        return False
    if (parts[0] not in TREES or PurePosixPath(name).suffix not in SUFFIXES
            or any(p.startswith(".") or p.casefold() in {"private", "generated", "build"} for p in parts)
            or audit.PATCH_FILE.search(name.lower())):
        raise ValueError("unreviewed archive path")
    return True


def source(data, name=None):
    if len(data) > audit.MAX_BYTES or b"\0" in data or audit.derived(data):
        raise ValueError("binary or derived input")
    data.decode("utf8")
    # Check the bytes selected from Git before creating the ZIP. A
    # nonempty fragment can still retain the license name and copyright.
    if name in NOTICES and hashlib.sha256(data.replace(b"\r\n", b"\n")).hexdigest() != NOTICES[name]:
        raise ValueError("changed archived notice: " + name)
    if name == "CREDITS.md" and any(b"](" + p.encode("ascii") + b")" not in data for p in NOTICES):
        raise ValueError("missing archived notice link")
    if re.search(rb"(?im)^[ \t]*(?:\xef\xbb\xbf)?[ \t]*(?:-----BEGIN (?:[A-Z ]+ )?PRIVATE KEY-----|"
                 rb'(?:@?set[ \t]+"?|export[ \t]+|\$env:)?'
                 rb"(?:GH_TOKEN|GITHUB_TOKEN|DISCORD_TOKEN|CLOUDFLARE_API_TOKEN)[ \t]*=[ \t]*[^\s$]+)", data):
        raise ValueError("unreviewed account material")
    return data


def entries(revision):
    seen = set()
    records = audit.git("ls-tree", "-rz", revision, "--").split(b"\0")
    with subprocess.Popen(["git", "-C", str(audit.ROOT), "cat-file", "--batch"],
                          stdin=subprocess.PIPE, stdout=subprocess.PIPE) as proc:
        try:
            for record in records:
                if not record:
                    continue
                fields, raw = record.split(b"\t", 1)
                mode, kind, oid = fields.split()
                if mode not in (b"100644", b"100755") or kind != b"blob":
                    raise ValueError("non-file object")
                name = raw.decode("utf8")
                if select(name, seen):
                    data = audit.read_object(proc, oid, kind, name)
                    yield name, int(mode, 8), source(data, name)
            proc.stdin.close()
            if proc.wait():
                raise ValueError("Git object read failed")
        finally:
            if proc.poll() is None:
                proc.kill()


def build(revision, files):
    output = io.BytesIO()
    with zipfile.ZipFile(output, "w", compression=zipfile.ZIP_STORED) as archive:
        archive.comment = revision.encode("ascii")
        for name, mode, data in files:
            info = zipfile.ZipInfo("source/" + name)
            info.create_system = 3
            info.external_attr = mode << 16
            archive.writestr(info, data)
    return output.getvalue()


class NoticeMismatch(ValueError):
    """The candidate dropped or altered an archived notice."""


def matches_notice(reference, candidate):
    """Accept line-ending conversion and a separate, nonempty release appendix."""
    reference = reference.replace(b"\r\n", b"\n").rstrip(b"\n")
    candidate = candidate.replace(b"\r\n", b"\n").rstrip(b"\n")
    if not reference.strip() or b"\0" in candidate or b"\r" in candidate:
        return False
    if candidate == reference:
        return True
    prefix = reference + b"\n\n"
    return candidate.startswith(prefix) and bool(candidate[len(prefix):].decode("utf8").strip())


def verify(path, expected, *, documents=None):
    # Match the complete byte stream, including metadata and any trailing data.
    if path.is_symlink() or not path.is_file() or path.stat().st_size != len(expected):
        raise ValueError("not the expected regular archive")
    with path.open("rb") as stream:
        if stream.read(len(expected) + 1) != expected:
            raise ValueError("archive differs from reviewed tree")
    with zipfile.ZipFile(io.BytesIO(expected)) as archive:
        if archive.testzip() or not {"source/" + p for p in REQUIRED}.issubset(archive.namelist()):
            raise ValueError("incomplete archive")
        if any(not archive.read("source/" + p).strip() for p in REQUIRED - TOP | DOCUMENTS):
            raise ValueError("empty archived notice")
        # Use the same bytes just verified against Git, not a second read
        # from the working tree or from a candidate-supplied ZIP.
        if documents is not None:
            if documents.keys() != DOCUMENTS:
                raise NoticeMismatch("missing candidate notice")
            for name in DOCUMENTS:
                if not matches_notice(archive.read("source/" + name), documents[name]):
                    raise NoticeMismatch(name)
        return len(archive.infolist())


def review(rev, *, create=False, quiet=True, documents=None):
    """Verify against Git independently of any claim in a candidate folder."""
    if not re.fullmatch("[0-9a-f]{40}", rev) or audit.git("rev-parse", "HEAD").decode().strip() != rev:
        raise ValueError("expected full current commit ID")
    target = audit.ROOT / "private" / ("source-" + rev + ".zip")
    if target.parent.resolve() != target.parent or audit.not_ignored([target.relative_to(audit.ROOT).as_posix()]):
        raise ValueError("expected an ignored private folder")
    # audit.py emits one JSON result. Keep the local scanner's paths and
    # human-readable progress out of that stream, including on failure.
    with contextlib.redirect_stdout(io.StringIO()) if quiet else contextlib.nullcontext():
        if audit.scan():
            raise ValueError("history audit failed")
    data = build(rev, entries(rev))
    if create:
        target.parent.mkdir(exist_ok=True)
        with target.open("xb") as stream:
            stream.write(data)
    count = verify(target, data, documents=documents)
    if audit.git("rev-parse", "HEAD").decode().strip() != rev:
        raise ValueError("revision changed during verification")
    return dict(schema="s4-source-review-1", scope="source-subset", revision=rev,
                files=count, bytes=len(data), sha256=hashlib.sha256(data).hexdigest(),
                excluded=[*SKIP, *SKIP_FILES])


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("revision")
    parser.add_argument("--create", action="store_true")
    parser.add_argument("--receipt", action="store_true",
                        help="emit private JSON for reviews.json checks.source_audit.archive")
    args = parser.parse_args(argv)
    result = review(args.revision, create=args.create, quiet=args.receipt)
    if args.receipt:
        print(json.dumps(result, sort_keys=True))
    else:
        print("Local source review only", args.revision, result["files"], "files", result["sha256"])


if __name__ == "__main__":
    main()
