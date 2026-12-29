# SPDX-License-Identifier: GPL-3.0-or-later
"""Compile the fixture only. No game binary, devices, network or renderer."""
import json
import os
from pathlib import Path
import subprocess as sp
import tempfile
import unittest

HERE=Path(__file__).resolve().parent
ROOT=HERE.parents[1]
FLAGS=(sp.CREATE_NO_WINDOW|sp.IDLE_PRIORITY_CLASS) if os.name=="nt" else 0
BASE="s4 input script 1\n0 1 gamepad none 0 0 0 0 0 0\n0 2 pro none 0 0 0 0 0 0\n"
A="3 1 gamepad a 0 0 0 0 0 0\n"
B="3 1 gamepad b 0 0 0 0 0 0\n"
C="5 2 pro b 0 0 0 0 0 0\n"

class Branch(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        temp=tempfile.TemporaryDirectory()
        cls.addClassCleanup(temp.cleanup)
        cls.cwd=Path(temp.name)
        cls.exe=cls.cwd/"fixture.exe"
        built=sp.run([os.getenv("CXX","clang++"),"-std=c++20","-ffp-contract=off","-I",ROOT,
                "-I",ROOT/"runtime/ppc",HERE/"compare_routes.cpp",HERE/"fixtures/route_driver.cpp",
                ROOT/"runtime/driver/script.cpp","-o",cls.exe],
               cwd=cls.cwd,capture_output=True,text=True,timeout=60,creationflags=FLAGS,
               env=dict(os.environ,TEMP=str(cls.cwd),TMP=str(cls.cwd)))
        if built.returncode: raise RuntimeError(built.stdout+built.stderr)

    def trial(self,mode,*tails,expected=None,start=3,end=7):
        files=[]
        for i,tail in enumerate(tails):
            file=self.cwd/f"private{i}.txt"
            file.write_text(BASE+tail)
            files.append(file)
        p=sp.run([self.exe,mode,"fixture",str(start),str(end),*files],cwd=self.cwd,timeout=10,
                 creationflags=FLAGS,capture_output=True,text=True)
        self.assertNotIn("private",p.stdout+p.stderr)
        if expected:
            self.assertNotEqual(p.returncode,0)
            self.assertIn(expected,p.stderr)
            self.assertFalse(p.stdout)
            return
        self.assertEqual(p.returncode,0,p.stderr)
        return json.loads(p.stdout)

    def test_reverse_order_and_deltas(self):
        r=self.trial("sequence","",A,B)
        self.assertEqual((r["boots"],r["restores"],r["repeat_rows"]),(1,6,12))
        self.assertFalse(r["gameplay_accepted"])
        self.assertEqual(len(r["comparisons"]),3)
        d=r["comparisons"][0]
        self.assertEqual(d["drawn"],dict(first=3,count=4))
        self.assertEqual(d["heard"],dict(first=-1,count=0))
        b=self.trial("normal","",C)["comparisons"][0]
        for f in ("threads","heard","output","swaps","pads"):
            self.assertEqual(b[f],dict(first=5,count=2))

    def test_reject_before_start(self):
        self.trial("never","",A,A+"3 1 gamepad a 0 0 0 0 0 0\n",expected="duplicate-history")
        self.trial("never","",A,A+B,B,expected="duplicate-history")
        self.trial("never","",A.replace("3 ","7 "),expected="duplicate-history")
        self.trial("never","",A.replace("3 ","2 "),expected="different-prefix")
        self.trial("never","",C.replace("pro","none"),expected="invalid-script")
        self.trial("never","","bogus",expected="invalid-script")
        self.trial("never","",A,expected="END_EXCLUSIVE",end=3)
        self.trial("never","",A,expected="END_EXCLUSIVE",end=3604)

    def test_differences_all_fields(self):
        for f in range(6):
            axes=["0"]*6
            axes[f]="1"
            d=self.trial("normal","","3 2 pro none "+" ".join(axes)+"\n")["comparisons"][0]
            self.assertEqual(d["pads"],dict(first=3,count=4))
            self.assertEqual(d["output"]["count"],0)

    def test_restore_and_repeat(self):
        for mode,why in [("badrestore","restore"),("fault","step"),("repeat","repeat"),("early","early-divergence")]:
            self.trial(mode,"",C,expected=why)

if __name__=="__main__": unittest.main()
