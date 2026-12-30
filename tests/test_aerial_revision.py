"""Synthetic revision checks. No title or disc files."""
# SPDX-License-Identifier: GPL-3.0-or-later
from pathlib import Path
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT/"tools"), str(ROOT/"tests")]
import aerial_revision as rev
from test_hero_moves import Fixture, words


class AerialRevisions(unittest.TestCase):
    def test_duration_change_is_visible_even_with_equal_flag_timers(self):
        def variant(speed):
            fixture = Fixture("mario")
            path = fixture.body+"game.bin"
            cmd = struct.pack(">If", rev.moves.DURATION, speed)
            fixture.data[path] = fixture.data[path].replace(words(*rev.moves.CLEAR), cmd, 1)
            raw = rev.actions(fixture, "mario")["n"]
            self.assertEqual(raw[-1]["frame_durations"], [dict(timer=1, word=2, speed=speed)])
            self.assertEqual(raw[-1]["frame_durations"], fixture.inspect()["moves"][0]["frame_durations"])
            return raw

        row = rev.compare(variant(0.5), variant(2.0))
        self.assertTrue(row["review"])
        self.assertFalse(row["same_diagnostic"])
        self.assertEqual(row["base"]["commands"], row["update"]["commands"])

    def test_unchanged_flag_evidence_does_not_mean_unchanged_script(self):
        first = Fixture("mario")
        second = Fixture("mario")
        path = first.body + "game.bin"
        # Both attacks set the flag and clear a different variable.
        for f, v in ((first, 1), (second, 2)):
            f.data[path] = f.data[path].replace(words(*rev.moves.CLEAR),
                                                words(rev.moves.CLEAR[0], v), 1)
        old, new = [rev.actions(f, "mario")["n"] for f in (first, second)]
        result = rev.compare(old, new)
        self.assertFalse(result["same_attack"])
        self.assertTrue(result["same_diagnostic"] and result["review"])
        self.assertEqual(result["update"]["commands"], [dict(command="set", timer=1)])
        self.assertEqual(result["base"]["landing"], "absent")

    def test_previous_fields_dont_fill_missing_timing_or_decode_past_unknown_command(self):
        f = Fixture("mario")
        old = rev.actions(f, "mario")["n"]
        path = f.body+"game.bin"
        f.data[f.params] = f.data[f.params][:18]+bytes(1)+f.data[f.params][19:]
        f.data[path] = f.data[path].replace(words(*rev.moves.CLEAR), words(0x5143DD2A, 1), 1)
        new = rev.actions(f, "mario")["n"]
        result = rev.compare(old, new)
        self.assertTrue(result["review"])
        self.assertFalse(result["same_fields"] or result["same_diagnostic"])
        self.assertIsNone(result["update"]["commands"])
        self.assertEqual(result["update"]["incomplete"]["stop_word"], 2)
        self.assertEqual(result["update"]["field_2"], 0)

    def test_complete_commands_only(self):
        start = dict(timer=4, command="set")
        stop = dict(timer=41, command="clear")

        def action(events, **extra):
            return dict(actor="test", side="n", update=dict(commands=events, **extra))

        rows = [action([start, stop]), action([stop, start]), action([]),
                action(None, signature="paired", incomplete=dict(
                    prefix_events=[start, stop], unsupported_opcode="a1b6e607")),
                action(None, signature="set_only")]
        reopened = action([start, stop, dict(command="set", timer=20)])
        self.assertEqual(rev.command_coverage([reopened])["complete_set_without_later_clear"],
                         [dict(actor="test", side="n", timer=20)])
        summary = rev.command_coverage(rows)
        self.assertEqual(summary["complete_pairs"], 1)
        self.assertEqual(summary["incomplete"], 2)
        self.assertEqual(summary["unsupported_opcodes"], {"a1b6e607": 1})
        self.assertEqual(summary["complete_set_without_later_clear"],
                         [dict(actor="test", side="n", timer=4)])

    def test_dlc_has_no_inferred_base(self):
        result = rev.compare(None, rev.actions(Fixture("mario"), "mario")["n"])
        self.assertNotIn("base", result)
        self.assertNotIn("same_attack", result)

    def test_duplicate_motion_and_bad_parameters(self):
        f = Fixture("mario")
        path = f.body+"motion.mtable"
        f.data[path] = f.data[path][:4]+f.data[path][:4]+f.data[path][8:]
        with self.assertRaises(ValueError):
            rev.actions(f, "mario")
        f.data[f.params] = f.data[f.params][:-1]
        with self.assertRaises(ValueError):
            rev.actions(f, "mario")

    def test_original_rejects_a_loose_override_or_an_ambiguous_archive(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            content = root/"content"
            content.mkdir()
            (content/"dt00").write_bytes(b"RF"+bytes(150))
            key = rev.key("resource")
            row = struct.pack("<IIIHxx", key, 0, 151, 0)
            duplicate = struct.pack("<IIIHxx", 42, 0, 1, 0)
            path = content/"ls"
            path.write_bytes(b"of\x02\0"+struct.pack("<I", 3)+row+duplicate*2)
            with self.assertRaises(ValueError):
                rev.Original(root)
            path.write_bytes(b"of\x02\0"+struct.pack("<I", 1)+row)
            with patch.object(rev, "index", return_value={}):
                view = rev.Original(root)
            with patch.object(rev.Dump, "package", return_value=(root/"patched", 0, 10)), self.assertRaises(ValueError):
                view.package("fighter/example")
            with patch.object(rev.Dump, "package", return_value=(content/"dt00", 0, 153)), self.assertRaises(ValueError):
                view.package("fighter/example")


class PhaseLinks(unittest.TestCase):
    def setUp(self):
        self.labels = [kind + "air" + side for kind in ("attack", "landing") for side in rev.moves.SIDES]
        self.labels += ["attackairnend", "attackairnstart"]
        self.frames = {self.name(label): [17] for label in self.labels}
        self.ids = [rev.zlib.crc32(label.encode()) for label in self.labels]
        self.params = bytearray(14 + 12*len(self.ids))
        self.scripts = {self.ids[0]: words(*rev.moves.SET, rev.moves.END)}

    @staticmethod
    def name(label):
        return ("fitrockmanbodymainc05" + label + ".omo").encode()

    def links(self):
        return rev.clip_links("rockman", self.frames, self.ids, self.params, self.scripts, rev.moves.LINEAR)

    def test_independent_zero_fields_and_absent_scripts(self):
        self.params[18+12*10] = 0xff
        self.frames[self.name("attackairnstart")] = [4]
        row = self.links()["n"]
        self.assertEqual(len(row), 4)
        self.assertTrue(row["attackairn"]["game_script"])
        self.assertEqual(row["attackairn"]["field_2"], 0)
        self.assertEqual(row["attackairnend"]["field_2"], -1)
        self.assertEqual(row["attackairnstart"], dict(motion_index=11, clip_frames=4, field_2=0,
                                                     secondary=True, game_script=False))

    def test_indices_belong_to_this_revision(self):
        self.ids.reverse()
        row = self.links()["n"]
        self.assertEqual(row["attackairnend"]["motion_index"], 1)
        self.assertEqual(row["attackairnstart"]["motion_index"], 0)

    def test_bad_clip_not_covered_by_parent(self):
        name = self.name("attackairnend")
        for values in ([5, 5], [None], [0], [True]):
            self.frames[name] = values
            with self.assertRaises(ValueError):
                self.links()
        del self.frames[name]
        with self.assertRaises(ValueError):
            self.links()

    def test_reject_unknown_phase_or_ambiguous_key(self):
        unknown = self.name("attackairnother")
        self.frames[unknown] = [7]
        with self.assertRaises(ValueError):
            self.links()
        del self.frames[unknown]
        self.ids.append(self.ids[-1])
        with self.assertRaises(ValueError):
            self.links()

    def test_truncated_secondary_script(self):
        self.scripts[self.ids[-1]] = words(*rev.moves.SET)
        with self.assertRaises(ValueError):
            self.links()


if __name__ == "__main__":
    unittest.main()
