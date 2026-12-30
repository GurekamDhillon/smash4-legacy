"""Replay scripted special resolver events through the Legacy gameplay host."""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
import ctypes
import hashlib
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess as sp
import sys
import tempfile
import zlib

sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = next(k for k in HERE.parents if (k/"game/runtime_adapter.h").is_file())
sys.path.insert(0, str(ROOT/"game"))
import aerial_bindings as bindings


def need(ok, message):
    if not ok:
        raise ValueError(message)


def load(reference, patch):
    # Use fixed filenames, verify each report against the manifest and match
    # update identity before reading individual script clocks.
    binding = bindings.inspect(patch, reference)
    reports = bindings.load_reports(reference/"reports")
    source = json.loads(bindings.read(reference/"reports/source-ticks.json", 12 << 20),
                        object_pairs_hook=bindings.unique)
    contracts = reference/"references/source-contracts-update"
    ids = bindings.check_motion_table(bindings.read(contracts/bindings.BODY/"motion.mtable"),
                                      reports[bindings.TABLE])
    need(binding.table_digest == reports[bindings.TABLE]["sha256"], "reference drift")
    weapon = "weapon/paralyzer_bullet"
    bullet = bindings.BODY.removesuffix("body")+weapon
    article_ids = [n for n, in struct.iter_unpack(">I",bindings.read(contracts/bullet/"motion.mtable"))]
    command = {}
    for r in reports[bindings.COMMANDS]:
        if r["file"] in (bindings.BODY+"/game.bin",bullet+"/game.bin"):
            key = r["file"],r["hash"]
            need(key not in command, "ambiguous commands")
            command[key] = r["commands"]

    def variant(name, body=True):
        m = (source["motions"] if body else source["weapons"][weapon])[name]
        key = zlib.crc32(name.lower().encode("ascii"))
        path = (bindings.BODY if body else bullet)+"/game.bin"
        need(m["name"] == name and m["hash_decimal"] == key and m["owner"] == ("body" if body else weapon)
             and m["scripts_present"]["game"] == len(command[path,key]) and command[path,key],
             "script identity")
        v = m["variants"]["default"]
        need(v["table_end"] == "complete" and not v["anomalies"] and not v["conditions"] and
             v["script_halt"]["game"] == "end" and not v["summary"]["unresolved_call_events"] and
             v["hitbox_timing_same_in_other_clock_modes"] == {"exact":True,"f32acc":True},
             "incomplete or ambiguous script")
        if body:
            rows = [r for r in reports[bindings.MOVES]["moves"] if r["motion"] == name]
            need(ids.count(key) == 1 and ids.index(key) == m["motion_table_index"] and len(rows)==1 and
                 rows[0]["source_action_index"] == m["motion_table_index"] and
                 rows[0]["raw_values"] == m["raw_action_values"], "motion identity")
            ready = v["first_actionable_tick"]
            need(type(ready) is int and 12<=ready<=min(120,v["tick_count"]) and
                 ready==m["raw_first_actionable"]==rows[0]["faf"] and
                 v["first_actionable_tick_other_clock_modes"] == {"exact":ready,"f32acc":ready},
                 "unmatched recovery")
        else:
            need(article_ids.count(key)==1, "ambiguous projectile owner")
        need(len(v["ticks"])==v["tick_count"], "tick count")
        for i,t in enumerate(v["ticks"],1):
            need(i==t["t"],"bad script clock")
            for e in t["events"]:
                if e["script"]!="game":
                    continue
                src=e["src"]
                index=src["index"]
                stream=command[path,int(src["hash"],16)]
                need(e["t"]==i and src["script"]=="game" and type(index) is int and
                     0<=index<len(stream) and stream[index]==e["raw"],"unmatched command")
        return v

    damage=[]
    for name in ("Shoot","ShootTame"):
        shot=variant(name,False)
        boxes=shot["ticks"][0]["hitboxes"]
        commands=[e["args"] for e in shot["ticks"][0]["events"] if e["script"]=="game"
                  and e["cmd"]=="Extended_Special_Hitbox"]
        need(boxes and len(boxes)==len(commands) and
             [(b["ID"],b["Damage"]) for b in boxes]==[(b["ID"],b["Damage"]) for b in commands]
             and len({b["Damage"] for b in boxes})==1 and type(boxes[0]["Damage"]) is int,
             "projectile contact mismatch")
        damage.append(boxes[0]["Damage"])
    need(damage[0]!=damage[1],"missing distinct shot profiles")
    schedules=[]
    for air,prefix in enumerate(("Special","SpecialAir")):
        v=variant(prefix+"NShoot")
        generation=[t["t"] for t in v["ticks"] for e in t["events"]
                    if e["script"]=="game" and e["cmd"]=="Generate_Article" and e["args"]=={"ID":1}]
        need(generation==[1] and not v["summary"]["hitbox_windows"],"unresolved generation")
        for n,points in enumerate(damage,1):
            schedules.append((air,n,generation[0],points,[0]*v["first_actionable_tick"]))
        side=variant(prefix+"S")
        masks=[]
        points=None
        for t in side["ticks"][:side["first_actionable_tick"]]:
            active=sorted((b["ID"],b["Damage"]) for b in t["hitboxes"])
            windows=sorted((b["id"],b["damage"]) for b in side["summary"]["hitbox_windows"]
                           if b["first_tick"]<=t["t"]<=b["last_tick"])
            need(active==windows and all(type(k) is int and 0<=k<31 for k,_ in active)
                 and len(active)==len({k for k,_ in active}),"body hitbox window")
            masks.append(sum(1<<k for k,_ in active))
            if active and points is None:
                points=active[0][1]
                need(active[0][0]==0 and type(points) is int, "first body contact")
        need(points and not masks[-1],"body release or recovery missing")
        schedules.append((air,0,0,points,masks))
    return schedules


