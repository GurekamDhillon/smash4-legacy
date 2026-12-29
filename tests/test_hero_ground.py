"""Synthetic ground action sources only. No private inputs are needed."""
from pathlib import Path
import json
import struct
import tempfile
import sys
import unittest
from unittest.mock import patch
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import hero_ground as ground


def words(*values):
    return struct.pack(f">{len(values)}I", *values)


CLIP = b"OMO " + bytes(12) + struct.pack(">HHIII", 1, 2, 32, 32, 32) + bytes(2)


class Fixture:
    def __init__(self):
        self.body = "fighter/fox/script/animcmd/body/"
        self.params = "param/fighter/fighter_param_vl_fox.bin"
        self.pac = "fighter/fox/motion/body/main.pac"
        self.keys = [zlib.crc32(label.encode()) for label in ground.DASH_PAIR]
        first = b"FitFoxBodyMainC00AttackDash.omo\0"
        names = first + b"FitFoxBodyMainC04AttackHi4.omo\0"
        start = 40 + len(names)
        script = words(42, ground.moves.END)
        self.data = {
            self.pac: b"KCAP" + words(0, 2, 0, 40, 40+len(first), start, start+len(CLIP),
                                      len(CLIP), len(CLIP)) + names + CLIP*2,
            self.body+"motion.mtable": words(*reversed(self.keys)),
            self.body+"game.bin": b"ACMD"+words(2, 2, 0, self.keys[0], 32, self.keys[1], 40)+script*2,
            self.params: b"\xff\xff"+bytes(6)+b"\x20"+words(2)+b"\x02\x01"*12,
        }

    @property
    def files(self):
        return {path: (0, len(data), len(data), 0) for path, data in self.data.items()}

    def read(self, path):
        return self.data[path]


class TestGround(unittest.TestCase):
    def setUp(self):
        self.dump = Fixture()
        self.data = self.dump.data

    def row(self):
        return ground.fighter(self.dump, "fox")

    def test_pair_and_separate_variants(self):
        with patch.dict(ground.VARIANTS, {"fox": {"other": "c02"}}):
            result = ground.summarize([self.row()])
        self.assertEqual(result["probes"], 18)
        self.assertEqual(result["linked"], 2)
        self.assertEqual(result["dash_and_up_smash_positive"], 1)
        self.assertEqual(result["separate_variants"], {"no_exact_motion": 1})
        self.assertFalse(result["gameplay_accepted"])

    def test_signed_field_in_reordered_table(self):
        data = bytearray(self.data[self.dump.params])
        data[18] = 255
        self.data[self.dump.params] = data
        actions, _ = self.row()
        self.assertEqual(actions["attackhi4"], "review_field_2")
        self.assertEqual(actions["attackdash"], "positive_field_2")
        self.assertEqual(ground.summarize([(actions, {})])["dash_and_up_smash_positive"], 0)

    def test_duplicate_motion(self):
        self.data[self.dump.body+"motion.mtable"] = words(self.dump.keys[0], self.dump.keys[0])
        actions, _ = self.row()
        self.assertEqual(actions["attackdash"], "ambiguous_motion")
        self.assertEqual(actions["attackhi4"], "no_exact_motion")

    def test_wrong_namespace(self):
        self.data[self.dump.pac] = self.data[self.dump.pac].replace(b"C04", b"C05")
        self.assertEqual(self.row()[0]["attackhi4"], "unresolved_animation")

    def test_no_article_fallback(self):
        path = self.dump.body+"game.bin"
        self.data[path.replace("/body/", "/weapon/")] = self.data[path]
        self.data[path] = self.data[path].replace(words(self.dump.keys[0]), words(10))
        self.assertEqual(self.row()[0]["attackdash"], "no_body_script")

    def test_invalid_end(self):
        path = self.dump.body+"game.bin"
        self.data[path] = self.data[path][:-4] + words(0)
        with self.assertRaises(ValueError):
            self.row()

    def test_misaligned(self):
        self.data[self.dump.params] = self.data[self.dump.params][:-1]
        with self.assertRaises(ValueError):
            self.row()


def timer(op, n):
    return struct.pack(">If", op, n)


HIT = words(0xB738EABD, *([ground.CLEAR]*24))
END = words(ground.moves.END)
CLEAR = words(ground.CLEAR)


