"""Offline corrective grab/throw replay. Private source report is optional."""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
from collections import Counter
import ctypes
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess as sp
import sys
import tempfile

sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = next(k for k in HERE.parents if (k/"game/runtime_adapter.h").is_file())
OVERLAY = HERE.parents[1]
NAMES = ("throwf", "throwb", "throwhi", "throwlw")


def require(ok, why):
    if not ok:
        raise ValueError(why)


def unique(pairs):
    result = dict(pairs)
    require(len(result) == len(pairs), "duplicate source key")
    return result


def number(n, low, high):
    return type(n) is int and low <= n <= high


def read_report(path):
    source = path.resolve(strict=True)
    require(source.is_relative_to(ROOT/"private") and source.stat().st_size < 2**20, "expected private report")
    data = json.loads(source.read_text(encoding="utf8"), object_pairs_hook=unique)
    require(data["interval_units"] == "1-based [start,end) script ticks", "unknown clock")
    rows = data["fighters"]
    summary = data["summary"]
    require(len(rows) == summary["fighters"] == 58 and summary["gameplay_accepted"] is False, "wrong scope")
    cases = []
    count = 0
    for fighter in rows.values():
        for entry in ("catch", "catchdash"):
            require(fighter["status"].get(entry) == "positive_field_2", "unresolved grab entry")
        moves = fighter["throw_applications"]
        require(set(moves) <= set(NAMES), "separate variant or unknown label")
        window = fighter["intervals"].get("catchattack")
        a = b = 0
        if window is not None:
            require(type(window) is list and len(window) == 1 and type(window[0]) is list and len(window[0]) == 2,
                    "ambiguous pummel interval")
            a,b = window[0]
            require(number(a,1,23) and number(b,a+1,24) and b-1 <= fighter["clip_frames"]["catchattack"],
                    "invalid pummel interval")
            # Escape wins over a simultaneous scripted throw request. A missed
            # escape deliberately predicts a phantom launch, then must erase it.
            cases.append((a,b,4,4))
        count += bool(moves)
        for direction,name in enumerate(NAMES):
            if name not in moves:
                continue
            tick = moves[name]
            require(type(tick) is list and len(tick) == 1 and number(tick[0],2,90) and
                    tick[0] <= fighter["clip_frames"][name], "invalid application tick")
            cases.append((a,b,tick[0],direction))
    totals = Counter(c[-1] for c in cases)
    require(set(totals) == set(range(5)) and len(cases)-totals[4] == summary["linear_hitboxes"]["throw_applications"],
            "incomplete throw inventory")
    return cases, count


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path)
    parser.add_argument("--compiler", default=shutil.which("clang++") or "clang++")
    args = parser.parse_args()
    kw = {}
    if os.name == "nt":
        require(ctypes.windll.kernel32.SetPriorityClass(ctypes.c_void_p(-1),0x4000), "priority unavailable")
        kw.update(creationflags=sp.CREATE_NO_WINDOW | sp.BELOW_NORMAL_PRIORITY_CLASS)
    else:
        os.nice(10)
    if args.source:
        cases, count = read_report(args.source)
    else:
        count = 0
        cases = [(a,b,4+d,d) for a,b in ((0,0),(2,3),(4,6)) for d in range(4)]+[(2,4,4,4)]
    expected = [0]*7
    for first,end,command,direction in cases:
        n = 4 if direction == 4 else 8
        for i,value in enumerate((n,n*(10+end+command-1+7),n,n*7,n*bool(first),n*(direction<4),n*(direction==4))):
            expected[i] += value
    payload = "".join("%d %d %d %d\n" % case for case in cases)
    with tempfile.TemporaryDirectory(dir=OVERLAY if OVERLAY.is_relative_to(ROOT/"private") else None) as temp:
        exe = Path(temp)/("grab_peer.exe" if os.name=="nt" else "grab_peer")
        env = dict(os.environ,TEMP=temp,TMP=temp,TMPDIR=temp)
        built = sp.run([args.compiler,"-std=c++20","-Wall","-Wextra","-Werror","-O0","-ffp-contract=off",
                "-I",OVERLAY,"-I.","-Iruntime/ppc",HERE/"grab_peer.cpp","net/input_transport.cpp","-o",exe],
               cwd=ROOT,env=env,capture_output=True,text=True,timeout=600,**kw)
        require(built.returncode == 0, "compiler error " + (built.stderr+built.stdout)[:1200])
        run = sp.run([exe],input=payload,cwd=temp,capture_output=True,text=True,env=env,timeout=120,**kw)
        require(run.returncode == 0 and not run.stderr, "native error " + run.stderr[:240])
        observed = list(map(int,run.stdout.split()))
        require(observed == expected, "incomplete matrix")
        print(json.dumps(dict(cases=observed[0],confirmed=observed[1],rewinds=observed[2],replayed=observed[3],
                              pummels=observed[4],launches=observed[5],escapes=observed[6],
                              source_applications=sum(c[3]<4 for c in cases) if args.source else 0,
                              source_pummel_windows=sum(c[3]==4 for c in cases) if args.source else 0,
                              actors_with_throw_ticks=count, scope="integrated host simulation",
                              approval=False, timing_valid=False, title_validated=False,
                              binary=hashlib.sha256(exe.read_bytes()).hexdigest()), sort_keys=True))


if __name__ == "__main__":
    main()
