"""Check the validation runner with no game data and a tiny two-source program."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parent))
import validate_combat as combat


class Incremental(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="combat trial ")
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name).resolve()
        self.build = self.root / "build"
        self.build.mkdir()
        replace = patch.object(combat, "ROOT", self.root)
        replace.start()
        self.addCleanup(replace.stop)

    def test_all_tests_run_and_reports_stay_private(self):
        private = self.root / "private"
        private.mkdir()
        files = [private / name for name in ("roster", "moves", "stats")]
        for path in files:
            path.touch()
        disc = private / "reference.iso"
        disc.touch()
        args = ["validate_combat.py", "--incremental", "--sources", *map(str,files),"--drift-disc",str(disc)]
        with patch.object(sys,"argv",args), patch.object(shutil,"which",return_value=sys.executable), \
                patch.object(subprocess,"run",return_value=subprocess.CompletedProcess([],0,"")) as run:
            for _ in range(2):
                run.reset_mock()
                combat.main()
                calls = [c.args[0] for c in run.call_args_list]
                self.assertEqual(calls[0][1], "-j1")
                targets = [Path(target).stem for target in calls[0][4:]]
                self.assertEqual(len(targets),29)
                self.assertEqual(len(set(targets)),len(targets))
                for name in ("training_feedback", "air_jump", "air_launch_replay", "throw_launch",
                             "hit_replay", "shield", "damage_gate", "platform_drop",
                             "tech_contact", "power_shield", "defense_replay", "ground_evade", "ledge", "amsah", "support"):
                    self.assertIn(name,targets)
                self.assertEqual(sum("tests/game/air_drift.py" in cmd and cmd[-1]==disc for cmd in calls),1)
                for binary in calls[0][4:]:
                    self.assertTrue(any(str(self.root / binary) in map(str,cmd) for cmd in calls[1:]))
                self.assertEqual(sum("game/prepare.py" in cmd for cmd in calls),4)
                self.assertNotIn(str(private), (self.build/"combat-ninja/build.ninja").read_text())

    def test_fallback_and_compiler_signature(self):
        with patch.object(shutil,"which",return_value=None):
            with combat.binaries(self.build, True, ["fall"], self.fail) as (folder,built):
                self.assertFalse(built)
                self.assertEqual(folder.parent,self.build)
        compiler = self.root / "fake"
        compiler.write_bytes(b"abc")
        stamp = compiler.stat()
        def manifest():
            combat.build_ninja(self.build,str(compiler),"ninja",["fall"],lambda *a,**kw: None)
            return (self.build/"build.ninja").read_text()
        first = manifest()
        compiler.write_bytes(b"xyz")
        os.utime(compiler, ns=(stamp.st_atime_ns,stamp.st_mtime_ns))
        self.assertNotEqual(first, manifest())

    @unittest.skipUnless(shutil.which("clang++") and shutil.which("ninja"), "requires Clang and Ninja")
    def test_real_header_command_and_failure(self):
        for folder in ("tests/host","net","runtime/ppc"):
            (self.root/folder).mkdir(parents=True)
        header = self.root / "runtime/ppc/fixture.h"
        header.write_text("#define ANSWER 2\n")
        (self.root/"net/input_transport.cpp").write_text('#include "fixture.h"\nint value(){return ANSWER;}\n')
        (self.root/"tests/host/peer_controls.cpp").write_text(
            "#ifndef TEST_FLAG\n#define TEST_FLAG 0\n#endif\nint value(); int main(){return value()+TEST_FLAG;}\n")
        def run(*args, timeout=120):
            return subprocess.run(args,cwd=self.root,capture_output=True,timeout=timeout,
                                  creationflags=getattr(subprocess,"CREATE_NO_WINDOW",0) |
                                  getattr(subprocess,"BELOW_NORMAL_PRIORITY_CLASS",0))
        def compile_checked(*args,**kw):
            result = run(*args,**kw)
            if result.returncode:
                raise RuntimeError(result.stdout + result.stderr)
        def attempt(value):
            with combat.binaries(self.build,True,["peer_controls"],compile_checked) as (folder,built):
                self.assertTrue(built)
                exe = folder / ("peer_controls"+combat.SUFFIX)
                self.assertEqual(run(exe).returncode,value)
                return exe.stat().st_mtime_ns
        self.assertEqual(attempt(2),attempt(2))
        header.write_text("#error changed\n")
        with self.assertRaisesRegex(RuntimeError,"changed"):
            attempt(2)
        header.write_text("#define ANSWER 3\n")
        attempt(3)
        with patch.object(combat,"FLAGS",(*combat.FLAGS,"-DTEST_FLAG=1")):
            attempt(4)


if __name__ == "__main__":
    unittest.main()
