"""What tools/card_check.py and tools/run_evidence.py say about made-up runs. Run: python tests/driver/test_card_check.py
SPDX-License-Identifier: GPL-3.0-or-later"""
import argparse
import contextlib
import io
from pathlib import Path
import struct
import sys
import tempfile
import unittest
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
sys.dont_write_bytecode = True
import card_check
import run_evidence as evidence

SCRIPT = (ROOT / "tools/native-preview/GamePad-Pro.txt").read_text()
CONTROL = (ROOT / "tools/native-preview/control-no-first-plus.txt").read_text()


def log(frames=3530, first=0, change=None, header=None, end="complete\n", keep=lambda f: True, extra=""):
    values = dict(revision="r", build="Release", platform="p", start_memory="0" * 16, script="A" * 16, start_time="0", system_functions_missing="0")
    values.update({"from": str(first), "frames": str(frames)})
    values.update(header or {})
    lines = ["s4 frame log 1", *(f"{k} {values[k]}" for k in evidence.HEADER), "frame " + " ".join(evidence.FIELDS)]
    for f in range(first, frames):
        if keep(f):
            row = [str(f), str(f + 1)] + [f"{f * 7 + k:016X}" for k in range(4)]
            if change and change[0] <= f:
                row[1 + evidence.FIELDS.index(change[1])] = "9" if change[1] == "pictures" else "F" * 16
            lines.append(" ".join(row))
    return "\n".join(lines) + "\n" + extra + end


def picture(path, color=0x40, size=(8, 4), cut=0, spot=None):
    w, h = size
    pixels = bytearray(bytes((color, color, color, 255)) * (w * h))
    if spot is not None:
        pixels[spot * 4] = 255
    head = b"BM" + struct.pack("<I4xI", 54 + len(pixels), 54) + struct.pack("<IiiHH", 40, w, -h, 1, 32) + bytes(24)
    path.parent.mkdir(exist_ok=True)
    path.write_bytes((head + bytes(pixels))[: 54 + len(pixels) - cut])


def screens(last=3530, tv=lambda f: ("new", 700, 1), pad=lambda f: ("new", 300, 0), keep=lambda f: True):
    return "\n".join([evidence.SCREENS] + [" ".join(map(str, (f, 1, *tv(f), *pad(f)))) for f in range(last) if keep(f)]) + "\n"


class Folder(unittest.TestCase):
    def setUp(self):
        place = tempfile.TemporaryDirectory()
        self.addCleanup(place.cleanup)
        self.at = Path(place.name)

    def file(self, name, text):
        path = self.at / name
        path.parent.mkdir(exist_ok=True, parents=True)
        path.write_text(text)
        return path


