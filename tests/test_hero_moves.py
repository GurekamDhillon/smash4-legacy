"""Private input-free checks for tools/hero_moves.py."""
from pathlib import Path
import struct
import sys
import unittest
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import hero_moves as moves


def words(*values):
    return struct.pack(f">{len(values)}I", *values)


class Fixture:
    def __init__(self, actor):
        self.actor = actor
        self.body = f"fighter/{actor}/script/animcmd/body/"
        self.pack = f"fighter/{actor}/motion/body/main.pac"
        self.params = f"param/fighter/fighter_param_vl_{actor}.bin"
        labels = [kind + "air" + side for kind in ("attack", "landing") for side in moves.SIDES]
        ids = [zlib.crc32(label.encode()) for label in labels]
        names = bytearray()
        offsets = []
        for label in labels:
            offsets.append(136 + len(names))
            names.extend(f"Fit{actor}BodyMainC05{label}.omo\0".encode())
        clip = b"OMO " + bytes(10) + struct.pack(">HHHIII", 1, 2, 2, 32, 48, 48) + bytes(20)
        assets = [136+len(names)+len(clip)*i for i in range(10)]
        script = words(*moves.SET, *moves.CLEAR, moves.END)
        index = b"".join(words(key, 56+i*len(script)) for i, key in enumerate(ids[:5]))
        self.data = {
            self.pack: b"KCAP" + words(0, 10, 0, *offsets, *assets, *([len(clip)]*10)) + names + clip*10,
            self.body+"motion.mtable": words(*ids),
            self.body+"game.bin": b"ACMD"+words(2, 5, 0)+index+script*5,
            self.params: b"\xff\xff"+bytes(6)+b"\x20"+words(10)+(b"\2\1"*6)*10,
        }

    @property
    def files(self):
        return {k: (0, len(v), len(v), 0) for k, v in self.data.items()}

    def read(self, path):
        return self.data[path]

    def inspect(self, lags=(4, 5, 6, 7, 8)):
        refs = {"Mario": {"landingair"+k+"_lag": 5 for k in moves.SIDES}}
        return moves.audit_fighter(self, self.actor, refs, (3, lags), None)


