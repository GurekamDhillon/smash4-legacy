"""Wrong, empty, cut and mislabeled files, through the tools that read the two dumps. Each must fail, say why, and leave no
result behind; a result from before stays as it was. Invented data only, no game files.

    python tests/test_bad_inputs.py

The archive tool is compiled for this with clang. Without clang those tests are skipped.
"""
import hashlib
import pathlib
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / "tools"), str(ROOT / "tests")]
import check_smash4_dump  # noqa: E402
import test_tools  # noqa: E402  the made-up disc
from rpx_builder import Builder  # noqa: E402

OTHERS = {                                               # the first bytes of files that people mix up
    "a zip": b"PK\x03\x04", "a picture": b"\x89PNG\r\n\x1a\n", "a Windows program": b"MZ\x90\0", "an RVZ disc": b"RVZ\x01", "a CISO disc": b"CISO",
    "text": b"this is not a game\n", "zeros": bytes(16), "a Wii U disc image": b"WUP-N-AXFE-00-00", "a PC program for Linux": b"\x7fELF\x02\x01\x01\0"}


def cuts(size, n=48):
    """Lengths that a broken download could have: the ends, and many places in between."""
    return sorted({0, 1, 3, 5, 6, 7, 8, 15, 51, 52, size - 1, size - 2, size - 5, size - 40} | {size * k // n for k in range(n)})


def program(words=(0x4E800020,)):
    b = Builder()
    text = b.section(".text", 1, 6, 0x02000000, struct.pack(">%dI" % len(words), *words))
    b.symbol("", 0x02000000, 4 * len(words), 0x12, text)
    return b


class BadInputs(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.dir = pathlib.Path(tmp.name)
        program().write(self.dir / "good.rpx", 0x02000000)
        self.rpx = (self.dir / "good.rpx").read_bytes()
        test_tools.disc(self.dir / "good.iso", 0.23, ["opening.bnr", "movie.mth"])
        self.iso = (self.dir / "good.iso").read_bytes()

    def run_tool(self, *args):
        r = subprocess.run([str(a) for a in args], capture_output=True, text=True, errors="replace")
        return r.returncode, r.stdout + r.stderr

    def fails(self, what, args, never=()):
        """No success, a reason in words, and none of these files."""
        code, text = self.run_tool(*args)
        self.assertNotEqual(code, 0, "%s was accepted: %s" % (what, text))
        self.assertTrue(text.strip(), "%s: no reason" % what)
        self.assertNotIn("Traceback", text, what)
        for path in never:
            self.assertFalse(path.exists(), "%s left %s behind" % (what, path.name))

    # ---- the update's program ----
    def test_update(self):
        tool = (sys.executable, "-c", "import sys; sys.path.insert(0, sys.argv[1]); import check_smash4_dump as c; c.KNOWN = sys.argv[2]; sys.exit(c.checked(sys.argv[3]))",
                ROOT / "tools", hashlib.sha1(self.rpx).hexdigest())
        self.assertEqual(self.run_tool(*tool, self.dir / "good.rpx")[0], 0)       # it does accept the right one
        bad = self.dir / "bad.rpx"
        program((0x38600001, 0x4E800020)).write(bad, 0x02000000)
        self.fails("another update", (*tool, bad))
        self.fails("another update, for the real target", (sys.executable, ROOT / "tools/check_smash4_dump.py", self.dir / "good.rpx"))
        for size in cuts(len(self.rpx)):
            bad.write_bytes(self.rpx[:size])
            self.fails("an update of %d bytes" % size, (*tool, bad))
        for name, head in {**OTHERS, "a Melee disc": self.iso}.items():
            bad.write_bytes(head + self.rpx[len(head):])
            self.fails("%s called .rpx" % name, (*tool, bad))
        self.fails("no file at all", (*tool, self.dir / "nothing.rpx"))

    def test_recompiler(self):
        good, bad, out = self.dir / "good", self.dir / "bad.rpx", self.dir / "out"
        tool = (sys.executable, ROOT / "recomp/recomp.py")
        code, text = self.run_tool(*tool, self.dir / "good.rpx", good, "--jobs", "1")
        self.assertEqual(code, 0, text)
        made = {p.name: p.read_bytes() for p in good.iterdir()}
        self.assertIn("report.json", made)
        inputs = [("%d bytes" % n, self.rpx[:n]) for n in cuts(len(self.rpx), 12)] + [(k, v + self.rpx[len(v):]) for k, v in OTHERS.items()]
        for name, data in inputs:
            bad.write_bytes(data)
            self.fails(name, (*tool, bad, out, "--jobs", "1"))
            self.assertFalse(list(out.glob("*")), name)                         # nothing that a build could take
            self.fails(name, (*tool, bad, good, "--jobs", "1"))
            self.assertEqual(made, {p.name: p.read_bytes() for p in good.iterdir()}, name)

    # ---- the Melee disc ----
    def test_disc(self):
        bad, out, kept = self.dir / "bad.iso", self.dir / "stats.json", self.dir / "kept.json"
        tool = (sys.executable, ROOT / "tools/melee_stats.py")
        code, text = self.run_tool(*tool, self.dir / "good.iso", kept)
        self.assertEqual(code, 0, text)
        before = kept.read_bytes()
        inputs = [("revision %d" % r, self.iso[:7] + bytes([r]) + self.iso[8:]) for r in (0, 1, 3, 255)]
        inputs += [("disc %s" % g.decode(), g + self.iso[6:]) for g in (b"GALJ01", b"GALP01", b"GALE08", b"RSBE01", b"gale01")]
        inputs += [("a disc of %d bytes" % n, self.iso[:n]) for n in cuts(len(self.iso))]
        inputs += [("%s called .iso" % k, v + self.iso[len(v):]) for k, v in {**OTHERS, "an update": self.rpx}.items()]
        for name, data in inputs:
            bad.write_bytes(data)
            self.fails(name, (*tool, bad, out), [out])
            self.fails(name, (*tool, bad, kept))
            self.assertEqual(kept.read_bytes(), before, name)
        self.fails("no disc at all", (*tool, self.dir / "nothing.iso", out), [out])

    # ---- the archive of the whole game ----
    @unittest.skipUnless(shutil.which("clang++") and shutil.which("clang"), "needs clang")
    def test_archive(self):
        exe = self.dir / "wua_get.exe"
        flags = ["-O1", "-w"]
        subprocess.run(["clang", *flags, "-c", str(ROOT / "third_party/zstd/zstddeclib.c"), "-o", str(self.dir / "zstd.o")], check=True)
        subprocess.run(["clang++", "-std=c++20", *flags, str(ROOT / "tools/wua_get.cpp"), str(ROOT / "runtime/files/content.cpp"), str(self.dir / "zstd.o"),
                        *(["-lshell32"] if sys.platform == "win32" else []), "-o", str(exe)], check=True)
        code = self.dir / "game/code"
        code.mkdir(parents=True)
        big = b"".join(hashlib.sha256(b"%d" % i).digest() for i in range(9000)) + self.rpx      # several blocks
        (code / "cross_f.rpx").write_bytes(big)
        good, bad, out, kept = self.dir / "good.wua", self.dir / "bad.wua", self.dir / "out.rpx", self.dir / "kept.rpx"
        subprocess.run([sys.executable, str(ROOT / "tests/os/make_wua.py"), str(self.dir / "game"), str(good)], check=True, capture_output=True)
        self.assertEqual(self.run_tool(exe, good, "code/cross_f.rpx", kept)[0], 0)
        self.assertEqual(kept.read_bytes(), big)
        archive = good.read_bytes()
        inputs = [("an archive of %d bytes" % n, archive[:n]) for n in cuts(len(archive))]
        inputs += [("%s called .wua" % k, v + bytes(4096)) for k, v in {**OTHERS, "a Melee disc": self.iso, "an update": self.rpx}.items()]
        inputs += [("an archive with its end from another", archive[:-144] + archive[-144:-100] + bytes(4) + archive[-96:])]
        records, _ = struct.unpack(">QQ", archive[-128:-112])                      # sizes of the blocks: the third one is now wrong
        inputs += [("an archive with a bad block", archive[:records + 12] + struct.pack(">H", 99) + archive[records + 14:])]
        for name, data in inputs:
            bad.write_bytes(data)
            self.fails(name, (exe, bad, "code/cross_f.rpx", out), [out])
            self.fails(name, (exe, bad, "code/cross_f.rpx", kept))
            self.assertEqual(kept.read_bytes(), big, name)
        self.fails("a file that is not in it", (exe, good, "code/other.rpx", out), [out])
        self.assertEqual({p.name for p in self.dir.iterdir()} & {"out.rpx.part", "kept.rpx.part"}, set())


if __name__ == "__main__":
    unittest.main()
