"""Compare the contact-only pilot with the full-table fast descent control."""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
from hashlib import sha256
from pathlib import Path
import re

from auto_landing_cli import require, verify

TABLE = ["diagnostic Legacy landing jump windows 0 10",
         "diagnostic Legacy automatic landing requested"]
CONTACT = ["diagnostic Legacy neutral landing auto auto", TABLE[0]]


def records(raw, profile):
    lines = raw.decode("ascii").splitlines()
    require(len(lines) == 91 and lines[:3] == [*profile, "s4 frame log 1"], "profile or length")
    require(re.fullmatch(r"revision [a-f0-9]{40}", lines[3]) and
            lines[4].startswith("build ") and lines[5].startswith("platform ") and
            re.fullmatch(r"start_memory [A-F0-9]{16}", lines[6]), "missing metadata")
    require(lines[7:13] == ["script 775542E7E4D6D702", "start_time 0", "from 3253",
                            "frames 3329", "system_functions_missing 0",
                            "frame pictures memory threads drawn heard"], "route")
    require(lines[-2:] == ["restores 221 different 0", "complete"], "rollback")
    for frame, line in enumerate(lines[13:-2], 3253):
        fields = line.split()
        require(len(fields) == 6 and fields[0] == str(frame) and fields[1].isdecimal() and
                all(re.fullmatch("[0-9A-F]{16}", v) for v in fields[2:]), ("shape", frame))
        yield fields


def compare(table, contact):
    changed = 0
    for a, b in zip(records(table, TABLE), records(contact, CONTACT), strict=True):
        # The global parameter table is different by design. Never call this
        # whole-state equivalence. Each run must pass its own restore check.
        changed += a[2] != b[2]
        for i, label in ((1, "pictures"), (3, "threads"), (4, "draw"), (5, "audio")):
            require(a[i] == b[i], (label, int(a[0])))
    require(changed == 76, "expected distinct memory for each table and contact sample")


def receipt(data, mode):
    match = re.fullmatch(rb"verified " + re.escape(mode.encode("ascii")) +
                         rb" 15 branches 840 corrected steps ([1-9][0-9]*) distinct predictions\r?\n", data)
    require(match and 1 <= int(match[1]) <= 120, ("trial", mode))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("observation", type=Path)
    parser.add_argument("table", type=Path)
    parser.add_argument("contact", type=Path)
    parser.add_argument("captures", type=Path, nargs=4, help="stock, both manual, manual/auto, auto/manual")
    args = parser.parse_args()
    verify(args.observation, args.table)
    table, contact = args.table.read_bytes(), args.contact.read_bytes()
    compare(table, contact)
    print("76 matching picture counts, thread, draw and audio hashes. Memory differs on 76.")
    print("contact", sha256(contact).hexdigest())
    for mode, path in zip(("stock", "manual,manual", "manual,auto", "auto,manual"),
                          args.captures, strict=True):
        data = path.read_bytes()
        receipt(data, mode)
        print(mode, sha256(data).hexdigest())
    print("60 branches across four processes, 3360 replay steps. Headless diagnostics only.")