class TestMoves(unittest.TestCase):
    def test_linkage_and_optional_landings(self):
        v = moves.summarize([Fixture("mario").inspect()])
        self.assertEqual((v["linked"], v["landing_scripts"], v["signature_review"]), (5, 0, 0))
        self.assertEqual((v["native_longer"], v["native_shorter"], v["native_equals_melee"]), (3, 1, 1))
        o = moves.summarize([Fixture("kamui").inspect()])
        self.assertEqual((o["linked"], o["veteran_comparisons"], o["native_equals_melee"]), (5, 0, 0))

    def test_one_bad_row(self):
        f = Fixture("mario")
        row = f.inspect((1, 1, float("nan"), 1, 1))
        self.assertEqual(moves.summarize([row])["missing_links"], 1)
        self.assertIn("error", row["moves"][2])

    def test_duplicate_crc(self):
        f = Fixture("mario")
        t = f.body+"motion.mtable"
        f.data[t] = f.data[t][:4] + f.data[t][:4] + f.data[t][8:]
        self.assertEqual(moves.summarize([f.inspect()])["missing_links"], 2)

    def test_corrupt_animation_and_script(self):
        f = Fixture("mario")
        at = f.data[f.pack].rindex(b"OMO ")
        f.data[f.pack] = f.data[f.pack][:at] + b"BAD " + f.data[f.pack][at+4:]
        g = f.body+"game.bin"
        f.data[g] = f.data[g][:72]+words(0)+f.data[g][76:]
        self.assertEqual(moves.summarize([f.inspect()])["missing_links"], 2)

    def test_animation_bounds_are_local_to_each_clip(self):
        for offset, fmt, value in ((96, "I", 4), (96, "I", 31), (96, "I", 51),
                                   (14, "H", 2), (16, "H", 0), (18, "H", 1),
                                   (20, "I", 31), (24, "I", 47), (28, "I", 47), (28, "I", 53)):
            with self.subTest(offset=offset, value=value):
                f = Fixture("mario")
                pack = bytearray(f.data[f.pack])
                # The directory stores ten offsets per field. A short first
                # asset cannot borrow bytes from the next animation.
                at = 0 if offset == 96 else pack.index(b"OMO ")
                struct.pack_into(">"+fmt, pack, at+offset, value)
                f.data[f.pack] = bytes(pack)
                row = f.inspect()
                self.assertEqual(moves.summarize([row])["missing_links"], 1)
                self.assertEqual(row["moves"][0]["error"], "attackairn animation")

    def test_missing_clear_is_review_only(self):
        f = Fixture("mario")
        g = f.body+"game.bin"
        f.data[g] = f.data[g].replace(words(*moves.CLEAR), words(1, 2), 1)
        checks = moves.summarize([f.inspect()])
        self.assertEqual((checks["signature_review"], checks["linked"]), (1, 5))
        self.assertEqual(checks["review_landing_absent"], 1)

    def test_landing_clear_cannot_complete_attack_or_double_count_review(self):
        for pattern, kind in ((moves.CLEAR, "clear_only"), ((1, 2), "neither")):
            with self.subTest(landing=kind):
                f = Fixture("mario")
                g = f.body+"game.bin"
                original = f.data[g]
                # Expand the directory to six entries and shift all five attacks.
                entries = struct.iter_unpack(">II", original[16:56])
                index = b"".join(words(key, off+8) for key, off in entries)
                landing = zlib.crc32(("landingair"+moves.SIDES[0]).encode())
                index += words(landing, len(original)+8)
                attacks = original[56:].replace(words(*moves.CLEAR), words(1, 2), 1)
                f.data[g] = b"ACMD"+words(2, 6, 0)+index+attacks+words(*pattern, moves.END)
                params = bytearray(f.data[f.params])
                params[18] = 0
                f.data[f.params] = bytes(params)
                row = f.inspect()
                action = row["moves"][0]
                self.assertEqual(action["landing_flag13_signature"], kind)
                self.assertEqual(action["flag13_signature"], "set_only")
                self.assertFalse(action["flag13_set_then_clear_signature"])
                counts = moves.summarize([row])
                self.assertEqual((counts["attack_timing_review"], counts["signature_review"],
                                  counts["actions_for_review"]), (1, 1, 1))
                self.assertEqual(counts["review_landing_absent"], 0)
                self.assertEqual(counts["review_landing_no_markers"], int(kind == "neither"))

    def test_marker_order_without_execution_assumptions(self):
        for expected, pattern in (("set_only", moves.SET), ("clear_only", moves.CLEAR),
                                  ("reverse_only", moves.CLEAR + moves.SET),
                                  ("paired", moves.SET + moves.CLEAR), ("neither", (1, 2))):
            script = words(*pattern, moves.END)
            self.assertEqual(moves.signature(script), expected)
            self.assertEqual(moves.probe(script), expected == "paired")

    def test_flag_commands_skip_parameters_and_other_variables(self):
        timer = lambda op, value: struct.pack(">If", op, value)
        data = timer(moves.ABS, 6) + words(*moves.SET, moves.CLEAR[0], 0x21000000)
        data += words(0xB738EABD, *moves.CLEAR) + bytes(22*4)
        script = data + timer(moves.ABS, 27) + words(moves.END)
        self.assertEqual(moves.signature(script), "paired")  # marker inside hitbox
        self.assertEqual(moves.flag13_commands(script), [dict(timer=6, command="set")])
        script = data + timer(moves.WAIT, 3) + words(*moves.CLEAR, moves.END)
        self.assertEqual(moves.flag13_commands(script),
                         [dict(timer=6, command="set"), dict(timer=9, command="clear")])

    def test_incomplete_flag_decode_cannot_prove_one_sided_script(self):
        prefix = struct.pack(">If", moves.ABS, 8) + words(*moves.SET)
        for suffix in (b"", words(moves.END, 0), words(0xB738EABD, moves.END),
                       words(0x12345678, *moves.CLEAR, moves.END),
                       struct.pack(">IfI", moves.ABS, 3, moves.END),
                       struct.pack(">IfI", moves.WAIT, 1.5, moves.END)):
            self.assertIsNone(moves.flag13_commands(prefix + suffix))
        self.assertEqual(moves.flag13_commands(words(moves.CLEAR[0], 0x21000000, moves.END)), [])

    def test_independent_command_timers(self):
        script = (words(*moves.SET) + struct.pack(">If", moves.ABS, 6) +
                  struct.pack(">If", moves.WAIT, 2) + words(*moves.CLEAR, moves.END))
        commands = ["Bit_Variable_Set(Variable=RA-Bit[13])", "Asynchronous_Timer(Frames=6)",
                    "Synchronous_Timer(Frames=2)", "Bit_Variable_Clear(Variable=RA-Bit[13])"]
        moves.verify_flag_reference(script, commands)
        commands[2] = "Synchronous_Timer(Frames=3)"
        with self.assertRaisesRegex(ValueError, "ZSS flag timer mismatch"):
            moves.verify_flag_reference(script, commands)

    def test_unknown_instruction_stops_before_apparent_clear(self):
        info = {}
        script = struct.pack(">If", moves.ABS, 3) + words(*moves.SET, 0x1234, *moves.CLEAR, moves.END)
        self.assertIsNone(moves.flag13_commands(script, diagnostic=info))
        self.assertEqual(info, dict(stop_word=4, unsupported_opcode="00001234",
                                    prefix_events=[dict(timer=3, command="set")]))
        self.assertIsNone(moves.flag13_commands(words(0x1234, *moves.SET, moves.END), diagnostic=info))
        self.assertEqual(info["stop_word"], 0)
        self.assertEqual(info["prefix_events"], [])
        self.assertIsNone(moves.flag13_commands(words(*moves.SET, moves.ABS), diagnostic=info))
        self.assertEqual(info, {})

    def test_partial_prefix_does_not_fill_zero_timing_or_count_as_linear(self):
        f = Fixture("mario")
        game = f.body+"game.bin"
        f.data[game] = f.data[game].replace(words(*moves.CLEAR), words(0x1234, 0), 1)
        f.data[f.params] = f.data[f.params][:18] + bytes(1) + f.data[f.params][19:]
        row = f.inspect()
        action = row["moves"][0]
        self.assertIsNone(action["flag13_commands"])
        self.assertEqual(action["flag13_incomplete"]["prefix_events"], [dict(timer=1, command="set")])
        self.assertEqual(action["attack_field_2"], 0)
        self.assertTrue(action["attack_timing_review"])
        counts = moves.summarize([row])
        self.assertEqual((counts["linear_attacks"], counts["partial_flag_traces"], counts["actions_for_review"]),
                         (4, 1, 1))

    def test_bad_group_disqualifies_all(self):
        f = Fixture("mario")
        f.data[f.params] = f.data[f.params][:-1]
        self.assertEqual(moves.summarize([f.inspect()])["missing_links"], 5)

    def test_negative_controls(self):
        with self.assertRaises(ValueError):
            moves.landing_rows(b"other", {"source": {"decoded_sha256": "stale"}})
        with self.assertRaises(ValueError):
            moves.scripts(b"ACMD"+words(2, 1, 0, 42, 4, moves.END))
        with self.assertRaises(ValueError):
            moves.probe(words(moves.END))


if __name__ == "__main__":
    unittest.main()
