"""Validate and snapshot two local GameCube calibrations before launch."""
# SPDX-License-Identifier: GPL-3.0-or-later
from dataclasses import dataclass, field
import os
from pathlib import Path
import stat


_LIMIT = 1024
_INVALID = "Invalid GameCube port calibration. Choose two distinct ports with measured travel."


def _row(line: bytes) -> tuple[int, ...]:
    # Match play::cube_config's unsigned from_chars fields, including leading
    # zeroes. Decimal signs, Unicode digits and Python number syntax are invalid.
    fields = line.split()
    if len(line) > 256 or len(fields) != 17 or not all(token.isdigit() for token in fields):
        raise ValueError(_INVALID)
    row = tuple(map(int, fields))
    centers = row[1:7]
    if (not 1 <= row[0] <= 4 or any(c > 255 for c in centers)
            or any(not 1 <= d <= c for d, c in zip(row[7:11], centers[:4]))
            or any(not 1 <= d <= 255 - c for d, c in zip(row[11:], centers))):
        raise ValueError(_INVALID)
    return row


@dataclass(frozen=True, slots=True)
class PortPair:
    """Physical ports in seat order and the corresponding canonical file."""
    ports: tuple[int, int] = field(init=False)
    contents: bytes = field(repr=False)

    @classmethod
    def read(cls, path: Path) -> "PortPair":
        try:
            path = Path(path)
            if not path.is_file():
                raise ValueError(_INVALID)
            with path.open("rb", buffering=0) as stream:
                info = os.fstat(stream.fileno())
                if not stat.S_ISREG(info.st_mode) or not 0 < info.st_size <= _LIMIT:
                    raise ValueError(_INVALID)
                data = stream.read(_LIMIT + 1)
        except (OSError, TypeError, ValueError):
            raise ValueError(_INVALID) from None
        if len(data) != info.st_size:
            raise ValueError(_INVALID)
        return cls(data)

    def __post_init__(self):
        data = self.contents
        if type(data) is not bytes or len(data) > _LIMIT:
            raise ValueError(_INVALID)
        # The Windows player's text stream translates CRLF before getline.
        # Other ASCII whitespace separates fields but cannot start a new row.
        lines = data.replace(b"\r\n", b"\n").split(b"\n", 2)
        if len(lines) < 2 or (len(lines) == 3 and lines[2].strip()):
            raise ValueError(_INVALID)
        first, second = _row(lines[0]), _row(lines[1])
        if first[0] == second[0]:
            raise ValueError(_INVALID)
        contents = "".join(" ".join(map(str, row)) + "\n" for row in (first, second))
        object.__setattr__(self, "ports", (first[0], second[0]))
        object.__setattr__(self, "contents", contents.encode("ascii"))
