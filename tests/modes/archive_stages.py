"""Run the stage contract against a private WUA through the runtime reader."""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
from contextlib import contextmanager
import ctypes as ct
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import stage_contract
from dump import Dump, need
import outfits


class Member:
    """A content-relative member. Only requested ranges cross the adapter."""
    def __init__(self, library, name):
        self.library = library
        need(library.active, "archive", "closed mount")
        self.name = name
        self.key = name.encode("utf-8")
        self.st_size = library.audit_size(self.key)

    def __truediv__(self, name):
        return Member(self.library, f"{self.name}/{name}" if self.name else name)

    def stat(self):
        return self

    def is_file(self):
        return self.st_size >= 0

    def read_at(self, start, size):
        need(self.library.active, "archive", "closed mount")
        need(0 <= start <= self.st_size and 0 <= size <= min(self.st_size-start, 128 << 20),
             "member", "invalid or oversized range")
        buf = ct.create_string_buffer(size)
        need(self.library.audit_read(self.key, start, buf, size), "member", "read failed")
        return buf.raw

    def read_bytes(self):
        return self.read_at(0, self.st_size)


class MountedDump(Dump):
    def __init__(self, library):
        self.base = Member(library, "")
        self.patch = self.base / "patch"
        self.layers = [self.patch]
        self.region = ""
        self._load_indexes()

    @staticmethod
    def _read_range(archive, start, size):
        return archive.read_at(start, size)


@contextmanager
def mounted(reader, archive):
    lib = ct.CDLL(str(reader.resolve(strict=True)))
    lib.audit_open.argtypes = [ct.c_char_p]
    lib.audit_close.argtypes = []
    lib.audit_close.restype = None
    lib.audit_size.argtypes = [ct.c_char_p]
    lib.audit_size.restype = ct.c_int64
    lib.audit_read.argtypes = [ct.c_char_p, ct.c_uint64, ct.c_void_p, ct.c_uint32]
    need(archive.is_file() and lib.audit_open(str(archive.resolve()).encode("utf-8")),
         "archive", "cannot mount title")
    lib.active = True
    try:
        yield MountedDump(lib)
    finally:
        lib.active = False
        lib.audit_close()


def audit(program, reader, archive, scratch):
    with mounted(reader, archive) as dump:
        result = stage_contract.probe(program, dump, scratch)
        counts = outfits.outfits(dump.files)
        result["outfit_index"] = dict(fighters=len(counts), complete=sum(n for n, _ in counts.values()),
                                     missing_for_ten=sum(max(0, 10-n) for n, _ in counts.values()))
        return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("program", "reader", "archive", "scratch"):
        parser.add_argument(arg, type=Path)
    print(json.dumps(audit(**vars(parser.parse_args())), sort_keys=True))