class Logs(Folder):
    def read(self, *a, **k):
        return evidence.Log(self.file("frames.txt", log(*a, **k)))

    def problem(self, words, *a, **k):
        problems = self.read(*a, **k).problems
        self.assertTrue(any(words in p for p in problems), problems)

    def test_a_whole_one(self):
        self.assertEqual(self.read(100).problems, [])
        self.assertEqual(self.read(100, extra="restores 9 different 0\n").problems, [])

    def test_what_is_wrong_with_the_others(self):
        self.problem("does not say complete", 100, end="")
        self.problem("something after the end", 100, end="complete\nmore\n")
        self.problem("frame 51 comes after 49", 100, keep=lambda f: f != 50)
        self.problem("should have frames 0 to 99", 100, keep=lambda f: f < 90)
        self.problem("line 21 is not a frame", 100, extra="", keep=lambda f: f < 9, end="9 10 12\n")
        self.problem("revision is there twice", 100, header={"revision": "r\nrevision s"})
        self.problem("restores 9 different 1", 100, extra="restores 9 different 1\n")
        self.assertIn("no frames.txt", evidence.Log(self.at / "none").problems)
        self.assertIn("not a frame log", evidence.Log(self.file("other", "hello\n")).problems)

    def test_the_first_difference_by_field(self):
        a = self.read(100)
        b = evidence.Log(self.file("b", log(100, change=(40, "threads"))))
        good, lines, first = evidence.compare_logs(a, b)
        self.assertEqual((good, first), (False, 40))
        self.assertIn("first difference in frame 40: threads", lines[-1])

    def test_the_same_route(self):
        a = self.read(100)
        self.assertTrue(evidence.compare_logs(a, evidence.Log(self.file("b", log(100, header={"revision": "older"}))))[0])
        for key in evidence.SAME_ROUTE:
            if key in ("from", "frames"):
                continue
            self.assertFalse(evidence.compare_logs(a, evidence.Log(self.file("b", log(100, header={key: "7"}))))[0], key)
        self.assertFalse(evidence.compare_logs(a, evidence.Log(self.file("b", log(100, end=""))))[0])

    def test_a_shorter_reference_is_only_a_part(self):
        a, b = self.read(100), evidence.Log(self.file("b", log(60)))
        self.assertFalse(evidence.compare_logs(a, b)[0])
        good, lines, _ = evidence.compare_logs(a, b, whole=False)
        self.assertTrue(good)
        self.assertIn("equal in part: frames 0 to 59, 60 of 100 here and 60 in the reference", lines[-1])

    def test_one_frame_or_none_in_common(self):
        a = self.read(100)
        self.assertIn("1 of 100", evidence.compare_logs(a, evidence.Log(self.file("b", log(1))), whole=False)[1][-1])
        self.assertFalse(evidence.compare_logs(a, evidence.Log(self.file("b", log(200, first=150))), whole=False)[0])

    def test_until(self):
        a, b = self.read(100), evidence.Log(self.file("b", log(100, change=(40, "drawn"), header={"script": "B" * 16})))
        self.assertTrue(evidence.compare_logs(a, b, whole=False, until=40)[0])
        self.assertFalse(evidence.compare_logs(a, b, whole=False, until=41)[0])

    def test_prefix_requires_a_clean_log_and_full_requested_span(self):
        a = self.read(15)
        for data in (log(11), log(15, end=""), log(15, first=1), log(15, header={"start_time": "1"}),
                     log(15, extra="restores 4 different 1\n"), log(15, extra="restores 4 different 0\n" * 2)):
            b = evidence.Log(self.file("b", data))
            self.assertFalse(evidence.compare_logs(a, b, whole=False, until=14)[0])
        for key in ("from", "frames", "start_memory", "start_time", "script", "system_functions_missing"):
            self.problem("invalid " + key, 15, header={key: "bad"})


