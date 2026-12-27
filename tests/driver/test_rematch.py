"""What card_check --rematch and its two short forms ask of the game, and what they say about made-up pictures of it.
Run: python tests/driver/test_rematch.py
SPDX-License-Identifier: GPL-3.0-or-later"""
import contextlib
import hashlib
import io
from pathlib import Path
import struct
import sys
from unittest import mock
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.dont_write_bytecode = True
from test_card_check import Folder, card_check, evidence, log, screens

LOOK = [int(f) for f in card_check.LOOK_SAMPLES.split(",")]
AFTER = [f for f in LOOK if f > card_check.REMATCH]
BUTTONS = {"none", *"a b x y l r zl zr plus minus home up down left right sl sr".split()}


def paint(path, back, boxes, size=(320, 180)):
    w, h = size
    pixels = bytearray(bytes((*back, 255)) * (w * h))
    for x, y, wide, high, color in boxes:
        x, y, wide, high = x * w // 320, y * h // 180, wide * w // 320, high * h // 180
        for row in range(max(0, y), min(h, y + high)):
            pixels[(row * w + x) * 4:(row * w + x + wide) * 4] = bytes((*color, 255)) * wide
    path.parent.mkdir(exist_ok=True, parents=True)
    path.write_bytes(b"BM" + struct.pack("<I4xI", 54 + len(pixels), 54) + struct.pack("<IiiHH", 40, w, -h, 1, 32) + bytes(24) + bytes(pixels))


def tiles(seed, top, bottom):
    return [(x, y, 28, 16, tuple(60 + (seed * k + x * 7 + y * 13) * 37 % 190 for k in (1, 2, 3))) for y in range(top, bottom, 20) for x in range(4, 300, 32)]


def selection(frame):
    return (150, 190, 230), tiles(5, 24, 100) + [(10, 104, 70, 70, (40, 40, 200)), (90, 104, 70, 70, (200, 90, 40)), (100 + frame % 40, 60, 16, 20, (255, 255, 255))]


def stage_screen(frame):
    return (90, 60, 30), tiles(11, 10, 130) + [(200, 135, 100, 40, (20, 220, 220))]


def results(frame):
    return (30, 120, 60), tiles(17, 40, 170)


def black(frame):
    return (0, 0, 0), []


def match(frame, stage=0, still=False):
    t = 0 if still else frame
    floor = [(0, 30, 320, 65, (120, 50, 70)), (0, 150, 320, 8, (60, 60, 200)), (120, 90, 80, 6, (60, 200, 60))] if stage == 0 else [(20, 140, 280, 40, (90, 160, 90)), (0, 0, 320, 60, (230, 200, 150))]
    movers = [((t * 3) % 280, 120, 14, 24, (40, 160, 40)), (280 - (t * 5) % 270, 100, 14, 20, (180, 60, 60)), (270 + t % 20, 8, 20, 12, (255, 255, 255))]
    hud = [(72, 145, 24, 24, (90, 200, 250)), (98, 152, 14, 16, (240, 240, 240)), (112, 146, 20, 20, (20, 20, 120)),
           (192, 145, 24, 24, (200, 150, 90)), (218, 152, 14, 16, (240, 240, 240)), (232, 146, 20, 20, (160, 60, 30))]
    return (10, 10, 10) if stage == 0 else (200, 170, 120), floor + movers + hud


def known(frame):
    """The part of the route that somebody has seen."""
    return stage_screen(frame) if frame < 2600 else match(frame) if frame <= 10580 else results(frame) if frame < 12500 else selection(frame)