def synthetic():
    return [(air,kind,int(kind!=0),2+kind,[0]*7+[3,1]+[0]*10 if not kind else [0]*16)
            for air in (0,1) for kind in (0,1,2)]


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--reference",type=Path)
    parser.add_argument("--patch",type=Path)
    parser.add_argument("--compiler",default=shutil.which("clang++") or "clang++")
    args=parser.parse_args()
    need(bool(args.reference)==bool(args.patch),"supply both private roots or neither")
    kw={}
    if os.name=="nt":
        need(ctypes.windll.kernel32.SetPriorityClass(ctypes.c_void_p(-1),0x4000),"priority unavailable")
        kw.update(creationflags=sp.CREATE_NO_WINDOW|sp.BELOW_NORMAL_PRIORITY_CLASS)
    else:
        os.nice(10)
    groups=[("synthetic",synthetic())]
    if args.reference:
        groups.append(("mapped",load(args.reference,args.patch)))
    overlay=HERE.parents[1]
    with tempfile.TemporaryDirectory(dir=overlay if overlay.is_relative_to(ROOT/"private") else None) as temp:
        exe=Path(temp)/("special.exe" if os.name=="nt" else "special")
        env=dict(os.environ,TEMP=temp,TMP=temp,TMPDIR=temp)
        built=sp.run([args.compiler,"-std=c++20","-O0","-ffp-contract=off","-Wall","-Wextra","-Werror",
                "-I",overlay,"-I.","-Iruntime/ppc",HERE/"special_replay.cpp","-o",exe],
               env=env,cwd=ROOT,capture_output=True,text=True,timeout=300,**kw)
        need(built.returncode==0, "compiler error "+(built.stderr+built.stdout)[:1400])
        for name,plans in groups:
            need(sorted((a,k) for a,k,*_ in plans)==[(a,k) for a in (0,1) for k in range(3)],"matrix")
            text="".join(" ".join(map(str,(air,k,len(w),g,d,*w)))+"\n" for air,k,g,d,w in plans)
            proc=sp.run([exe],input=text,capture_output=True,text=True,cwd=temp,env=env,timeout=90,**kw)
            need(proc.returncode==0 and not proc.stderr, "probe failed "+proc.stderr[:180])
            counts=list(map(int,proc.stdout.split()))
            frames=sum((32 if k else 24)*({0:3,1:8,2:16}[k]+len(w)+7) for _,k,_,_,w in plans)
            need(counts==[176,frames,480,144,96,80,96,32,80,176],"incomplete replay "+str(counts))
            print(json.dumps(dict(source=name,cases=counts[0],checked_frames=frames,rewinds=counts[2],
                corrected_frames=7*counts[2],releases=counts[3],spawns=counts[4],hits=counts[5],
                recovery=counts[6],expiration=counts[7],interruptions=counts[8],turns=counts[9],
                binary=hashlib.sha256(exe.read_bytes()).hexdigest(),title_validated=False,approved=False)))


if __name__=="__main__":
    main()