class Screens(Folder):
    def judge(self, script=SCRIPT, last=3530, samples=(), gamepad=False, sparse=False, static=(), **k):
        self.file("screens.txt", screens(last, **k))
        rows = evidence.read_screens(self.at)
        self.assertIsNotNone(rows)
        return evidence.judge(rows, evidence.stretches(script, 2940, last - 1), samples, gamepad, sparse, static)

    def test_the_parts_of_both_scripts(self):
        self.assertEqual(evidence.stretches(SCRIPT, 2940, 3649), [("PLAYING", 2940, 3189), ("PAUSED", 3210, 3399), ("PLAYING", 3420, 3459), ("PAUSED", 3480, 3649)])
        self.assertEqual(evidence.stretches(CONTROL, 2940, 3649), [("PLAYING", 2940, 3399), ("PAUSED", 3420, 3459), ("PLAYING", 3480, 3649)])
        self.assertEqual(evidence.stretches(card_check.timed_inputs(), 2940, 10499)[-1], ("PLAYING", 3670, 10499))

    def test_a_good_run(self):
        good, lines, first = self.judge()
        self.assertTrue(good and first is None)
        self.assertIn("PAUSED 3210-3399, tv: 190 frames, 190 new pictures", lines)

    def test_the_two_paused_frames(self):
        for frame in (3230, 3520):
            good, _, first = self.judge(tv=lambda f: ("new", 0 if f == frame else 700, 1))
            self.assertEqual((good, first), (False, (frame, "tv is black")))

    def test_nothing_and_old(self):
        self.assertEqual(self.judge(tv=lambda f: ("empty", -1, 0) if f == 3300 else ("new", 700, 1))[2], (3300, "tv has no picture"))
        self.assertEqual(self.judge(tv=lambda f: ("old", -1, 0) if 3250 <= f < 3350 else ("new", 700, 1))[2], (3250, "tv gets nothing new for 100 frames"))
        self.assertTrue(self.judge(tv=lambda f: ("old", -1, 0) if f == 3250 else ("new", 700, 1))[0])
        self.assertEqual(self.judge(samples=(1500,), tv=lambda f: ("old", -1, 0) if f == 1500 else ("new", 700, 1))[2], (1500, "tv was asked for: old"))

    def test_a_picture_that_stands_still(self):
        still = lambda a, b: lambda f: ("new", 700, int(not a <= f < b))
        self.assertTrue(self.judge(tv=still(3210, 3400))[0], "a pause may")
        self.assertEqual(self.judge(tv=still(3000, 3050))[2], (3000, "tv stands still for 51 frames while playing"))
        self.assertTrue(self.judge(tv=still(3000, 3050), static=[(2990, 3060)])[0], "a known one may")

    def test_black_loading_screens_are_fine(self):
        self.assertTrue(self.judge(tv=lambda f: ("new", 0 if f < 1400 else 700, 1))[0])

    def test_frames_that_were_not_drawn(self):
        self.assertEqual(self.judge(keep=lambda f: f != 3000)[2], (3000, "this frame was not drawn"))
        self.assertEqual(self.judge(keep=lambda f: f < 3500)[2], (3500, "this frame was not drawn"))
        self.assertEqual(self.judge(keep=lambda f: not 3400 < f < 3470)[2], (3420, "this frame was not drawn"))
        self.assertEqual(self.judge(keep=lambda f: False)[2], (2940, "nothing of the match was drawn"))
        near = {f - k for f in (3230, 3520) for k in range(3)}
        self.assertTrue(self.judge(sparse=True, samples=(3230, 3520), keep=lambda f: f in near)[0])
        self.assertFalse(self.judge(sparse=True, samples=(3000,), keep=lambda f: f in near)[0])
        self.assertFalse(self.judge(sparse=True, samples=(3230, 3520), keep=lambda f: f in near and f < 3500)[0])
        self.assertEqual(self.judge(sparse=True, samples=(1500,), keep=lambda f: 1497 < f < 1501)[2], (2940, "nothing of the match was drawn"))
        play = {f - k for f in (3000, 3100) for k in range(3)}
        self.assertTrue(self.judge(sparse=True, samples=(3000, 3100), keep=lambda f: f in play)[0])
        self.assertEqual(self.judge(sparse=True, samples=(3000, 3100), keep=lambda f: f in play, tv=lambda f: ("new", 700, int(f == 2998)))[2], (2999, "tv is the same in every sample while playing"))

    def test_the_gamepad_only_when_asked(self):
        black = lambda f: ("new", 0, 0)
        self.assertTrue(self.judge(pad=black)[0])
        self.assertEqual(self.judge(pad=black, gamepad=True)[2], (2940, "gamepad is black"))

    def test_the_timed_match(self):
        black = lambda a, b: lambda f: ("new", 0 if a <= f < b else 700, 1)
        parts = evidence.stretches(card_check.timed_inputs(), 2940, 10499)
        for a, b, good in ((10640, 10660, True), (9000, 9001, False)):
            self.file("screens.txt", screens(12101, tv=black(a, b)))
            self.assertEqual(evidence.judge(evidence.read_screens(self.at), parts)[0], good)

    def test_the_rematch_comes_after_the_same_match(self):
        first, both = card_check.timed_inputs().splitlines(), card_check.timed_inputs(True).splitlines()
        self.assertEqual(both[:len(first)], first)
        frames = [int(line.split()[0]) for line in both[1:]]
        self.assertEqual(frames, sorted(frames))
        added = [line.split() for line in both[len(first):]]
        self.assertGreater(int(added[0][0]), 12100)
        self.assertIn(["12900", "1", "gamepad", "plus"] + ["0"] * 6, added)
        held = {}
        for line in added:
            held[line[1]] = line[3:]
        self.assertEqual({tuple(v) for v in held.values()}, {("none",) + ("0",) * 6})
        samples = [int(f) for f in card_check.REMATCH_SAMPLES.split(",")]
        self.assertEqual(samples, sorted(samples))
        self.assertEqual(evidence.stretches("\n".join(both), 2940, 10499), evidence.stretches("\n".join(first), 2940, 10499))

    def test_other_files(self):
        self.assertIsNone(evidence.read_screens(self.at))
        self.file("screens.txt", "frame lit_per_1000 changed\n1 2 3\n")
        self.assertIsNone(evidence.read_screens(self.at))
        good = "5 1 new 700 1 empty -1 0"
        self.file("screens.txt", f"{evidence.SCREENS}\n{good}\n")
        self.assertEqual(list(evidence.read_screens(self.at)), [5])
        for line in (good, "6 1 new 1001 1 empty -1 0", "6 1 new 700 2 empty -1 0", "6 1 fresh 700 1 empty -1 0", "6 1 new 700", "4 1 new 700 1 empty -1 0", "x 1 new 700 1 empty -1 0"):
            self.file("screens.txt", f"{evidence.SCREENS}\n{good}\n{line}\n")
            self.assertIsNone(evidence.read_screens(self.at), line)


