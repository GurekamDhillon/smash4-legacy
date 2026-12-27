"""The two dump tools must fail when the file is not the right one. Invented data only, no game files.

    python tests/test_tools.py
"""
import pathlib
import struct
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / "tools"), str(ROOT / "tests")]
import check_smash4_dump  # noqa: E402
import melee_stats  # noqa: E402
from rpx_builder import Builder  # noqa: E402


def run(tool, *args):
    r = subprocess.run([sys.executable, str(ROOT / "tools" / tool), *map(str, args)], capture_output=True, text=True)
    return r.returncode, r.stdout + r.stderr


def disc(path, fox_gravity, after=()):
    """A tiny disc with the files the tool opens: one float table in each, zeros but for Fox's three known values.
    after: names of more files behind those, as on the real disc."""
    names = ["Pl%s.dat" % c for c in melee_stats.FILES.values()] + ["PlCo.dat", *after]
    entries, strings, bodies, at = [struct.pack(">III", 1 << 24, 0, len(names) + 1)], b"", b"", 0x4000
    for name in names:
        table = bytearray(0x400)
        if name == "PlFx.dat":
            for field, v in (("dash_max_velocity", 2.2), ("gravity", fox_gravity), ("weight", 75.0)):
                struct.pack_into(">f", table, melee_stats.FLOATS[field], v)
        data = struct.pack(">I", 4) + bytes(table)               # the root points at the table right after it
        body = struct.pack(">II", 0, len(data)) + bytes(24) + data + struct.pack(">I", 0)
        entries.append(struct.pack(">III", len(strings), at + len(bodies), len(body)))
        strings += name.encode() + b"\0"
        bodies += body
    fst = b"".join(entries) + strings
    out = bytearray(at) + bodies
    out[:8] = b"GALE01\0\x02"
    struct.pack_into(">II", out, 0x424, 0x1000, len(fst))
    out[0x1000:0x1000 + len(fst)] = fst
    path.write_bytes(out)


class Tools(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.dir = pathlib.Path(tmp.name)

    def test_other_rpx(self):
        b = Builder()
        b.section(".text", 1, 6, 0x02000000, struct.pack(">I", 0x4E800020))
        b.write(self.dir / "other.rpx", 0x02000000)
        code, text = run("check_smash4_dump.py", self.dir / "other.rpx")
        self.assertIn("DIFFERENT", text)
        self.assertEqual(code, 1, text)

    def test_target_rpx(self):                                   # with the invented file as the target
        b = Builder()
        b.section(".text", 1, 6, 0x02000000, struct.pack(">I", 0x4E800020))
        b.write(self.dir / "it.rpx", 0x02000000)
        import hashlib
        before = check_smash4_dump.KNOWN
        self.addCleanup(setattr, check_smash4_dump, "KNOWN", before)
        check_smash4_dump.KNOWN = hashlib.sha1((self.dir / "it.rpx").read_bytes()).hexdigest()
        self.assertEqual(check_smash4_dump.main(str(self.dir / "it.rpx")), 0)

    def test_not_an_rpx(self):
        (self.dir / "x").write_bytes(b"hello")
        self.assertEqual(run("check_smash4_dump.py", self.dir / "x")[0], 1)
        self.assertEqual(run("check_smash4_dump.py")[0], 1)

    def test_fox(self):
        for gravity, code in ((0.23, 0), (0.25, 1)):
            disc(self.dir / "m.iso", gravity)
            out = self.dir / ("stats%d.json" % code)
            got, text = run("melee_stats.py", self.dir / "m.iso", out)
            self.assertEqual(got, code, text)
            self.assertEqual(out.exists(), code == 0)            # wrong numbers are not left in a file


if __name__ == "__main__":
    unittest.main()
