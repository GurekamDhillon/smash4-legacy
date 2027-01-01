"""Negative controls for the paired profile report comparison."""
# SPDX-License-Identifier: GPL-3.0-or-later
import hashlib
import unittest

from pair import FIELDS, MASKS, Failed, action_channels, compare_runs, summary
from profile_matrix import compare


def matrix(profile):
    stock = profile == "vanilla"
    reject = ["profile_mismatch", "desync"]
    if not stock:
        reject.extend(["mismatch", "lcancel_mismatch"])
    runs = [dict(test=k, refused_by_both=True) for k in reject]
    for ms, mask in MASKS.items():
        if stock:
            mask = 0
        for mode in ("play", "noearly"):
            for game in ([1, 2] if ms == 80 else [1]):
                peer = dict.fromkeys(FIELDS, 0)
                peer.update(count=120, ticks=120, game=game, samples=int(mode == "play"),
                            manual_mask=mask, checksums=2, audio_blocks=660, elapsed_us=2_000_000)
                if ms:
                    peer.update(rewinds=1, replayed=1, max_depth=1, speculative=1,
                                first_predictions=1, both_missed=1, first_early=int(mode == "play"),
                                early=int(mode == "play"))
                peers = [peer, peer.copy()]
                landings = []
                if not stock:
                    for slot in range(2):
                        manual = bool(mask & (1 << slot))
                        landings.append(dict(manual=manual, automatic=0 if manual else 10,
                                             successes=5 if manual else 0, misses=5 if manual else 0))
                code = bytes(480) if stock else bytes([mask + 1]) * 480
                runs.append(dict(profile=profile, listener=0, test=mode, one_way_ms=ms, game=game,
                                 manual_mask=mask, peers=peers, summary=summary(peers),
                                 script_sha256=["1"*64, "2"*64], actions_sha256=hashlib.sha256(code).hexdigest(),
                                 differences=0, transcripts_equal=True, synthetic_landings=landings))
    totals = {m: summary([p for r in runs if r["test"] == m for p in r["peers"]])
              for m in ("play", "noearly")}
    return dict(profile=profile, compare=True, quick=False, task10_accepted=False,
                scope="synthetic two-process ENet loopback with wall-clock delay",
                revision="a"*40, protocol="0x5304", descriptor_format=4, listener=0, platform="fixture",
                off_first=False, runs=runs, comparisons=compare_runs(runs), summary=totals)