class Pictures(Folder):
    def test_white_scene_with_a_moving_hud_needs_visual_review(self):
        picture(self.at / "pictures/12-tv.bmp", color=245)
        picture(self.at / "pictures/12-gamepad.bmp", color=244, spot=0)
        picture(self.at / "pictures/13-tv.bmp", color=0)
        path = self.at / "pictures/12-tv.bmp"
        data = bytearray(path.read_bytes())
        data[-4:] = bytes((255, 255, 0, 255))
        path.write_bytes(data)
        with contextlib.redirect_stdout(io.StringIO()) as output:
            self.assertEqual(card_check.look_at_samples(self.at, [12], ("tv", "gamepad"), []), [])
            self.assertEqual(card_check.look_at_samples(self.at, [13], ("tv",), []), [(13, "tv picture is blank")])
        self.assertEqual(output.getvalue().splitlines(), ["REVIEW frame 12 tv: 96.88% near-white pixels"])

    def test_missing_cut_and_blank(self):
        for name, k in (("10-tv", {}), ("20-tv", {"cut": 5}), ("30-tv", {"color": 0}), ("40-tv", {"color": 0})):
            picture(self.at / f"pictures/{name}.bmp", **k)
        self.assertEqual(card_check.look_at_samples(self.at, [10, 20, 30, 40, 50], ("tv",), [(40, 45)]),
                         [(20, "tv: not a whole picture"), (30, "tv picture is blank"), (50, "no tv picture")])

    def test_two_folders(self):
        for run, color in (("a", 0x40), ("b", 0x42), ("c", 0x80)):
            (self.at / run).mkdir()
            picture(self.at / run / "pictures/10-tv.bmp")
            picture(self.at / run / "pictures/20-tv.bmp", color)
        good, lines, first = evidence.compare_folders(self.at / "a", self.at / "b")
        self.assertTrue(good, lines)
        good, lines, first = evidence.compare_folders(self.at / "a", self.at / "c")
        self.assertEqual((good, first), (False, (20, "tv")))
        self.assertIn("100.00% of it differs, by up to 64 of 255", lines[1])
        self.assertTrue(evidence.compare_folders(self.at / "a", self.at / "c", until=20)[0])
        self.assertFalse(evidence.compare_folders(self.at / "a", self.at / "none")[0])

    def test_one_pixel(self):
        for run, spot in (("a", None), ("b", 9)):
            (self.at / run).mkdir()
            picture(self.at / run / "pictures/10-tv.bmp", size=(64, 64), spot=spot)
        self.assertTrue(evidence.compare_folders(self.at / "a", self.at / "b")[0], "one of 4,096 is an edge, not a fault")
        self.assertEqual(evidence.compare_pictures(self.at / "a/pictures/10-tv.bmp", self.at / "b/pictures/10-tv.bmp")[1:], (191, (9, 0, 9, 0)))

    def test_matching_subset_is_not_enough(self):
        a, b = self.at / "a", self.at / "b"
        for folder in (a, b):
            folder.mkdir()
            picture(folder / "pictures/10-tv.bmp")
        picture(a / "pictures/20-tv.bmp")
        for x, y in ((a, b), (b, a)):
            good, _, first = evidence.compare_folders(x, y)
            self.assertEqual((good, first), (False, (20, "tv")))
            self.assertTrue(evidence.compare_folders(x, y, until=20)[0])


