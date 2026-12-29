"""Independent recorded title comparison, no network or title files."""
# SPDX-License-Identifier: GPL-3.0-or-later
import hashlib
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

import title_reference as ref
from test_title_pair import reports


class TitleReference(unittest.TestCase):
    def setUp(self):
        temp = TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        folder = Path(temp.name)
        self.recording = folder / "input.txt"
        self.trace = folder / "offline.txt"
        self.revision = "a" * 40
        self.script = ["s4 input script 1", "0 1 gamepad none 0 0 0 0 0 0",
                       "0 2 pro a 0 0 0 0 0 0", "5 2 pro b -100 1 0 0 10 0",
                       "5 2 pro none 0 0 0 0 0 0"]
        self.recording.write_text("\n".join(self.script))
        lines = ["s4 frame log 1", "revision " + self.revision, "build fixture", "platform test",
                 "start_memory " + "0"*16, "script " + ref.review_seats.script_id(self.script),
                 "start_time 0", "from 0", "frames 60", "system_functions_missing 0",
                 "frame pictures memory threads drawn heard"]
        rows = [f"{i} {max(0, i-4)}" + f" {i:016X}" * 4 for i in range(60)]
        self.trace.write_text("\n".join(lines + rows + ["complete", ""]))
        state, output = ref.offline_digest([r.split() for r in rows])
        self.data = dict(scope="headless loopback", gameplay_accepted=False,
                         peers=reports(0), delay_ms=0)
        # Repeated records on one tick must use the last state. Only the
        # first five frames hold A on the second pad.
        def neutral(kind, buttons=0):
            return (((kind << 17) + buttons)*201**4*101**2).to_bytes(8, "little")
        payload = (neutral(1)+neutral(2, 1))*5 + (neutral(1)+neutral(2))*55
        for peer in self.data["peers"]:
            peer["games"][0].update(controls_digest=hashlib.blake2b(payload, digest_size=32).hexdigest(),
                                    state_digest=state, output_digest=output)

    def review(self):
        return ref.review(self.data, self.trace, self.recording, self.revision, 60, 5)

    def test_matching_diagnostic(self):
        self.assertFalse(self.review()["gameplay_accepted"])

    def test_equal_but_incorrect_peers(self):
        for field in ("state_digest", "output_digest", "controls_digest", "swaps"):
            with self.subTest(field=field):
                for peer in self.data["peers"]:
                    game = peer["games"][0]
                    saved = game[field]
                    game[field] = 12 if field == "swaps" else "0"*64
                with self.assertRaisesRegex(RuntimeError, "reference mismatch on "+field):
                    self.review()
                for peer in self.data["peers"]:
                    peer["games"][0][field] = saved

    def test_changed_script_even_if_same_pads(self):
        self.recording.write_text("\n".join(self.script + ["61 1 gamepad a 0 0 0 0 0 0"]))
        with self.assertRaisesRegex(RuntimeError, "recording differs"):
            self.review()

    def test_wrong_revision(self):
        self.revision = "b"*40
        with self.assertRaisesRegex(RuntimeError, "wrong reference"):
            self.review()

    def test_missing_frame(self):
        self.trace.write_text(self.trace.read_text().split("59 55")[0])
        with self.assertRaises(ref.verify.Failed):
            self.review()
