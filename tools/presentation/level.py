"""Read a Smash 4 (Wii U) level file (LVD): collision, ledges, spawns, camera and blast, as raw 32-bit values.

Layout as in lvd-rs by jam1garner and contributors (MIT). Every byte has to be accounted for, or the file is refused.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import struct
import zlib

from dump import Invalid, need


class Reader:
    def __init__(self, data, where):
        self.data, self.where, self.at = data, where, 0
        self.models = set()             # what collision, ledges, spawns and zones move along with

    def take(self, form):
        form = ">" + form
        need(self.at + struct.calcsize(form) <= len(self.data), self.where, "cut short")
        values = struct.unpack_from(form, self.data, self.at)
        self.at += struct.calcsize(form)
        return values

    def one(self, form="I"):
        return self.take(form)[0]

    def version(self, what, *known):
        version = self.one("B")
        need(version in known, self.where, f"{what} version {version} is not known")
        return version

    def list(self, item):
        self.version("list", 1)
        return [item() for _ in range(self.one())]

    def vector(self, size=2):
        self.version("vector", 1)
        return self.take(f"{size}I")

    def text(self, size):
        self.version("text", 1)
        return self.one(f"{size}s").split(b"\0")[0].decode("ascii", "replace")

    def rect(self):
        self.version("rectangle", 1)
        return self.take("4I")

    def base(self):
        """What every object starts with: the values that place it, and the model it moves along with, if it does."""
        version = self.version("object", 1, 2, 3, 4)
        self.version("name", 1), self.version("editor", 1), self.take("2I"), self.text(56)
        model, moves, values = self.text(64), 0, ()
        if version >= 2:
            values += self.vector(3)
        if version >= 3:
            moves = self.one("B")
            self.version("ID", 1)
            values += self.take("I") + self.vector(3)
        if version >= 4:
            values += self.take("I")
            values += (zlib.crc32(self.text(64).encode()),)
        if not moves:
            return 0, *values
        self.models.add(model)
        return zlib.crc32(model.encode()), *values

    def cliff(self):
        version = self.version("ledge", 1, 2, 3)
        placed = self.base() if version >= 2 else ()
        return *self.vector(), *self.take("I" if version < 3 else "2I"), *placed

    def group(self):
        version = self.version("line group", 1, 2)
        return *self.base(), *self.take("I"), zlib.crc32(self.text(64).encode()), *(self.take("6I") if version > 1 else ())

    def surface(self):
        self.version("surface", 1)
        return self.take("3I")

    def collision(self):
        version = self.version("collision", 2, 3, 4)
        return {"placed": self.base(), "flags": self.one(), "vertices": self.list(self.vector),
                "normals": self.list(self.vector), "ledges": self.list(self.cliff),
                "surfaces": self.list(self.surface) if version >= 3 else [],
                "groups": self.list(self.group) if version >= 4 else []}

    def point(self):
        self.version("point", 2)
        return *self.base(), *self.vector()

    def region(self):
        self.version("region", 2)
        return *self.base(), *self.rect()

    # The sections after the blast zone. Read only to know that they end where the file does.
    def shape2(self):
        self.version("shape", 3), self.take("5I"), self.version("path", 1), self.list(self.vector)

    def shape3(self):
        self.version("solid", 1), self.take("8I")

    def tag(self):
        self.version("tag", 1), self.one()

    def shapes(self):
        self.version("shapes", 1), self.list(lambda: (self.version("shape", 1), self.shape2()))

    def generator(self):
        version = self.version("generator", 1, 2, 3)
        self.base(), self.shapes(), self.shapes(), self.shapes(), self.tag()
        for _ in range((0, 2, 3)[version - 1]):
            self.list(self.tag)

    def damage(self):
        self.version("damage", 1), self.base(), self.shape3(), self.take("BI")

    def items(self):
        self.version("items", 1), self.base(), self.tag(), self.shapes()

    def area(self, shape):
        self.version("area", 1), self.base(), self.tag(), shape()

    def unused(self):
        raise Invalid(f"{self.where}: has a section that no stage of the game uses")


def read(data, where):
    """The parts of one level file. "rest" is a checksum of what follows the blast zone: damage, items and enemies."""
    r = Reader(data, where)
    need(r.one() == 1, where, "not a level file")
    version = r.version("level", 4, 10)
    r.version("signature", 1)
    need(r.take("4s") == (b"LVD1",), where, "not a level file")
    level = {"collisions": r.list(r.collision), "starts": r.list(r.point), "respawns": r.list(r.point),
             "camera": r.list(r.region), "blast": r.list(r.region), "models": sorted(r.models)}
    rest = r.at
    r.list(r.generator)
    for section in (r.unused,) * (1 if version < 3 else 5):
        r.list(section)
    r.list(r.damage)
    if version == 10:
        r.list(r.items), r.list(lambda: r.area(r.shape2)), r.list(lambda: r.area(r.shape3))
        for _ in range(4):
            r.list(r.unused)
    need(r.at == len(data), where, "has bytes left over")
    level["rest"] = zlib.crc32(data[rest:])
    return level