class Verdict(Folder):
    def run_it(self, frames=3530, code=0, samples=(3230, 3520), console=(), change=lambda run: None, **k):
        run = self.at / "run"
        run.mkdir(exist_ok=True)
        (run / "frames.txt").write_text(log(frames))
        (run / "screens.txt").write_text(screens(frames))
        for f in samples:
            picture(run / f"pictures/{f}-tv.bmp")
        change(run)
        args = argparse.Namespace(where="card", frames=frames, fixture=False, script_is_known=True, gamepad=False, sample_only=False, timed_match=False, static=[], black=[], before=None, same_as=None, shares_start_with=None)
        vars(args).update(k)
        lines = ["drawing on A Card", "DRAWN 90 of 100 draws, 5 streamed vertices, 1.0 s spent drawing", "APPROXIMATE 4 draws with an anisotropic filter or four texels of exchanged channels", "SINCE frame 1501 left out: something", *console]
        said = io.StringIO()
        with contextlib.redirect_stdout(said):
            result = card_check.verdict(run, args, code, SCRIPT, list(samples), lines)
        return result, said.getvalue()

    def test_good(self):
        result, said = self.run_it()
        self.assertEqual(result, 0, said)
        self.assertIn("RESULT card, device: A Card. 90 draws made, 4 of them approximate, 10 left out since frame 1501. No failure found", said)

    def test_speed_only_when_every_frame_was_drawn(self):
        times = lambda run: (run / "times.txt").write_text(evidence.TIMES + "\n" + "".join(f"{f} {9 if f < 2903 else 5}.000 1.000 1.000 1.000\n" for f in range(1, 3530)))
        said = self.run_it(change=times)[1]
        self.assertIn("SPEED start, menus and loading, frames 1-2902: p50 9.00,", said)
        self.assertIn("SPEED first match with its pauses, most of it drawn for the first time, frames 2903-3529: p50 5.00,", said)
        self.assertIn("SPEED the whole run, frames 1-3529: p50 9.00,", self.run_it(change=times, script_is_known=False)[1])
        self.assertNotIn("SPEED", self.run_it(change=times, sample_only=True)[1])
        self.assertNotIn("SPEED not measured", said)

    def test_speed_rejects_times_outside_the_run(self):
        def extra(run):
            (run / "times.txt").write_text(evidence.TIMES + "\n" + "".join(
                f"{f} {5 if f < 3530 else 50}.000 1.000 1.000 1.000\n" for f in range(3522, 3545)))
        for known in (True, False):
            result, said = self.run_it(change=extra, script_is_known=known)
            self.assertEqual(result, 0, said)
            self.assertIn("SPEED not measured", said)
            self.assertNotIn("p95", said)

    def test_scene_clearing_never_reports_a_normal_pass(self):
        result, said = self.run_it(clear_signed_scene=True, console=("SCENE CLEARS 3, diagnostic only",))
        self.assertEqual(result, 0, said)
        self.assertIn("DIAGNOSTIC ONLY", said)
        self.assertNotIn("PASS", said)
        result, said = self.run_it(clear_signed_scene=True)
        self.assertEqual(result, 1, said)
        self.assertIn("missing scene clear count", said)

    def test_automatic_scene_clear_marks_the_preview_as_diagnostic(self):
        result, said = self.run_it(console=("SCENE CLEARS 3, diagnostic only",))
        self.assertEqual(result, 0, said)
        self.assertIn("DIAGNOSTIC ONLY", said)

    def test_the_first_failure(self):
        def change(run):
            picture(run / "pictures/3520-tv.bmp", 0)
            (run / "screens.txt").write_text(screens(3530, tv=lambda f: ("new", 0 if f == 3230 else 700, 1)))
        result, said = self.run_it(change=change)
        self.assertEqual(result, 1)
        self.assertIn("First failure: frame 3230: tv is black, and 1 more", said)

    def test_a_cut_log(self):
        result, said = self.run_it(change=lambda run: (run / "frames.txt").write_text(log(3530, end="", keep=lambda f: f < 3000)))
        self.assertEqual(result, 1)
        self.assertIn("First failure: the run: it does not say complete: it ends at frame 2999", said)

    def test_too_short_to_prove_the_pauses(self):
        self.assertIn("it needs 3521 frames", self.run_it(frames=3000, samples=())[1])
        self.assertEqual(self.run_it(frames=3000, samples=(), script_is_known=False)[0], 0)
        self.assertIn("it needs 10500 frames", self.run_it(timed_match=True)[1])

    def test_missing_system_functions(self):
        self.assertEqual(self.run_it(change=lambda run: (run / "frames.txt").write_text(log(3530, header={"system_functions_missing": "2"})))[0], 1)

    def test_custom_requires_screens_and_frame_zero(self):
        for data in (evidence.SCREENS + "\n", screens(8, keep=lambda f: f != 2),
                     screens(8, tv=lambda f: ("empty", -1, 0))):
            result, _ = self.run_it(frames=8, samples=(), script_is_known=False,
                                    change=lambda run: (run / "screens.txt").write_text(data))
            self.assertEqual(result, 1)
        self.assertEqual(self.run_it(change=lambda run: (run / "frames.txt").write_text(log(first=1)))[0], 1)

    def test_draw_comparison_must_run_and_agree(self):
        summary = "COMPARED 90 draws on the card and the CPU, 0 differences"
        self.assertEqual(self.run_it(where="both", console=(summary,))[0], 0)
        for lines in ((), (summary.replace("90", "0"),), (summary.replace("0 differences", "12 differences"),),
                      ("DIFFER frame 3230 draw 2: sample", summary)):
            self.assertEqual(self.run_it(where="both", console=lines)[0], 1)

    def test_sparse_diagnostics_require_warmup(self):
        def run(exclude):
            near = {f - n for f in (3230, 3520) for n in range(3)} - exclude
            return self.run_it(sample_only=True, change=lambda p: (p / "screens.txt").write_text(screens(keep=near.__contains__)))
        self.assertEqual(run({3228})[0], 1)
        result, text = run(set())
        self.assertEqual(result, 0)
        self.assertIn("DIAGNOSTIC ONLY", text)

    def test_no_card(self):
        def change(run):
            for name in ("frames.txt", "screens.txt"):
                (run / name).unlink()
        result, said = self.run_it(code=2, samples=(), change=change, console=("NO GRAPHICS CARD: no graphics card with Vulkan 1.3",))
        self.assertEqual(result, 3)
        self.assertIn("UNAVAILABLE - NO GRAPHICS CARD: no graphics card with Vulkan 1.3", said)

    def test_references(self):
        other = self.at / "other"
        (other / "pictures").mkdir(parents=True)
        (other / "frames.txt").write_text(log(3530))
        for f in (3230, 3520):
            picture(other / f"pictures/{f}-tv.bmp")
        self.assertEqual(self.run_it(same_as=other)[0], 0)
        self.assertEqual(self.run_it(before=other / "frames.txt")[0], 0)
        self.assertEqual(self.run_it(shares_start_with=other / "frames.txt")[0], 0)
        (other / "frames.txt").write_text(log(3530, change=(3300, "drawn")))
        result, said = self.run_it(same_as=other)
        self.assertEqual(result, 1)
        self.assertIn("First failure: frame 3300: the log is not the one of the reference", said)
        (other / "frames.txt").write_text(log(3000))
        self.assertEqual(self.run_it(same_as=other)[0], 1, "a cut reference proves nothing")
        self.assertEqual(self.run_it(before=other / "frames.txt")[0], 1)
        result, said = self.run_it(shares_start_with=other / "frames.txt")
        self.assertEqual(result, 0)
        self.assertIn("SHARED START equal in part: frames 0 to 2999, 3000 of 3530 here and 3000 in the reference", said)
        picture(other / "pictures/3230-tv.bmp", 0x90)
        (other / "frames.txt").write_text(log(3530))
        self.assertIn("First failure: frame 3230: a picture is not the one of the reference", self.run_it(same_as=other)[1])


