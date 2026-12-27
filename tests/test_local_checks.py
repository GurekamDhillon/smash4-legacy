"""What tools/local_checks.py says about made-up archives and discs. No game files. Needs cmake, ninja and clang.

    python tests/test_local_checks.py
"""
import contextlib
import hashlib
import io
import json
import pathlib
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / "tools"), str(ROOT / "tests"), str(ROOT / "tools/presentation")]
import dump  # noqa: E402  its key() reads the real index
import local_checks  # noqa: E402
import melee_stats  # noqa: E402
import test_tools  # noqa: E402
from rpx_builder import Builder  # noqa: E402

BASE, UPDATE, DLC = "0005000010144F00", "0005000E10144F00", "0005000C10144F00"


def program(path, word=0x4E800020):
    b = Builder()
    text = b.section(".text", 1, 6, 0x02000000, struct.pack(">I", word))
    b.symbol("", 0x02000000, 4, 0x12, text)
    b.write(path, 0x02000000)
    return hashlib.sha1(path.read_bytes()).hexdigest()


@unittest.skipUnless(all(map(shutil.which, ("cmake", "ninja", "clang++"))), "needs cmake, ninja and clang")
class LocalChecks(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        cls.dir = pathlib.Path(cls.tmp.name)
        cls.reader = local_checks.build(cls.dir / "reader")
        cls.before = local_checks.build, local_checks.check_smash4_dump.KNOWN
        local_checks.build = lambda folder: cls.reader

    @classmethod
    def tearDownClass(cls):
        local_checks.build, local_checks.check_smash4_dump.KNOWN = cls.before
        cls.tmp.cleanup()

    def title(self, root, name, title_id, files):
        t = root / name
        (t / "code").mkdir(parents=True)
        (t / "meta").mkdir()
        (t / "code/app.xml").write_text('<?xml version="1.0"?><app><title_id type="hexBinary" length="8">%s</title_id></app>' % title_id)
        (t / "meta/meta.xml").write_text('<menu><region type="hexBinary" length="4">00000002</region></menu>')
        for n, k in enumerate(files):
            p = t / k
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_bytes(hashlib.sha256(k.encode()).digest() * (500 + 700 * n))
        return t

    def archives(self, content, name="resource", at=70000, size=4000, table=b"RF", dt=1, short=0):
        """An index like the game's: three rows, one of them for the table of files, which lies across two blocks of the .wua."""
        data = bytearray((content / "dt01").read_bytes())
        data += bytes(max(0, at + size - len(data)))
        data[at:at + size] = (table + bytes(size))[:size]
        (content / "dt01").write_bytes(data[:len(data) - short])
        rows = [(1, 0, 9, 0), (dump.key(name), at, size, dt), (0xFFFFFFFF, 0, 9, 1)]
        (content / "ls").write_bytes(b"of\x02\0" + struct.pack("<I", len(rows)) + b"".join(struct.pack("<IIIHxx", *r) for r in rows))

    def game(self, change=lambda root: None, spoil=None):
        """A whole made-up game as a .wua. change: what to do to the folders before they are packed. spoil: to the archive."""
        with tempfile.TemporaryDirectory(dir=self.dir) as t:
            root = pathlib.Path(t)
            base = self.title(root, "0005000010144f00_v0", BASE, ["content/dt00", "content/dt01", "content/ls", "content/movie/a.mp4", "content/sound/b.nus3bank"])
            program(base / "code/cross_f.rpx", 0x60000000)
            self.archives(base / "content")
            update = self.title(root, "0005000e10144f00_v304", UPDATE, ["content/patch/patchlist"])
            local_checks.check_smash4_dump.KNOWN = program(update / "code/cross_f.rpx")
            self.title(root, "0005000c10144f00_v288", DLC, ["content/0001/x.bin", "content/0001/y.bin", "content/0002/dummy_content.txt"])
            change(root)
            out = self.dir / "game ñ.wua"
            subprocess.run([sys.executable, str(ROOT / "tests/os/make_wua.py"), str(root), str(out)], check=True, capture_output=True)
        if spoil:
            out.write_bytes(spoil(out.read_bytes()))
        return out

    def ask(self, *args):
        folder = self.dir / "answers"
        shutil.rmtree(folder, ignore_errors=True)
        said = io.StringIO()
        with contextlib.redirect_stdout(said):
            code = local_checks.main([*map(str, args), "--folder", str(folder)])
        record = folder / "record.json"
        return code, said.getvalue(), json.loads(record.read_text("utf-8")) if record.exists() else None

    def test_whole_game(self):
        code, said, record = self.ask("--game", self.game())
        self.assertEqual(code, 0, said)
        self.assertIn("PASS base-content", said)
        self.assertIn("PASS dlc-content: USA add-on title: 2 packs with 3 files", said)
        self.assertEqual(set(record["dlc_packs"]), {"content/0001/", "content/0002/"})
        for private in ("dt00", "0001", "dummy", "ñ", str(self.dir), local_checks.check_smash4_dump.KNOWN):
            self.assertNotIn(private, said)                                 # only counts may be shown to others

    def test_what_is_missing(self):
        def gone(*paths):
            return lambda root: [shutil.rmtree(p) if p.is_dir() else p.unlink() for p in (root / x for x in paths)]
        base, update, dlc = "0005000010144f00_v0", "0005000e10144f00_v304", "0005000c10144f00_v288"
        def write(path, data): return lambda root: (root / path).write_bytes(data)
        cases = [("dlc-content", "no add-on", gone(dlc)), ("base-content", "no archive of data", gone(base + "/content/dt01")), ("base-content", "no movies", gone(base + "/content/movie")),
                 ("base-content", "no metadata", gone(base + "/meta")), ("base-content", "no program", gone(base + "/code/cross_f.rpx")), ("dlc-content", "an add-on without packs", gone(dlc + "/content")),
                 ("base-content", "a program that is cut", lambda root: (root / base / "code/cross_f.rpx").write_bytes((root / base / "code/cross_f.rpx").read_bytes()[:300])),
                 ("base-content", "another update", lambda root: program(root / update / "code/cross_f.rpx", 0x60000001)),
                 ("dlc-content", "an add-on of another region", write(dlc + "/code/app.xml", b"<app><title_id>0005000C10145000</title_id></app>")),
                 ("base-content", "a game of another region", write(base + "/code/app.xml", b"<app><title_id>0005000010145000</title_id></app>"))]
        for check, what, change in cases:
            with self.subTest(what):
                code, said, record = self.ask("--game", self.game(change))
                self.assertEqual(code, 1, said)
                self.assertIn("NOT YET " + check, said)
                self.assertFalse(record["results"][check]["passed"])
                other = "dlc-content" if check == "base-content" else "base-content"
                self.assertTrue(record["results"][other]["passed"], said)

    def test_table_of_files(self):
        """It is looked for where the base game has it, and it must really be one."""
        inside = lambda root: root / "0005000010144f00_v0/content"
        fine = [("in the archives", lambda root: None), ("as a file", lambda root: ((inside(root) / "ls").write_bytes(b"of\x02\0" + bytes(4)), (inside(root) / "resource").write_bytes(b"RF" * 99)))]
        wrong = [("no row", dict(name="resources")), ("something else there", dict(table=b"xx")), ("past the end", dict(at=2000000, short=1)), ("an archive that is not there", dict(dt=5)), ("an empty one", dict(size=0))]
        for what, change in fine:
            with self.subTest(what):
                code, said, _ = self.ask("--game", self.game(change))
                self.assertEqual(code, 0, said)
        for what, how in wrong + [("a cut index", None)]:
            with self.subTest(what):
                change = (lambda root: self.archives(inside(root), **how)) if how else (lambda root: (inside(root) / "ls").write_bytes((inside(root) / "ls").read_bytes()[:-1]))
                code, said, _ = self.ask("--game", self.game(change))
                self.assertEqual(code, 1, said)
                self.assertIn("1 of the expected parts are missing", said)

    def test_damage(self):
        def block(archive):                                                 # the size of the second block is wrong
            at, _ = struct.unpack(">QQ", archive[-128:-112])
            return archive[:at + 10] + struct.pack(">H", 99) + archive[at + 12:]
        code, said, record = self.ask("--game", self.game(spoil=block))
        self.assertEqual(code, 1, said)
        self.assertIn("NOT YET", said)
        self.assertIn("files cannot be read", said)
        for what, spoil in (("cut", lambda a: a[:-1]), ("empty", lambda a: b""), ("a disc", lambda a: b"GALE01\0\2" + a[8:-20])):
            with self.subTest(what):
                code, said, record = self.ask("--game", self.game(spoil=spoil))
                self.assertEqual((code, record), (2, None), said)
                self.assertIn("STOPPED", said)

    def test_rules(self):
        disc, stats = self.dir / "melee.iso", self.dir / "stats.json"
        test_tools.disc(disc, 0.23)
        with contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(melee_stats.main(disc, stats), 0)
        code, said, record = self.ask("--melee", disc, "--stats", stats)
        self.assertEqual(code, 0, said)
        self.assertIn("7 of 7", said)
        raw = disc.read_bytes()
        for r in record["global_rules"]:                                    # the place on record is where those bytes are
            at = int(r["offset_on_disc"], 16)
            self.assertEqual(raw[at:at + 4].hex(), r["bytes"])
        self.assertEqual(len({r["offset_on_disc"] for r in record["global_rules"]}), 7)
        at = int(record["global_rules"][3]["offset_on_disc"], 16)
        disc.write_bytes(raw[:at] + struct.pack(">f", 60.0) + raw[at + 4:])  # the disc says something else
        code, said, _ = self.ask("--melee", disc, "--stats", stats)
        self.assertEqual(code, 1)
        self.assertIn("6 of 7", said)
        self.assertEqual(self.ask("--melee", disc)[0], 1)                    # nothing to compare with is not a pass
        disc.write_bytes(raw[:7] + b"\1" + raw[8:])
        code, said, record = self.ask("--melee", disc, "--stats", stats)
        self.assertEqual((code, record), (2, None), said)


if __name__ == "__main__":
    unittest.main()