class Inputs(unittest.TestCase):
    def test_what_the_real_run_proved_stays_as_it_was(self):
        both = card_check.timed_inputs(True)
        start = both[:both.index("\n12900 ") + 1]
        self.assertEqual(hashlib.sha256(start.encode()).hexdigest(), "20419b8cbc8080be27049ca8f9272645f98117c652e8d9e7a5256ed0ad781f40")
        self.assertTrue(start.startswith(card_check.timed_inputs()))

    def test_no_press_that_could_undo_the_second_match(self):
        """at + 230 is the earliest a clock can start. A Plus after it pauses, and B leaves the stage screen."""
        for text, at in ((card_check.timed_inputs(True), card_check.REMATCH), (card_check.short_inputs(), card_check.SHORT)):
            added = [line.split() for line in text.splitlines()[1:] if int(line.split()[0]) >= at]
            presses = [int(line[0]) for line in added if "plus" in line[3]]
            self.assertEqual(presses, [at, at + 160])
            self.assertLess(presses[-1] + 8, at + 230)
            self.assertEqual({line[3] for line in added}, {"plus", "a", "none"})
            first = min(int(line[0]) for line in added if line[3] == "a")
            self.assertGreater(first, at + 57, "the stage screen comes at + 58")

    def test_the_way_from_the_selection_is_the_one_of_the_first_match(self):
        replay = (card_check.ROOT / "tools/native-preview/GamePad-Pro.txt").read_text().splitlines()[1:]
        first = [(int(line.split()[0]) - 2410, line.split()[1:]) for line in replay if 2410 <= int(line.split()[0]) < 3190]
        again = [(int(line.split()[0]) - 7000, line.split()[1:]) for line in card_check.start_again(7000)]
        self.assertEqual(again[:len(first) - 4], [x for x in first if x[0] not in (40, 46)])
        self.assertEqual({x[0] for x in first} - {x[0] for x in again}, {40, 46})

    def test_the_game_can_read_them(self):
        for text in (card_check.timed_inputs(True), card_check.short_inputs()):
            lines = text.splitlines()
            self.assertEqual(lines[0], "s4 input script 1")
            frames, held = [], {}
            for line in lines[1:]:
                frame, player, kind, buttons, *sticks = line.split()
                frames.append(int(frame))
                held[player] = buttons, *sticks
                self.assertEqual((kind, len(sticks)), ({"1": "gamepad", "2": "pro"}[player], 6))
                self.assertTrue(set(buttons.split("+")) <= BUTTONS and all(-100 <= int(v) <= 100 for v in sticks), line)
            self.assertEqual(frames, sorted(frames))
            self.assertEqual(set(held.values()), {("none",) + ("0",) * 6})

    def test_the_short_one_quits_from_the_pause(self):
        lines = card_check.short_inputs().splitlines()
        replay = (card_check.ROOT / "tools/native-preview/GamePad-Pro.txt").read_text().splitlines()
        pause = replay.index("3198 1 gamepad none 0 0 0 0 0 0") + 1
        self.assertEqual(lines[:pause], replay[:pause])
        self.assertEqual([line.split()[3] for line in lines[pause:pause + 3]], ["l+r+a", "l+r+a+plus", "none"], "Plus must come last")
        self.assertEqual(evidence.stretches("\n".join(lines), 2940, 3199), [("PLAYING", 2940, 3189)])


class Options(unittest.TestCase):
    def ask(self, *given):
        with contextlib.redirect_stdout(io.StringIO()) as said:
            _, args, samples = card_check.arguments(["private/complete", "x.wua", *given])
        return args, samples, said.getvalue()

    def test_one_option_is_enough_to_look(self):
        args, samples, _ = self.ask("--rematch-look")
        self.assertTrue(args.timed_match and args.rematch and args.gamepad and args.sample_only)
        self.assertEqual((args.frames, samples), (14601, LOOK))
        self.assertEqual(samples, sorted(samples))
        for f in (12600, 12880, 12900, 2940, 3050, 3160, 14600):
            self.assertIn(f, samples)

    def test_the_experiment_changes_nothing_else(self):
        args, samples, _ = self.ask("--rematch-short-untried")
        self.assertTrue(args.rematch and args.gamepad and args.sample_only and not args.timed_match)
        self.assertEqual((args.frames, samples[-1], samples), (6521, 6520, sorted(samples)))
        self.assertLess(args.frames, 14601 / 2)
        args, samples, _ = self.ask("--timed-match")
        self.assertEqual((args.frames, args.rematch, args.black, args.match_end), (12101, False, [], 10499))
        self.assertEqual(",".join(map(str, samples)), card_check.MATCH_SAMPLES)
        args, samples, _ = self.ask()
        self.assertEqual((args.frames, ",".join(map(str, samples))), (3530, card_check.SHOWN))

    def test_a_full_rematch_excuses_no_black_picture(self):
        args, samples, _ = self.ask("--timed-match", "--rematch")
        self.assertEqual((args.frames, args.black, args.sample_only), (14601, [], False))
        self.assertTrue(set(LOOK[LOOK.index(12600):]) <= set(samples))

    def test_pictures_to_compare_with_are_never_forgotten(self):
        _, samples, said = self.ask("--timed-match", "--rematch", "--sample-only", "--pictures", "14400,14600,12880")
        self.assertEqual(samples, [2940, 3050, 3160, 12600, 12880, 14400, 14600])
        self.assertIn("Pictures added to know the screens of the rematch by: 12600, 2940, 3050, 3160", said)

    def test_what_does_not_go_together(self):
        for given in (["--rematch"], ["--rematch-look", "--timed-match"], ["--rematch-look", "--script", "x"], ["--rematch-look", "--fixture"],
                      ["--rematch-look", "--rematch-short-untried"]):
            with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
                self.ask(*given)