class ProfileMatrix(unittest.TestCase):
    def test_match(self):
        result = compare(matrix("legacy"), matrix("vanilla"))
        self.assertEqual(result["confirmed_frames_per_profile"], 1200)
        self.assertFalse(result["gameplay_accepted"])
        self.assertFalse(result["action_channels_checked"])

    def test_partner_setting_cannot_change_confirmed_landings(self):
        for delay, slot in [(80, 0), (120, 1)]:
            legacy = matrix("legacy")
            for r in legacy["runs"]:
                if r.get("one_way_ms") == delay:
                    r["synthetic_landings"][slot].update(successes=6, misses=4)
            with self.assertRaisesRegex(Failed, "landings changed"):
                compare(legacy, matrix("vanilla"))

    def test_separate_channel_order_and_isolation(self):
        self.assertEqual(action_channels([0x04030201, 0x08070605]),
                         [hashlib.sha256(bytes([i,i+4])).hexdigest() for i in range(1,5)])
        legacy, stock = matrix("legacy"), matrix("vanilla")
        def set_words(r, words):
            r["channels_sha256"] = action_channels(words)
            data = b"".join(x.to_bytes(4, "little") for x in words)
            r["actions_sha256"] = hashlib.sha256(data).hexdigest()

        def sample(n, manual):
            if n < 5:
                return 0
            index, age = divmod(n-5, 12)
            if not manual:
                return int(age == 0)
            event = 2 + index % 2
            level = min(4, max(0, 10-age))
            return (event if not age else 0) | (level << 2) | (32 if level and event == 3 else 0)

        def stream(mask):
            return [(0x0201 if n % 4 == 0 else 0) | (sample(n, mask & 1) << 16)
                    | (sample(n, mask & 2) << 24) for n in range(1, 121)]

        for report in (legacy, stock):
            for r in report["runs"]:
                if "peers" not in r:
                    continue
                m = r["manual_mask"]
                set_words(r, [0]*120 if report is stock else stream(m))
        self.assertTrue(compare(legacy, stock)["action_channels_checked"])
        for channel in (hashlib.sha256(bytes(120)).hexdigest(), action_channels(stream(0))[2]):
            for r in legacy["runs"]:
                if "peers" in r:
                    r["channels_sha256"][2] = channel
            with self.assertRaisesRegex(Failed, "landing action channel"):
                compare(legacy, stock)
            for r in legacy["runs"]:
                if "peers" in r:
                    set_words(r, stream(r["manual_mask"]))
        for i in range(4):
            # Move one event by a tick in BOTH arms of a delay, leaving
            # the totals and the early-on/early-off comparison identical.
            changed = [r for r in legacy["runs"] if r.get("one_way_ms") == 40]
            original = stream(3)
            moved = original.copy()
            pos = 3 if i < 2 else 4
            difference = (original[pos] ^ original[pos+1]) & (255 << (8*i))
            self.assertNotEqual(difference, 0)
            moved[pos] ^= difference
            moved[pos+1] ^= difference
            for r in changed:
                set_words(r, moved)
            with self.assertRaisesRegex(Failed, "action channel"):
                compare(legacy, stock)
            for r in changed:
                set_words(r, original)
        stock["runs"][-1]["channels_sha256"][2] = "e"*64
        with self.assertRaisesRegex(Failed, "channel in Vanilla"):
            compare(legacy, stock)
        del legacy["runs"][-1]["channels_sha256"]
        with self.assertRaisesRegex(Failed, "missing or invalid"):
            compare(legacy, stock)

    def test_unpaired_runs(self):
        for key, value in (("revision", "b"*40), ("listener", 1), ("off_first", True),
                           ("platform", "elsewhere"), ("quick", True), ("task10_accepted", True)):
            with self.subTest(key=key), self.assertRaises(Failed):
                compare(matrix("legacy"), dict(matrix("vanilla"), **{key: value}))

    def test_leaks_and_drift(self):
        for key, value in (("actions_sha256", "f"*64), ("differences", 1),
                           ("synthetic_landings", [{}]), ("transcripts_equal", False),
                           ("manual_mask", 1), ("script_sha256", ["3"*64, "4"*64])):
            stock = matrix("vanilla")
            for run in stock["runs"][2:]:
                run[key] = value
            with self.subTest(key=key), self.assertRaises(Failed):
                compare(matrix("legacy"), stock)

    def test_missing_or_stale_evidence(self):
        for change in (lambda r: r["runs"].pop(0), lambda r: r["runs"].pop(),
                       lambda r: r["runs"][-1]["peers"][0].update(count=119),
                       lambda r: r["runs"][-1]["synthetic_landings"][1].update(misses=0),
                       lambda r: r["summary"]["play"].update(count=0),
                       lambda r: r["comparisons"].pop()):
            legacy = matrix("legacy")
            change(legacy)
            with self.assertRaises(Failed):
                compare(legacy, matrix("vanilla"))

    def test_exercised_path_even_with_rebuilt_totals(self):
        for edits in (dict(checksums=0), dict(audio_blocks=10), dict(audio_blocks=721),
                      dict(early=0, first_early=0), dict(rewinds=0, replayed=0, max_depth=0)):
            stock = matrix("vanilla")
            changed = [r for r in stock["runs"] if r["test"] == "play"]
            for peer in changed[-1]["peers"]:
                peer.update(edits)
            changed[-1]["summary"] = summary(changed[-1]["peers"])
            if "audio_blocks" in edits:
                for peer in stock["runs"][-1]["peers"]:
                    peer.update(edits)
            stock["comparisons"] = compare_runs(stock["runs"])
            stock["summary"]["play"] = summary([p for r in changed for p in r["peers"]])
            with self.subTest(edits=edits), self.assertRaisesRegex(Failed, "checksum|correction|provisional"):
                compare(matrix("legacy"), stock)

    def test_rematch_evidence_and_order(self):
        legacy, stock = matrix("legacy"), matrix("vanilla")
        with self.assertRaisesRegex(Failed, "order"):
            compare(dict(legacy, off_first=True), dict(stock, off_first=True))
        for r in legacy["runs"]:
            if r.get("game") == 2:
                r["synthetic_landings"][0].update(successes=6, misses=4)
        with self.assertRaisesRegex(Failed, "landings"):
            compare(legacy, stock)


if __name__ == "__main__":
    unittest.main()
