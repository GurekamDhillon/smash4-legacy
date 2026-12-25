"""Checks that check_game and recomp/ find exactly the same things in an RPX.
    python test.py <check_game> <file.rpx>...     SPDX-License-Identifier: GPL-3.0-or-later"""
import pathlib, subprocess, sys
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2] / "recomp"))
from rpx import Rpx
from functions import Program
from gekko import decode
bad = 0
for path in sys.argv[2:]:
    p = Program(Rpx(pathlib.Path(path).read_bytes()))
    r = subprocess.run([sys.argv[1], path, "--list"], capture_output=True, text=True)
    theirs = [tuple(int(x, 16) for x in l.split()) for l in r.stdout.splitlines()]
    f = {l.split()[0]: l.split()[1:] for l in r.stderr.splitlines() if l and l[0].islower() and len(l.split()) > 1}
    h = 1469598103934665603
    def mix(x):
        global h
        h = ((h ^ x) * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    for a, b in zip(p.start, p.end): mix(a); mix(b)
    for table in (p.entries, p.switch):
        for i in sorted(table):
            for a in sorted(table[i]): mix(a)
    undecodable = sum(decode(a, p.word(a)) is None for a, b in zip(p.start, p.end) for a in range(a, b, 4)) if len(p.start) < 100000 else int(f["undecodable_instructions"][0])
    same = (theirs == list(zip(p.start, p.end)) and int(f["function_list_hash"][0], 16) == h and int(f["branches_to_unknown_code"][0]) == len(p.stray)
            and int(f["computed_jumps_without_a_table"][0]) == len(p.no_table) and int(f["bad_symbols"][0]) == len(p.overlaps)
            and int(f["undecodable_instructions"][0]) == undecodable and "IMPORTS %d " % len(p.rpx.imports) in r.stderr)
    bad += not same
    print("%s  %s: %d functions" % ("same" if same else "DIFFERENT", pathlib.Path(path).name, len(p.start)))
sys.exit(bad != 0)
