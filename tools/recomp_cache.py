"""Content checks for the private RPX-to-C++ step. Never caches compilation or replay.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import hashlib
import json
import stat
import sys

RECEIPT = ".s4-recomp-v1"
VERSION = b"s4-recomp-v1\n"


class Unsafe(Exception):
    pass


def digest(path):
    h = hashlib.sha256()
    with path.open("rb") as f:
        for block in iter(lambda: f.read(1024 * 1024), b""):
            h.update(block)
    return h.hexdigest()


def fingerprint(obj):
    return hashlib.sha256(json.dumps(obj, sort_keys=True, separators=(",", ":")).encode()).hexdigest().encode("ascii")


def inputs(scripts, source, settings):
    files = {p.relative_to(scripts).as_posix(): digest(p) for p in scripts.rglob("*.py")}
    if not {"recomp.py", "rpx.py", "emit.py", "functions.py", "gekko.py"} <= files.keys():
        raise Unsafe("incomplete recompiler sources")
    return fingerprint({"program": digest(source), "generator": files, "settings": settings,
                        "python": [sys.implementation.name, sys.version, sys.platform]})


def inventory(folder):
    """The generator may overwrite or remove its own outputs. Never follow links."""
    if not folder.exists():
        return set()
    names = set()
    for p in folder.iterdir():
        st = p.lstat()
        if (not stat.S_ISREG(st.st_mode) or st.st_nlink != 1 or
                getattr(st, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT):
            raise Unsafe("generated output contains a link or non-file, use a separate --folder")
        if p.name != RECEIPT:
            names.add(p.name)
    return names


def outputs(folder, names, sha1):
    """Only cache a complete successful report with the exact generator file set."""
    if (folder / "report.json").stat().st_size > 16 << 20 or (folder / "sources.txt").stat().st_size > 4 << 20:
        return None
    report = (folder / "report.json").read_bytes()
    listing = (folder / "sources.txt").read_bytes()
    facts = json.loads(report)
    if not isinstance(facts, dict) or facts.get("sha1") != sha1:
        return None
    if any(type(facts.get(k)) is not int or facts[k] < 1 for k in ("files", "functions", "instructions")):
        return None
    if any(facts.get(k) != [] for k in ("undecodable_instructions", "bad_symbols", "branches_to_unknown_code")):
        return None
    sources = listing.decode("ascii").splitlines()
    # Reconstruct the only list this generator emits before opening any path
    # from sources.txt. No arbitrary CMake paths or duplicate entries.
    code = sum(s.startswith("code_") for s in sources)
    tables = sum(s.startswith("table_") for s in sources)
    expected = ([f"code_{i:04d}.cpp" for i in range(code)] +
                [f"table_{i:03d}.cpp" for i in range(tables)] + ["game.cpp"])
    if (not code or not tables or sources != expected or len(sources) != facts["files"] or
            names != set(expected) | {"image.bin", "game.h", "report.json", "sources.txt"}):
        return None
    with (folder / "image.bin").open("rb") as f:
        if f.read(4) != b"S4IM":
            return None
    files = {"sources.txt": hashlib.sha256(listing).hexdigest(), "report.json": hashlib.sha256(report).hexdigest()}
    for name in [*expected, "image.bin", "game.h"]:
        path = folder / name
        if not path.stat().st_size:
            return None
        files[name] = digest(path)
    return fingerprint(files), facts


class Generation:
    def __init__(self, scripts, source, folder, settings, sha1):
        self.folder = folder
        self.receipt = folder / RECEIPT
        self.args = scripts, source, tuple(settings)
        self.sha1 = sha1
        self.prefix = VERSION + inputs(*self.args) + b"\n"
        self.names = inventory(folder)
        self.pending = None

    def lookup(self):
        try:
            if not self.receipt.exists() or self.receipt.stat().st_size != len(self.prefix) + 65:
                return None
            receipt = self.receipt.read_bytes()
            if not receipt.startswith(self.prefix):
                return None
            proof = outputs(self.folder, self.names, self.sha1)
            if proof and receipt == self.prefix + proof[0] + b"\n":
                self.check_inputs()
                return proof[1]
        except (OSError, ValueError, RecursionError):
            pass  # damaged or incomplete generated output must be regenerated
        return None

    def check_inputs(self):
        if self.prefix != VERSION + inputs(*self.args) + b"\n":
            raise Unsafe("program or generator changed during the recompiler step")

    def invalidate(self):
        # An aborted regeneration must not leave an earlier success marker.
        if self.receipt.exists():
            self.receipt.write_bytes(b"")

    def capture(self):
        # Record exactly what the successful generator produced, before
        # compiling. Never endorse later edits made while the build runs.
        self.check_inputs()
        try:
            proof = outputs(self.folder, inventory(self.folder), self.sha1)
            if proof:
                self.pending = self.prefix + proof[0] + b"\n"
        except (OSError, ValueError, RecursionError):
            pass

    def publish(self):
        # A torn write fails the exact prefix, size and digest checks.
        if self.pending:
            inventory(self.folder)
            self.receipt.write_bytes(self.pending)