class FastBuild(unittest.TestCase):
    @mock.patch.object(card_check.subprocess, "run")
    def test_fast_cache(self, run):
        with tempfile.TemporaryDirectory() as name:
            parent = Path(name).resolve()
            source, fast = parent / "original/build/game", parent / "fast"
            dest = fast / "build/game"
            gen = parent / "original/generated"
            gen.mkdir(parents=True)
            (gen / "image.bin").touch()
            cfg = dict(CMAKE_BUILD_TYPE="Release", CMAKE_GENERATOR="Ninja", CMAKE_HOME_DIRECTORY=str(card_check.ROOT),
                       CMAKE_C_COMPILER="clang", CMAKE_CXX_COMPILER="clang++", CMAKE_MAKE_PROGRAM="ninja",
                       S4_SOURCE_SLOTS="ON", S4_BOOT_BUILD="ON", S4_CHECK_RETURNS="ON",
                       S4_GENERATED=str(gen), S4_REVISION="r1")
            for kind in ("C", "CXX", "EXE_LINKER"):
                cfg[f"CMAKE_{kind}_FLAGS"] = ""
                cfg[f"CMAKE_{kind}_FLAGS_RELEASE"] = "-O3"

            def write(folder, settings):
                folder.mkdir(exist_ok=True, parents=True)
                (folder / "build.ninja").touch()
                (folder / "CMakeCache.txt").write_text("".join(
                    f"{k}:STRING={v}\n" for k,v in dict(settings, CMAKE_CACHEFILE_DIR=str(folder)).items()))

            write(source, cfg)
            expected = dict(cfg, S4_BOOT_BUILD="OFF", S4_CHECK_RETURNS="OFF")
            write(dest, expected)
            self.assertEqual(card_check.optimized(source, fast), dest)
            for key in expected:
                with self.subTest(key):
                    write(dest, dict(expected, **{key: "different"}))
                    with self.assertRaises(SystemExit):
                        card_check.optimized(source, fast)
            (dest / "CMakeCache.txt").unlink()
            with self.assertRaises(SystemExit):
                card_check.optimized(source, fast)
            run.assert_not_called()

            def configure(command, **kwargs):
                self.assertIn("-DS4_CHECK_RETURNS=OFF", command)
                self.assertIn("-DS4_BOOT_BUILD=OFF", command)
                write(Path(command[command.index("-B")+1]), expected)
            run.side_effect = configure
            fresh = parent / "fresh"
            self.assertEqual(card_check.optimized(source, fresh), fresh / "build/game")
            run.assert_called_once()