class TestLinear(unittest.TestCase):
    def test_half_open_and_refresh(self):
        script = (HIT + timer(ground.ABS, 2) + CLEAR + timer(ground.ABS, 5)
                  + HIT + timer(ground.WAIT, 2) + HIT + timer(ground.ABS, 9) + CLEAR + END)
        self.assertEqual(ground.linear(script)[0], [(1, 2), (5, 9)])

    def test_invalid_or_conditional_scripts_never_yield_partial_windows(self):
        start = timer(ground.ABS, 3) + HIT + timer(ground.WAIT, 1)
        for suffix in (END, CLEAR, CLEAR+END+END, CLEAR+words(123)+END, CLEAR+HIT[:36]+END,
                       timer(ground.ABS, 2)+CLEAR+END, timer(ground.WAIT, 1.5)+CLEAR+END,
                       timer(ground.ABS, float("nan"))+CLEAR+END, timer(ground.ABS, 4096)+CLEAR+END):
            with self.subTest(size=len(suffix)):
                self.assertIsNone(ground.linear(start + suffix))
        self.assertIsNone(ground.linear(HIT+timer(ground.WAIT, 3)+CLEAR+END))

    def test_anchor_rejects_different_ticks_and_commands(self):
        key = zlib.crc32(b"attackdash")
        reports = {ground.moves.bindings.COMMANDS: [
            dict(file=ground.moves.bindings.BODY+"/game.bin", hash=key,
                 commands=["Hitbox(" + ",".join(["x"]*24) + ")", "Asynchronous_Timer(Frames=2)",
                           "Remove_All_Hitboxes()", "Script_End()"])]}
        ticks = [dict(t=1, hitboxes=[{}]), dict(t=2, hitboxes=[])]
        default = dict(conditions={}, anomalies=[], uses_frame_speed_change=False, tick_count=2, ticks=ticks,
                       hitbox_timing_same_in_other_clock_modes=dict(exact=True, f32acc=True))
        motion = dict(name="AttackDash", owner="body", hash_decimal=key, motion_table_index=0,
                      raw_action_values=[0]*6, variants=dict(default=default))
        data = HIT + timer(ground.ABS, 2) + CLEAR + END
        args = ("AttackDash", motion, [key], bytes(26), data, reports)
        ground.verify_anchor(*args)
        with patch.dict(ticks[1], hitboxes=[{}]), self.assertRaises(ValueError):
            ground.verify_anchor(*args)
        with patch.dict(motion, owner="article"), self.assertRaises(ValueError):
            ground.verify_anchor(*args)
        reports[ground.moves.bindings.COMMANDS][0]["commands"][0] = "Special_Hitbox()"
        with self.assertRaises(ValueError):
            ground.verify_anchor(*args)

    def test_throw_command_without_collateral_hitbox(self):
        spec = words(ground.SPECIFY, *([ground.APPLY]*17))
        apply = words(ground.APPLY, *([ground.CLEAR]*5))
        script = spec + timer(ground.ABS, 4) + words(ground.REVERSE) + apply + END
        windows, _, events = ground.linear(script)
        self.assertEqual((windows, events), ([], [4]))
        for bad in (apply+END, spec+apply+apply+END, spec+apply[:8]+END, spec+END):
            self.assertIsNone(ground.linear(bad))

    def test_throw_anchor_requires_the_exact_application_even_without_a_hitbox(self):
        key = zlib.crc32(b"throwb")
        prefix = words(ground.SPECIFY, *([0]*17)) + timer(ground.ABS, 4) + words(ground.REVERSE)
        apply = words(ground.APPLY, *([0]*5))
        script = prefix + apply + END
        commands = ["Throw_Specifier(" + ",".join(["x"]*17) + ")", "Asynchronous_Timer(Frames=4)",
                    "Reverse_Direction()", "Throw_Applier(x,x,x,x,x)", "Script_End()"]
        reports = {ground.moves.bindings.COMMANDS: [
            dict(file=ground.moves.bindings.BODY+"/game.bin", hash=key, commands=commands)]}
        event = dict(script="game", cmd="Throw_Applier")
        ticks = [dict(t=n, hitboxes=[], events=[event] if n == 4 else []) for n in range(1, 5)]
        default = dict(conditions={}, anomalies=[], uses_frame_speed_change=False, tick_count=4, ticks=ticks,
                       hitbox_timing_same_in_other_clock_modes=dict(exact=True, f32acc=True))
        motion = dict(name="ThrowB", owner="body", hash_decimal=key, motion_table_index=0,
                      raw_action_values=[0]*6, variants=dict(default=default))
        args = ("ThrowB", motion, [key], bytes(26), script, reports)
        ground.verify_anchor(*args)
        for events in ([], [event, event], [dict(event, script="effect")]):
            with self.subTest(events=events), patch.dict(ticks[3], events=events), self.assertRaises(ValueError):
                ground.verify_anchor(*args)
        with patch.dict(ticks[2], events=[event]), patch.dict(ticks[3], events=[]), self.assertRaises(ValueError):
            ground.verify_anchor(*args)
        with patch.dict(ticks[1], hitboxes=[{}]), self.assertRaises(ValueError):
            ground.verify_anchor(*args)
        with patch.dict(default, ticks=ticks[:3], tick_count=3), self.assertRaises(ValueError):
            ground.verify_anchor(*args)

        # A collateral hitbox may persist past the throw. The reference
        # must still include the clear tick, even if every active tick fits.
        commands[3:3] = ["Hitbox(" + ",".join(["x"]*24) + ")"]
        commands[-1:-1] = ["Asynchronous_Timer(Frames=5)", "Remove_All_Hitboxes()"]
        extended = prefix + HIT + apply + timer(ground.ABS, 5) + CLEAR + END
        ticks[3]["hitboxes"] = [{}]
        with self.assertRaises(ValueError):
            ground.verify_anchor(*args[:4], extended, reports)
        ticks.append(dict(t=5, hitboxes=[], events=[]))
        default["tick_count"] = 5
        ground.verify_anchor(*args[:4], extended, reports)

    def test_duplicate_rows_are_not_unique_actions(self):
        key = zlib.crc32(b"attack11")
        params = bytes(37)
        anim = {b"fitrockmanbodymainc00attack11.omo": [True]}
        scripts = {key: words(1, ground.moves.END)}
        self.assertTrue(ground.duplicate_jab([key]*2, params, anim, scripts))
        self.assertFalse(ground.duplicate_jab([key]*2, params[:26]+b"x"+params[27:], anim, scripts))
        self.assertFalse(ground.duplicate_jab([key], params, anim, scripts))
        self.assertEqual(ground.action("rockman", "attack11", "c00", [key]*2, params, anim, scripts),
                         "ambiguous_motion")

    def test_article_does_not_replace_body(self):
        key = zlib.crc32(b"throwhi")
        name = b"fitpikminymaine01throwhi.omo"
        status = {k: "no_body_script" for k in ("catchattack", "throwf", "throwhi", "throwlw")}
        missing = set()

        def read(path):
            if path.endswith("motion.mtable"):
                return words(key)
            if path.endswith("main.pac"):
                return b"KCAP"+words(0, 1, 0, 28, 29+len(name), len(CLIP))+name+b"\0"+CLIP
            entry = 42 if path.split("/")[-2] in missing else key
            return b"ACMD"+words(2, 1, 0, entry, 24, 1, ground.moves.END)

        self.assertEqual(ground.pikmin_articles(read, status), ["throwhi"])
        self.assertEqual(status["throwhi"], "no_body_script")
        missing.add("yellow")
        self.assertEqual(ground.pikmin_articles(read, status), [])

    def test_one_action_with_both_signals_counted_once(self):
        evidence = {"szerosuit": dict(status={"throwb": "review_field_2"}, intervals={"throwb": [(1, 3)]},
                                      throw_applications={"throwb": [3]})}
        summary = ground.interval_summary(evidence)
        self.assertEqual(summary["nonpositive_with_event"], 1)

    def test_private_output(self):
        evidence = {"szerosuit": dict(status={"pummel": "review_field_2"}, intervals={"pummel": [(2, 3)]})}
        summary = ground.interval_summary(evidence)
        self.assertEqual(summary["nonpositive_field_scripts"], 1)
        self.assertNotIn("szerosuit", json.dumps(summary))
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder).resolve()
            (root / "private").mkdir()
            path = root / "private/report.json"
            with patch.object(ground.moves.roster, "ROOT", root):
                ground.write_private(path, summary, evidence)
                self.assertIn("szerosuit", json.loads(path.read_text())["fighters"])
                with self.assertRaises(FileExistsError):
                    ground.write_private(path, summary, evidence)
                with self.assertRaises(ValueError):
                    ground.write_private(root / "public.json", summary, evidence)


if __name__ == "__main__":
    unittest.main()