class Judge(Folder):
    def judge(self, shown, samples=LOOK, pad=None, rows=None, route=evidence.REMATCH, before=known):
        for f in samples:
            for screen, what in (("tv", shown), ("gamepad", pad or shown)):
                scene = (what if f > route["again"] else before)(f)
                if scene:
                    paint(self.at / f"pictures/{f}-{screen}.bmp", *scene)
        kind, lines, first = evidence.judge_rematch(self.at, rows, samples, route)
        return kind, "\n".join(lines), first

    def test_a_second_match(self):
        kind, said, first = self.judge(lambda f: stage_screen(f) if f < 13100 else match(f))
        self.assertEqual((kind, first), ("a match", None), said)
        self.assertIn("12980: tv the stage screen (100%), gamepad the stage screen (100%)", said)
        self.assertIn("hint: a match like the first one, moving in 10 pictures in a row from 13250 on. Look at 13250, 13430, 13540 and 14600", said)

    def test_on_another_stage(self):
        kind, said, first = self.judge(lambda f: match(f, stage=1))
        self.assertEqual((kind, first), ("a match", None), said)

    def test_never_left_the_selection(self):
        kind, said, first = self.judge(selection)
        self.assertEqual((kind, first), ("the selection", (12980, "still on the selection in every picture of the rematch")), said)

    def test_other_ways_to_get_stuck(self):
        for scene, want, words in ((lambda f: black(f) if f > 13000 else selection(f), ("black", 13010), "black to the end"),
                                   (lambda f: stage_screen(f) if f > 13000 else selection(f), ("the stage screen", 13010), "ends in the stage screen"),
                                   (lambda f: selection(f) if f > 13300 or f < 13000 else black(f), ("the selection", 13430), "ends in the selection"),
                                   (lambda f: results(f) if f > 13000 else selection(f), ("unclear", 13010), "nothing after the selection looks like the first match"),
                                   (lambda f: (results(f)[0], results(f)[1] + match(f)[1][-6:-4]) if f > 13000 else selection(f), ("unclear", 13010), "nothing after the selection"),
                                   (lambda f: match(f, still=True), ("standing still", 12980), "not moving"),
                                   (lambda f: match(f) if f > 14300 else black(f), ("standing still", 14400), "like a match in 2 pictures")):
            kind, said, first = self.judge(scene)
            self.assertEqual((kind, first[0]), want, said)
            self.assertIn(words, first[1])

    def test_the_first_match_going_on_is_not_a_second_one(self):
        route = card_check.SHORT_ROUTE
        samples = [int(f) for f in card_check.SHORT_SAMPLES.split(",")]
        seen = lambda f: selection(f) if f < 2400 else stage_screen(f) if f < 2600 else match(f)
        kind, said, first = self.judge(match, samples, route=route, before=seen)
        self.assertNotEqual(kind, "a match", said)
        self.assertIsNotNone(first)
        kind, said, first = self.judge(match, samples, route=route, before=lambda f: selection(f) if f > 4300 else seen(f))
        self.assertEqual((kind, first), ("a match", None), said)

    def test_the_two_screens_must_not_disagree(self):
        kind, said, first = self.judge(match, pad=selection)
        self.assertEqual((kind, first[0]), ("unclear", 12980), said)

    def test_an_old_picture_is_no_evidence(self):
        old = {f: {s: ("old" if f > 13300 else "new", 1, 1) for s in ("tv", "gamepad")} for f in LOOK}
        kind, said, _ = self.judge(match, rows=old)
        self.assertEqual(kind, "a match", said)                 # 12980, 13010, 13080 and 13250 are new
        for f in AFTER[2:]:
            old[f] = dict(old[14600])
        self.assertEqual(self.judge(match, rows=old)[0], "standing still")
        for f in AFTER:
            old[f] = dict(old[14600])
        self.assertEqual(self.judge(match, rows=old)[2], (12900, "no picture of the rematch"))

    def test_without_known_screens_nothing_is_said(self):
        for samples in ([f for f in LOOK if f > 12000], [f for f in LOOK if f < 12000 or f > 12900]):
            self.setUp()
            kind, said, first = self.judge(match, samples)
            self.assertEqual((kind, first), ("nothing", (12900, "the rematch cannot be judged from these pictures")), said)
            self.assertIn("It needs good pictures of the selection (12600, 12880) and a match (", said)
        self.setUp()
        self.assertEqual(self.judge(match, before=match)[0], "nothing", "all screens alike")

    def test_alone_on_a_run_that_was_stopped(self):
        self.judge(match, [f for f in LOOK if f <= 12880] + [11400])
        with contextlib.redirect_stdout(io.StringIO()) as said:
            self.assertEqual(evidence.main([str(self.at), "--rematch"]), 1)
        self.assertIn("REMATCH 2940: tv a match (100%), gamepad a match (100%)", said.getvalue())
        self.assertIn("REMATCH 11400: tv something else, gamepad something else", said.getvalue())
        self.assertIn("REMATCH hint: no picture after frame 12900", said.getvalue())
        self.judge(match)
        with contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(evidence.main([str(self.at), "--rematch"]), 0)
        for wrong in ([str(self.at)], [str(self.at), str(self.at), "--rematch"]):
            with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
                evidence.main(wrong)


