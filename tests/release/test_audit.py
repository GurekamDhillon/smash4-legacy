"""A fully synthetic evidence folder. No game assets or live decisions.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import contextlib
import copy
import hashlib
import io
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import audit
from test_shootout import receipt
from test_crossplay import interop, RELEASE

REV = "a" * 40
OTHER = "b" * 40
NEW = "synthetic"
SLOTS = [f"s{n}" for n in range(10)]
CODES = sorted(audit.VETERANS | {NEW})


def write(path, data):
    path.write_text(json.dumps(data, sort_keys=True), encoding="utf-8")


def report():
    return {"schema": "s4-motion-1", "scope": "extended", "candidate": REV,
            "accepted": False, "fighters": {code: {"moves": 2, "move_ids": ["first", "second"],
                                                 "movement": 24, "differences": 0, "frames": 1560}
                                           for code in CODES}}


def results():
    return {key: {"status": "passed", "revision": REV, "build": "dummy",
                  "scope": "real-match", "runs": {"test": {"frames": 42, "differences": 0}}}
            for key in audit.PLATFORMS}


def records():
    checks = {key: {"checked": 1, "failed": 0, "record": "dummy"} for key in audit.REVIEWS}
    checks["source_audit"]["archive"] = archive_record()
    return {"revision": REV, "open_defects": [], "checks": checks}


DOCUMENTS = {"CREDITS.md": b"test Melee Unlocked doldecomp/melee Dolphin Cemu\nfixture contributors\n",
             "LICENSE": b"fixture license\nfixture terms\n"}
FILES = [(name, 0o100644, DOCUMENTS.get(name, b"fixture")) for name in sorted(audit.source_archive.REQUIRED)]
ZIP = audit.source_archive.build(REV, FILES)


def archive_record():
    return dict(schema="s4-source-review-1", scope="source-subset", revision=REV,
                files=len(FILES), bytes=len(ZIP), sha256=hashlib.sha256(ZIP).hexdigest(),
                excluded=[*audit.source_archive.SKIP, *audit.source_archive.SKIP_FILES])


def dummy_decisions(identity):
    return {key: {**identity, "by": "Hero", "action": key, "decision": "approved",
                  "record": "fictional unittest " + key} for key in ("pilot_playtest", "release")}


def inventory():
    return {"schema": "s4-catalog-1", "targets": ["windows-x64"], "regressions": ["test"],
            "fighters": {key: {"moves": ["first", "second"], "costumes": SLOTS.copy()} for key in CODES},
            "stages": {"test": ["alt"]}}


def trace(platform):
    lines = ["s4 frame log 1", "revision " + REV, "build dummy", "platform " + audit.LABELS[platform],
             "start_memory 0000000000000000", "script 0000000000000001", "start_time 0",
             "from 2", "frames 44", "system_functions_missing 0", "frame pictures memory threads drawn heard"]
    lines += [f"{i} {i+1}" + f" {i:016X}" * 4 for i in range(2, 44)]
    return ("\n".join(lines) + "\ncomplete\n").encode()


def materialize(root):
    for code in CODES:
        for slot in SLOTS:
            target = root / "fighters" / code / slot
            target.mkdir(parents=True)
            for kind in audit.PARTS:
                (target / (kind + ".bin")).write_bytes(f"test {code} {slot} {kind}".encode())
    for variant in ("legal", "alt"):
        target = root / "stages" / "test" / variant
        target.mkdir(parents=True)
        for kind in audit.GEOMETRY:
            (target / (kind + ".bin")).write_bytes(("test " + kind).encode())
    for name, data in DOCUMENTS.items():
        (root / name).write_bytes(data)
    (root / "NOTES.md").write_bytes(b"test only")
    write(root / "motion.json", report())
    write(root / "platforms.json", results())
    write(root / "reviews.json", records())
    write(root / "shootout.json", receipt(REV))
    write(root / "crossplay.json", interop(REV, audit.PLATFORMS))
    for platform in audit.PLATFORMS:
        folder = root / "traces" / platform
        folder.mkdir(parents=True)
        for i in (0, 1):
            (folder / f"test-{i}.txt").write_bytes(trace(platform))


class Matrix(unittest.TestCase):
    def test_full_mock_scope(self):
        self.assertEqual(audit.motion(report(), inventory(), REV), 48)
        self.assertEqual(audit.platforms(results(), inventory(), REV), 4)
        with patch.object(audit.source_archive, "review", return_value=archive_record()) as source:
            audit.reviews(records(), REV, DOCUMENTS)
            source.assert_called_once_with(REV, documents=DOCUMENTS)

    def test_source_claim_must_match_all_verified_fields(self):
        with patch.object(audit.source_archive, "review", return_value=archive_record()):
            for key, value in (("files", float(len(FILES))), ("files", 1), ("bytes", False),
                               ("sha256", "b"*64), ("revision", OTHER), ("excluded", []),
                               ("scope", "release"), ("extra", "unexpected")):
                doc = records()
                doc["checks"]["source_audit"]["archive"][key] = value
                with self.subTest(field=key), self.assertRaises(audit.Invalid):
                    audit.reviews(doc, REV, DOCUMENTS)
            for field in ("archive", "record"):
                doc = records()
                del doc["checks"]["source_audit"][field]
                with self.assertRaises(audit.Invalid):
                    audit.reviews(doc, REV, DOCUMENTS)

    def test_catalog_incomplete(self):
        for key in (*audit.PILOTS, NEW, next(iter(audit.VETERANS - audit.PILOTS))):
            doc = inventory()
            del doc["fighters"][key]
            with self.assertRaises(audit.Invalid):
                audit.catalog(json.dumps(doc).encode())

    def test_case_alias_and_missing_slots(self):
        for slots in (SLOTS[:-1], SLOTS + ["S0"], SLOTS + [".."], SLOTS + ["aux"], SLOTS + ["d:x"]):
            doc = inventory()
            doc["fighters"][NEW]["costumes"] = slots
            with self.assertRaises(audit.Invalid):
                audit.catalog(json.dumps(doc).encode())

    def test_json_does_not_hide_an_earlier_failure(self):
        for data in (b'{"field":1,"field":0}', b'{"test":NaN}', b'{"n":Infinity}', b'{"n":', b"\xff"):
            with self.assertRaises(audit.Invalid):
                audit.strict(data, "data")

    def test_motion_excludes_stale_or_inert_rows(self):
        for field, value in (("scope", "pilots"), ("accepted", True), ("candidate", OTHER)):
            with self.assertRaises(audit.Invalid):
                audit.motion({**report(), field: value}, inventory(), REV)
        for key, val in (("moves", True), ("move_ids", ["first", "extra"]), ("movement", 23),
                         ("frames", 0), ("frames", 1561), ("frames", 2600),
                         ("differences", 1), ("differences", False)):
            d = report()
            d["fighters"][NEW][key] = val
            with self.assertRaises(audit.Invalid):
                audit.motion(d, inventory(), REV)
        d = report()
        del d["fighters"][NEW]
        with self.assertRaises(audit.Invalid):
            audit.motion(d, inventory(), REV)

    def test_all_platforms_accounted_for(self):
        d = results()
        del d["ios-arm64"]
        with self.assertRaises(audit.Invalid):
            audit.platforms(d, inventory(), REV)
        pending = {"status": "untested", "reason": "test", "revision": REV}
        d["ios-arm64"] = pending
        self.assertEqual(audit.platforms(d, inventory(), REV), 3)
        d["windows-x64"] = pending
        with self.assertRaises(audit.Invalid):
            audit.platforms(d, inventory(), REV)

    def test_platform_identity_and_regressions(self):
        for key, val in (("revision", OTHER), ("scope", "synthetic"), ("runs", {}), ("status", "failed"),
                         ("runs", {"test": {"frames": 10, "differences": 1}})):
            d = results()
            d["linux-x64"][key] = val
            with self.assertRaises(audit.Invalid):
                audit.platforms(d, inventory(), REV)

    def test_portable_build_identity(self):
        base = "clang 23.1.7 config=Release -O3 -ffp-contract=off -fno-strict-aliasing "
        standard = base + "-march=x86-64-v3"
        legacy = base + "-march=x86-64 legacy-cpu"
        d = results()
        d["windows-x64"]["build"] = standard
        d["linux-x64"]["build"] = legacy
        self.assertEqual(audit.platforms(d, inventory(), REV), 4)
        for flag in ("generated-code-O0", "profiled-slices", "local-hot-units", "local-step-math",
                     "local-single-transfer", "-march=native", "-mcpu=native", "legacy-cpu",
                     "local-jump-" + "a"*64):
            d["windows-x64"]["build"] = standard + " " + flag
            with self.subTest(flag=flag), self.assertRaises(audit.Invalid):
                audit.platforms(d, inventory(), REV)
        for bad in (legacy + " -march=x86-64-v3", legacy.replace("=off", "=fast"),
                    legacy + " -ffp-contract=fast", base + "legacy-cpu"):
            with self.subTest(bad=bad), self.assertRaisesRegex(audit.Invalid, "baseline"):
                audit.check_build("linux-x64", bad)
        for platform in ("mac-arm64", "ios-arm64"):
            for wrong in (legacy, standard):
                with self.subTest(platform=platform, wrong=wrong), self.assertRaises(audit.Invalid):
                    audit.check_build(platform, wrong)

    def test_defects_and_stale_reviews(self):
        d = records()
        d["checks"]["licenses"]["failed"] = 1
        for row in (d, {**records(), "open_defects": ["x"]}, {**records(), "revision": OTHER}):
            with self.assertRaises(audit.Invalid):
                audit.reviews(row, REV, DOCUMENTS)


class PrivateFolder(unittest.TestCase):
    def setUp(self):
        mock = patch.object(audit.crossplay, "release_bytes", return_value=json.dumps(RELEASE).encode())
        self.live = mock.start()
        self.addCleanup(mock.stop)

    @classmethod
    def setUpClass(cls):
        temp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(temp.cleanup)
        cls.root = Path(temp.name) / "private"
        cls.catalog = Path(temp.name) / "catalog.json"
        write(cls.catalog, inventory())
        materialize(cls.root)
        # Only the Git boundary is mocked. Rebuild from synthetic entries
        # and verify a real temporary ZIP on every candidate inspection.
        archive = audit.source_archive
        for target, field, value in (
                (archive.audit, "ROOT", Path(temp.name).resolve()),
                (archive.audit, "git", lambda *a: REV.encode()),
                (archive.audit, "not_ignored", lambda paths: []),
                (archive.audit, "scan", lambda: 0),
                (archive, "entries", lambda revision: FILES)):
            mock = patch.object(target, field, value)
            mock.start()
            cls.addClassCleanup(mock.stop)
        cls.zip_path = cls.root / f"source-{REV}.zip"
        cls.zip_path.write_bytes(ZIP)
        cls.counts, cls.identity = audit.inspect(cls.root, cls.catalog, REV)
        cls.args = ["--catalog", str(cls.catalog), "--candidate", str(cls.root), "--revision", REV]
        write(cls.root / "candidate.json", {"schema": "s4-candidate-1", **cls.identity})
        write(cls.root / "decisions.json", dummy_decisions(cls.identity))

    def replace(self, path, value):
        self.addCleanup(path.write_bytes, path.read_bytes())
        path.write_bytes(value)

    def cli(self, *extra):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            code = audit.main([*self.args, *extra])
        self.assertNotIn(str(self.root), out.getvalue())
        return code, json.loads(out.getvalue())

    def test_benchmark_must_cover_every_control_and_meet_speed_goal(self):
        path = self.root / "shootout.json"
        self.addCleanup(path.write_bytes, path.read_bytes())
        doc = receipt(REV)
        for i, pair in enumerate(doc["controls"]["smash4pc"]["rounds"]):
            pair[i % 2]["work_us"] = [[9000, 3600]]
        write(path, doc)
        with self.assertRaisesRegex(audit.Invalid, "target missed"):
            audit.inspect(self.root, self.catalog, REV)
        del doc["controls"]["4glory-poyo"]
        write(path, doc)
        with self.assertRaisesRegex(audit.Invalid, "missing PC comparator"):
            audit.inspect(self.root, self.catalog, REV)
        path.unlink()
        with self.assertRaisesRegex(audit.Invalid, "shootout.json"):
            audit.inspect(self.root, self.catalog, REV)

    def test_consistency_is_not_release_authority(self):
        code, result = self.cli()
        self.assertEqual(code, 0)
        self.assertFalse(result["release_authorized"])
        self.assertNotIn("sha256", str(result))
        self.live.assert_called_once_with()
        self.assertEqual(result["counts"].pop("crossplay")["games"], 96)
        self.assertEqual(result["counts"], {"pilots": 6, "veterans": 23, "newcomers": 1, "costumes": 240,
                                            "alternates": 1, "legal_stages": 1, "moves": 48,
                                            "platformPairs": 6, "bothRoles": True,
                                            "tested_platforms": 4, "untested_platforms": 0, "compared_frames": 168})

    def test_release_refresh_precedes_approval(self):
        with patch.object(audit, "decisions") as decisions:
            for data in (b"{}", b"bad", json.dumps({**RELEASE, "latestVersion": "0.3.19"}).encode()):
                self.live.return_value = data
                self.assertEqual(self.cli()[0], 1)
            self.live.side_effect = ValueError("4Glory release check unavailable")
            self.assertEqual(self.cli()[0], 1)
            decisions.assert_not_called()

    def test_receipt_is_bound_to_approval_and_executable(self):
        path = self.root / "crossplay.json"
        self.replace(path, path.read_bytes() + b"\n")
        self.assertIn("stale", self.cli()[1]["error"])
        data = interop(REV, audit.PLATFORMS)
        data["builds"]["windows-x64"] = "d"*64
        write(path, data)
        self.assertIn("benchmark candidate", self.cli("--measure")[1]["error"])

    def test_partner_versions_and_runtime_bound_before_online_check(self):
        path = self.root / "shootout.json"
        self.addCleanup(path.write_bytes, path.read_bytes())
        data = receipt(REV)
        for v in ("0.3.17", "0.3.19"):
            for key in ("4glory-4xm", "4glory-poyo"):
                data["controls"][key]["version"] = v
            write(path, data)
            self.assertIn("4Glory", self.cli("--measure")[1]["error"])
        data = receipt(REV)
        data["controls"]["4glory-4xm"]["backend"] = "cemu-poyo"
        write(path, data)
        self.assertIn("identical 4Glory", self.cli()[1]["error"])
        self.live.assert_not_called()

    def test_repeated_difference_and_platform_difference(self):
        folder = self.root / "traces/windows-x64"
        changed = trace("windows-x64").replace(b"5 6 0000000000000005", b"5 6 0000000000000004")
        for i in (0, 1):
            self.replace(folder / f"test-{i}.txt", changed)
            with self.assertRaisesRegex(audit.Invalid, "first disagreement at frame 5 in memory"):
                audit.traces(self.root, results(), inventory(), REV, hashlib.sha256())

    def test_apple_traces_require_the_right_device_target(self):
        for target, other in (("ios-arm64", "macos arm64"), ("mac-arm64", "ios arm64")):
            path = self.root / "traces" / target / "test-0.txt"
            original = trace(target)
            for label in (other, "apple arm64", "ios simulator arm64", "ios catalyst arm64"):
                with self.subTest(target=target, label=label):
                    path.write_bytes(original.replace(audit.LABELS[target].encode(), label.encode()))
                    with self.assertRaises(audit.Invalid):
                        audit.traces(self.root, results(), inventory(), REV, hashlib.sha256())
                    path.write_bytes(original)

    def test_stale_and_truncated_traces(self):
        path = self.root / "traces/linux-x64/test-0.txt"
        data = trace("linux-x64")
        self.addCleanup(path.write_bytes, data)
        for bad in (data[:-12], data.replace(REV.encode(), OTHER.encode()), trace("mac-arm64"),
                    data.replace(b"build dummy", b"build unknown"), data.replace(b"frames 44", b"frames 43")):
            path.write_bytes(bad)
            with self.assertRaises(audit.Invalid):
                audit.traces(self.root, results(), inventory(), REV, hashlib.sha256())

    def test_measure_cannot_approve(self):
        self.replace(self.root / "decisions.json", b"{}")
        code, result = self.cli("--measure")
        self.live.assert_not_called()
        self.assertEqual((code, result["status"], result["identity"]), (0, "identity_only", self.identity))
        self.assertFalse(result["release_authorized"])
        self.assertEqual(self.cli()[0], 1)

    def test_shortened_notices_stop_measurement_and_final_review(self):
        for name, contents in DOCUMENTS.items():
            path = self.root / name
            self.replace(path, contents.splitlines()[0])
            for flags in (("--measure",), ()):
                code, result = self.cli(*flags)
                self.assertEqual(code, 1)
                self.assertIn("notices differ", result["error"])
                self.assertNotIn("identity", result)
            path.write_bytes(contents)
        self.live.assert_not_called()

    def test_separate_release_notices_require_new_decisions(self):
        for name, contents in DOCUMENTS.items():
            self.replace(self.root / name, contents.replace(b"\n", b"\r\n") + b"\r\nOther credits\r\n")
        code, result = self.cli("--measure")
        self.assertEqual(code, 0)
        self.assertNotEqual(result["identity"]["evidence_sha256"], self.identity["evidence_sha256"])
        self.assertIn("stale", self.cli()[1]["error"])

    def test_changed_zip_stops_measurement_and_final_review(self):
        self.replace(self.zip_path, ZIP + b"extra")
        for flags in (("--measure",), ()):
            code, result = self.cli(*flags)
            self.assertEqual(code, 1)
            self.assertIn("source archive", result["error"])
            self.assertNotIn("identity", result)
        self.live.assert_not_called()
        self.zip_path.unlink()
        self.assertEqual(self.cli("--measure")[0], 1)
        self.assertFalse(self.zip_path.exists())

    def test_history_failure_does_not_leak_or_approve(self):
        def failed():
            print(self.root)
            return 1
        with patch.object(audit.source_archive.audit, "scan", side_effect=failed):
            code, result = self.cli()
            self.assertEqual(code, 1)
            self.assertIn("history", result["error"])
            self.live.assert_not_called()

    def test_updated_archive_invalidates_prior_identity(self):
        # Simulate a change to the source packaging recipe at the same
        # revision. Even a newly consistent receipt requires fresh review.
        changed = [*FILES, ("tests/a.py", 0o100644, b"# local test")]
        data = audit.source_archive.build(REV, changed)
        self.replace(self.zip_path, data)
        doc = records()
        claim = doc["checks"]["source_audit"]["archive"]
        claim.update(files=len(changed), bytes=len(data), sha256=hashlib.sha256(data).hexdigest())
        self.replace(self.root / "reviews.json", json.dumps(doc, sort_keys=True).encode())
        with patch.object(audit.source_archive, "entries", return_value=changed):
            code, result = self.cli("--measure")
            self.assertEqual(code, 0)
            self.assertNotEqual(result["identity"]["evidence_sha256"], self.identity["evidence_sha256"])
            self.assertIn("stale", self.cli()[1]["error"])

    def test_distinct_explicit_decisions(self):
        target = self.root / "decisions.json"
        self.addCleanup(target.write_bytes, target.read_bytes())
        for key, value in (("action", "pilot_playtest"), ("by", "other"), ("record", ""),
                           ("decision", "denied"), ("revision", OTHER), ("content_sha256", "x")):
            d = dummy_decisions(self.identity)
            d["release"][key] = value
            write(target, d)
            with self.assertRaises(audit.Invalid):
                audit.decisions(self.root, self.identity)
        write(target, {**dummy_decisions(self.identity), "pilot_playtest": None})
        with self.assertRaises(audit.Invalid):
            audit.decisions(self.root, self.identity)

    def test_evidence_changes_invalidate_decisions(self):
        self.replace(self.root / "NOTES.md", b"other")
        code, result = self.cli()
        self.assertEqual(code, 1)
        self.assertIn("stale", result["error"])

    def test_swapped_icons_after_measurement(self):
        base = self.root / "fighters" / NEW
        a, b = base / "s0/stock.bin", base / "s1/stock.bin"
        initial = a.read_bytes()
        self.replace(a, b.read_bytes())
        self.replace(b, initial)
        self.assertEqual(self.cli()[0], 1)

    def test_duplicate_data_and_private_errors(self):
        first = sorted(CODES)[0]
        base = self.root / "fighters" / first
        self.replace(base / "s1/portrait.bin", (base / "s0/portrait.bin").read_bytes())
        code, result = self.cli()
        self.assertEqual(code, 1)
        self.assertNotIn("fighters/", result["error"])
        self.assertIn("s1/portrait.bin", self.cli("--details")[1]["error"])

    def test_empty_stock(self):
        self.replace(self.root / "fighters" / sorted(CODES)[0] / "s0/stock.bin", b"")
        with self.assertRaises(audit.Invalid):
            audit.content(self.root, inventory())

    def test_extra_component(self):
        target = self.root / "fighters" / sorted(CODES)[0] / "s0/stock.other"
        target.write_bytes(b"dummy")
        self.addCleanup(target.unlink)
        with self.assertRaises(audit.Invalid):
            audit.content(self.root, inventory())

    def test_each_stage_surface(self):
        for kind in audit.GEOMETRY:
            path = self.root / "stages/test/alt" / (kind + ".bin")
            initial = path.read_bytes()
            try:
                path.write_bytes(b"changed")
                with self.assertRaisesRegex(audit.Invalid, "stage geometry differs"):
                    audit.content(self.root, inventory())
            finally:
                path.write_bytes(initial)

    def test_omitted_fighter_folder(self):
        d = copy.deepcopy(inventory())
        d["fighters"]["Another"] = d["fighters"][NEW]
        with self.assertRaisesRegex(audit.Invalid, "missing catalog item"):
            audit.content(self.root, d)


if __name__ == "__main__":
    unittest.main()
