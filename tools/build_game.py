"""From the player's own .wua to the game running without a picture, in one command. Everything stays on this PC.

    python tools/build_game.py --game "D:/games/Smash 4.wua"                 # all steps; carries on where it left off
    python tools/build_game.py --game ... --script input.txt --frames 3600   # with another input script
    python tools/build_game.py --clean                                       # deletes what this made, nothing else

Steps: take cross_f.rpx out of the .wua, check it is the right version, turn it into C++, compile it, play the same
input twice and compare every frame. The result goes to private/evidence/report.txt: counts and hashes, no game data.
It uses no network and no window, and runs at low priority. Needs Clang, CMake and Ninja on PATH.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
import datetime
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys
import time

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import check_smash4_dump  # noqa: E402

WINDOWS = os.name == "nt"
EXE = ".exe" if WINDOWS else ""
IDLE = """s4 input script 1
# Nobody touches anything. Only for the first start.
0 1 gamecube none 0 0 0 0 0 0
0 2 gamecube none 0 0 0 0 0 0
"""
NEEDS_GB = 10          # a guess with room to spare: about 1.3 GB of C++, then objects and the program


class Failed(Exception):
    pass


def memory_gb():
    try:
        if WINDOWS:
            import ctypes

            class Status(ctypes.Structure):
                _fields_ = [("size", ctypes.c_ulong), ("load", ctypes.c_ulong)] + [(n, ctypes.c_ulonglong) for n in "abcdefg"]
            s = Status()
            s.size = ctypes.sizeof(s)
            ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(s))
            return s.b / 2**30                                   # free right now
        return os.sysconf("SC_AVPHYS_PAGES") * os.sysconf("SC_PAGE_SIZE") / 2**30
    except (OSError, ValueError, AttributeError):
        return 4.0


def run(args, log, **more):
    """Runs a program quietly, at low priority. Its output goes to a file."""
    more.update({"creationflags": 0x00004000 | 0x08000000} if WINDOWS else {"preexec_fn": lambda: os.nice(10)})   # no window
    log.parent.mkdir(parents=True, exist_ok=True)
    with open(log, "wb") as out:
        return subprocess.run([str(a) for a in args], stdout=out, stderr=subprocess.STDOUT, **more).returncode


def tail(path, lines=25):
    return "\n".join(path.read_text("utf-8", "replace").splitlines()[-lines:])


def git(*args):
    try:
        return subprocess.run(["git", "-C", str(ROOT), *args], capture_output=True, text=True).stdout.strip()
    except OSError:
        return ""


def compare(a, b, expected=None):
    """None if both logs are complete and the same, otherwise what is wrong."""
    x, y = (p.read_text("ascii").splitlines() for p in (a, b))
    for n, (p, q) in enumerate(zip(x, y)):
        if p != q:
            names = ["frame", "pictures", "memory", "threads", "drawn", "heard"]
            if p[:1].isdigit() and q[:1].isdigit():
                which = [k for k, s, t in zip(names, p.split(), q.split()) if s != t]
                return "frame %s differs first: %s" % (p.split()[0], ", ".join(which))
            return "line %d differs: %r and %r" % (n + 1, p, q)
    if len(x) != len(y):
        return "one run is shorter"
    if not x or x[-1] != "complete":
        return "both runs stopped at the same place: " + (x[-1] if x else "nothing written")
    if len(x) < 13 or x[0] != "s4 frame log 1" or x[10] != "frame pictures memory threads drawn heard":
        return "missing or incorrect frame log header"
    if not re.fullmatch(r"from [0-9]{1,9}", x[7]) or not re.fullmatch(r"frames [0-9]{1,9}", x[8]):
        return "missing frame range"
    start, end = int(x[7].split()[1]), int(x[8].split()[1])
    if expected is not None and expected != (start, end):
        return "frame range differs from request"
    rows = x[11:-1]
    if rows and re.fullmatch(r"restores \d+ different 0", rows[-1]):
        rows.pop()
    if end <= start or len(rows) != end - start:
        return "incorrect frame count"
    for n, row in enumerate(rows, start):
        if not row.startswith(str(n) + " ") or not re.fullmatch(r"\d+ \d+(?: [0-9A-F]{16}){4}", row):
            return "wrong or invalid frame %s" % n
    return None


def ownership(folder, paths, clean):
    """Only a fresh output set can be claimed. Never adopt another project's build."""
    marker = folder / ".s4-build-owner"
    for item in [marker, *paths, folder / "evidence", folder / "dumps", folder / "logs"]:
        if item.is_symlink() or item.resolve() != item:
            raise Failed("an output path redirects outside its expected location")
    token = "s4-build-v1\n" + str(folder) + "\n"
    if marker.exists():
        if not marker.is_file() or marker.read_text("utf-8") != token:
            raise Failed("this folder does not match its build marker")
    elif clean:
        raise Failed("no build ownership marker here, refusing cleanup")
    elif not any(item.exists() for item in paths):
        with marker.open("x", encoding="utf-8") as out:
            out.write(token)
    return marker


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--game", type=pathlib.Path, help="your .wua")
    ap.add_argument("--script", type=pathlib.Path, help="what the players press; without it, nothing")
    ap.add_argument("--frames", type=int, default=3600)
    ap.add_argument("--from-frame", type=int, default=0, help="write hashes only from this frame on")
    ap.add_argument("--jobs", type=int, default=0)
    ap.add_argument("--folder", type=pathlib.Path, default=ROOT / "private")
    ap.add_argument("--build-only", action="store_true", help="stop after compiling (Task 5)")
    ap.add_argument("--fast", action="store_true", help="without the check for wrong returns")
    ap.add_argument("--other-file", action="store_true", help="for tests: accept a program that is not the target")
    ap.add_argument("--clean", action="store_true")
    args = ap.parse_args()
    p = args.folder.resolve()
    made = [p / "generated", p / "build", p / "dumps/cross_f.rpx", p / "evidence/run1.txt", p / "evidence/run2.txt"]
    if args.clean:
        marker = ownership(p, made, True)
        for f in made:
            if f.is_dir():
                shutil.rmtree(f)
            elif f.exists():
                f.unlink()
        marker.unlink()
        print("deleted: generated code, build and frame logs. Your .wua and the report are untouched")
        return 0
    if not args.game or not args.game.is_file():
        raise Failed("say where your .wua is: --game <file>")
    if args.script and not args.script.is_file():
        raise Failed("no such input script")
    p.mkdir(parents=True, exist_ok=True)
    if p == ROOT or (ROOT in p.parents and subprocess.run(["git", "-C", str(ROOT), "check-ignore", "-q", str(p / "x")]).returncode):
        raise Failed("git does not ignore %s. Nothing from the game may be written there" % p)
    if shutil.disk_usage(p).free < NEEDS_GB * 2**30 and not args.other_file:
        raise Failed("needs %d GB free on this disk" % NEEDS_GB)
    for tool in ("clang", "clang++", "cmake", "ninja"):
        if not shutil.which(tool):
            raise Failed("%s is not on PATH. See docs/TASK-4.md" % tool)
    ownership(p, made, False)
    jobs = args.jobs or max(1, min((os.cpu_count() or 2) - 1, int(memory_gb() / 1.5)))
    revision = (git("rev-parse", "--short", "HEAD") or "unknown") + ("-changed" if git("status", "--porcelain", "--untracked-files=no") else "")
    report = {"Date": datetime.date.today().isoformat(), "Revision": revision, "Platform": sys.platform, "Jobs": jobs}
    report["Scope"] = "other file" if args.other_file else "target update"
    report["Check"] = "build only" if args.build_only else ("scripted replay" if args.script else "idle replay")
    complete = False
    logs = p / "logs"

    def step(name, start):
        print("%-34s %s" % (name, datetime.timedelta(seconds=int(time.time() - start))), flush=True)

    try:
        t = time.time()
        build = p / "build"
        common = ["-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_C_COMPILER=clang", "-DCMAKE_CXX_COMPILER=clang++"]
        if run(["cmake", "-S", ROOT, "-B", build / "tools", *common], logs / "tools.txt") or run(["cmake", "--build", build / "tools"], logs / "tools.txt"):
            raise Failed("the small tools do not compile:\n" + tail(logs / "tools.txt"))
        rpx = p / "dumps/cross_f.rpx"
        rpx.parent.mkdir(exist_ok=True)
        if run([build / "tools" / ("wua_get" + EXE), args.game.resolve(), "code/cross_f.rpx", rpx], logs / "wua.txt"):
            raise Failed(tail(logs / "wua.txt"))
        import hashlib
        report["Program sha1"] = hashlib.sha1(rpx.read_bytes()).hexdigest()
        if report["Program sha1"] != check_smash4_dump.KNOWN and not args.other_file:
            raise Failed("the .wua does not hold update v304 (USA): sha1 " + report["Program sha1"])
        step("1. program found and checked", t)

        t = time.time()
        gen = p / "generated"
        code = run([sys.executable, ROOT / "recomp/recomp.py", rpx, gen, "--jobs", min(jobs, 4)], logs / "recomp.txt")
        facts = json.loads((gen / "report.json").read_text()) if (gen / "report.json").exists() else {}
        for k in ("functions", "instructions", "files"):
            report["Generated " + k] = facts.get(k)
        if code:
            raise Failed("the recompiler did not finish cleanly:\n" + tail(logs / "recomp.txt"))
        step("2. turned into C++", t)

        t = time.time()
        game = build / "game"
        if run(["cmake", "-S", ROOT, "-B", game, *common, "-DS4_GENERATED=" + gen.as_posix(), "-DS4_REVISION=" + revision,
                "-DS4_CHECK_RETURNS=" + ("OFF" if args.fast else "ON")], logs / "configure.txt"):
            raise Failed("CMake failed:\n" + tail(logs / "configure.txt"))
        # Only link the requested game. Each fixture program would link a
        # second copy of every generated object in a full build.
        if run(["cmake", "--build", game, "-j", jobs, "--target", "headless", "--", "-k", "0"], logs / "compile.txt"):
            text = (logs / "compile.txt").read_text("utf-8", "replace")
            report["Files that do not compile"] = len(re.findall(r"^FAILED: ", text, re.M))
            errors = [line for line in text.splitlines() if "error:" in line][:10]
            raise Failed("it does not all compile:\n" + "\n".join(errors or [tail(logs / "compile.txt")]))
        report["Compiled"] = "all %s files, linked" % facts.get("files")
        step("3. compiled", t)
        if args.build_only:
            complete = True
            return 0

        t = time.time()
        proof = p / "evidence"
        proof.mkdir(exist_ok=True)
        script = args.script.resolve() if args.script else proof / "idle.txt"
        if not args.script:
            script.write_text(IDLE, "ascii")
        shutil.copyfile(script, proof / "input.txt") if script != proof / "input.txt" else None
        report["Frames asked for"] = args.frames
        codes = []
        for n in (1, 2):
            out = proof / ("run%d.txt" % n)
            out.unlink(missing_ok=True)
            # Short names relative to the folder: Windows gives them to the program in an old code page
            codes.append(run([game / ("headless" + EXE), "--image", "generated/image.bin", "--game", args.game.resolve(), "--script", "evidence/input.txt",
                              "--frames", args.frames, "--from", args.from_frame, "--log", "evidence/run%d.txt" % n], logs / ("run%d.txt" % n), cwd=p))
            if not out.exists():
                raise Failed("the game did not start:\n" + tail(logs / ("run%d.txt" % n)))
        a, b = proof / "run1.txt", proof / "run2.txt"
        for line in a.read_text("ascii").splitlines():
            k, _, v = line.partition(" ")
            if k in ("build", "script", "start_time", "system_functions_missing"):
                report["Run " + k] = v
        done = [line.split() for line in a.read_text("ascii").splitlines() if line[:1].isdigit()]
        report["Frames completed"] = int(done[-1][0]) + 1 if done else 0
        report["Pictures shown by the game"] = int(done[-1][1]) if done else 0
        wrong = compare(a, b, (args.from_frame, args.frames))
        step("4. played twice", t)
        if any(codes) or wrong:
            last = tail(logs / "run1.txt", 40)
            said = [line for line in last.splitlines() if line.startswith(("Not written yet", "STOPPED"))]
            report["Two runs"] = wrong or "the same"
            raise Failed((wrong or "the game stopped") + "\n" + ("\n".join(said) or last))
        report["Two runs"] = "the same on every frame"
        complete = True
        return 0
    except Failed as e:
        report["Stopped"] = str(e)
        raise
    finally:
        report["Result"] = "DONE" if complete else "NOT DONE"
        (p / "evidence").mkdir(exist_ok=True)
        (p / "evidence/report.txt").write_text("".join("%s: %s\n" % kv for kv in report.items()), "utf-8")
        print("report: %s" % (p / "evidence/report.txt"))


if __name__ == "__main__":
    try:
        sys.exit(main())
    except Failed as e:
        print("STOPPED: %s" % e, file=sys.stderr)
        sys.exit(1)