class Verdict(Folder):
    def run_it(self, shown, *given, change=lambda run: None):
        """main() with a made-up program in place of the game."""
        private = self.at / "private"
        for name in ("complete/build/game/build.ninja", "complete/generated/image.bin", "x.wua"):
            self.file("private/" + name, "")

        def play(command, cwd, stdout, **_):
            value = lambda name: command[command.index(name) + 1]
            frames, samples = int(value("--frames")), [int(f) for f in value("--pictures").split(",")]
            near = {f - n for f in samples for n in range(3)}
            (cwd / "frames.txt").write_text(log(frames))
            (cwd / "screens.txt").write_text(screens(frames, keep=near.__contains__ if "--sample-only" in command else lambda f: True))
            for f in samples:
                for screen in ("tv", "gamepad"):
                    paint(cwd / f"pictures/{f}-{screen}.bmp", *(shown if f > 12900 else known)(f))
            stdout.write(b"drawing on A Card\nDRAWN 9 of 9 draws, x\n")
            change(cwd)
            return mock.Mock(returncode=0)
        argv = ["card_check", str(private / "complete"), str(private / "x.wua"), *given]
        with contextlib.redirect_stdout(io.StringIO()) as said, mock.patch.object(sys, "argv", argv), mock.patch.object(card_check.Path, "cwd", return_value=self.at), \
                mock.patch.object(card_check, "build", return_value=self.at / "headless"), mock.patch.object(card_check.subprocess, "run", side_effect=play):
            return card_check.main(), said.getvalue()

    def test_a_good_look_is_only_a_diagnostic(self):
        code, said = self.run_it(lambda f: black(f) if f < 13200 else match(f), "--rematch-look")
        self.assertEqual(code, 0, said)
        self.assertIn("REMATCH hint: a match like the first one, moving in 10 pictures in a row from 13250 on", said)
        self.assertIn("DIAGNOSTIC ONLY", said)
        self.assertNotIn("PASS", said)

    def test_a_selection_that_stays_fails_the_run(self):
        for given in (["--rematch-look"], ["--timed-match", "--rematch"]):
            code, said = self.run_it(selection, *given)
            self.assertEqual(code, 1, said)
            self.assertIn("First failure: frame 12980: still on the selection in every picture of the rematch", said)
            self.assertIn("NOT YET", said)

    def test_a_good_rematch_excuses_no_other_failure(self):
        cut = lambda run: (run / "frames.txt").write_text(log(14601, end="", keep=lambda f: f < 14000))
        code, said = self.run_it(match, "--timed-match", "--rematch", change=cut)
        self.assertIn("REMATCH hint: a match like the first one", said)
        self.assertEqual(code, 1, said)
        self.assertIn("First failure: the run: it does not say complete", said)
        self.assertNotIn("PASS", said)
        code, said = self.run_it(match, "--timed-match", "--rematch")
        self.assertEqual(code, 0, said)
        code, said = self.run_it(lambda f: black(f) if f == 13250 else match(f), "--timed-match", "--rematch")
        self.assertEqual(code, 1, said)
        self.assertIn("frame 13250: tv picture is blank", said)


if __name__ == "__main__":
    unittest.main()