class Speed(Folder):
    def read(self, rows, head=evidence.TIMES):
        self.file("times.txt", head + "\n" + "".join(f"{f} {ms:.3f} 1.000 2.000 3.000\n" for f, ms in rows))
        return evidence.read_times(self.at)

    def test_the_figures_of_each_part(self):
        """1 to 200 ms in 200 frames, and 5 and then 20 and 30 in the ones after them."""
        slow = {310: 20, 311: 30, 312: 20, 320: 17, 330: 16.66, 340: 20, 341: 20}
        times = self.read([(f, f) for f in range(1, 201)] + [(f, slow.get(f, 5)) for f in range(201, 401)])
        lines = evidence.speed(times, (("loading", 0, 200), ("play", 201, 1000), ("later", 2000, 3000)))
        self.assertEqual(lines, ["loading, frames 1-200: p50 100.00, p95 190.00, p99 198.00 ms, longest 200.00 ms in frame 200, 184 of 200 above 16.67 ms (92.0%), at most 184 in a row from frame 17",
                                 "play, frames 201-400: p50 5.00, p95 5.00, p99 20.00 ms, longest 30.00 ms in frame 311, 6 of 200 above 16.67 ms (3.0%), at most 3 in a row from frame 310"])

    def test_percentiles_round_up_like_the_ones_of_the_renderer(self):
        self.assertIn(": p50 2.00, p95 3.00, p99 3.00 ms, longest 3.00 ms in frame 7, 0 of 3 above", evidence.speed({7: 3, 8: 1, 9: 2}, [("x", 0, 9)])[0])

    def test_what_is_not_whole_is_not_measured(self):
        self.assertIsNone(evidence.read_times(self.at))
        self.assertEqual(self.read([(5, 1), (6, 2.5)]), {5: 1, 6: 2.5})
        for rows, head in (([], evidence.TIMES), ([(5, 1), (7, 1)], evidence.TIMES), ([(6, 1), (5, 1)], evidence.TIMES), ([(5, -1)], evidence.TIMES), ([(5, 1)], "frame ms")):
            self.assertIsNone(self.read(rows, head), rows)

    def test_the_parts_cover_the_route_once(self):
        parts = card_check.PARTS
        self.assertEqual((parts[0][1], [b[1] for b in parts[1:]]), (0, [a[2] + 1 for a in parts[:-1]]))
        self.assertEqual(parts[-1][2], card_check.PLAYED_OUT)


class Totals(unittest.TestCase):
    def test_a_new_kind_of_line_does_not_hide_the_rest(self):
        """COMPILED once came in the middle of the report, and all times and what was left out were lost after it."""
        console = ["DRAWN 1 of 9 draws", "LEFT OUT 8 old", "noise", "DRAWN 5 of 7 draws", "CARD per frame", "COMPILED 3 pipelines", "LINES 1 wide: default mode", "SOMETHING NEW",
                   "LEFT OUT 2 polygon offset", "PACE from frame 0", "TIME whole frames: p50 1 ms", "PRESENT not measured"]
        self.assertEqual(card_check.totals(console), [line for line in console[3:] if line != "SOMETHING NEW"])
        self.assertEqual(card_check.totals(["noise"]), [])


if __name__ == "__main__":
    unittest.main()
