"""Read the optional two-seat totals from a private local player log."""
# SPDX-License-Identifier: GPL-3.0-or-later
import re

SEAT = re.compile(rb"GC seat ([12]) port ([1-4]) fresh ([0-9]{1,20}) "
                  rb"low ([0-3][0-9A-F]) high ([0-3][0-9A-F]) reconnected ([01])")
BOTH = re.compile(rb"GC simultaneous button samples ([0-9]{1,20})")
AXES = ("LX", "LY", "CX", "CY", "L", "R")


def summary(path):
    """Show missing observations without echoing other log lines or file paths."""
    with path.open("rb") as stream:
        stream.seek(max(0, stream.seek(0, 2) - 16384))
        tail = stream.read(16384)
        lines = tail.splitlines()
    indices = [i for i, line in enumerate(lines) if line.startswith(b"GC ")]
    if len(indices) != 3 or indices != list(range(indices[0], indices[0] + 3)):
        raise ValueError("Missing or repeated GameCube report")
    first, second, end = (lines[i] for i in indices)
    pair = BOTH.fullmatch(end)
    if not pair or (indices[-1] == len(lines) - 1 and not tail.endswith(b"\n")):
        raise ValueError("Incomplete GameCube report")
    together = int(pair[1])
    ports = set()
    output = []
    for expected, line in enumerate((first, second), 1):
        found = SEAT.fullmatch(line)
        if not found:
            raise ValueError("Invalid GameCube seat")
        seat, port, fresh = map(int, found.groups()[:3])
        low, high = int(found[4], 16), int(found[5], 16)
        returned = int(found[6])
        if (seat != expected or port in ports or not together <= fresh < 2**64
                or (fresh == 0 and (low or high)) or (fresh < 2 and low & high)
                or (returned and (fresh < 3 or together == fresh))):
            raise ValueError("Inconsistent GameCube report")
        ports.add(port)
        missing = [name + side for name, bit in zip(AXES, (1, 2, 4, 8, 16, 32))
                   for mask, side in ((low, "-"), (high, "+")) if not mask & bit]
        travel = "missing " + ", ".join(missing) if missing else "full travel observed"
        reconnect = "reconnect observed" if returned else "reconnect unconfirmed"
        output.append(f"P{seat} port {port}, {fresh} fresh samples, {travel}, {reconnect}.")
    return " ".join(output) + f" Simultaneous button samples {together}."
