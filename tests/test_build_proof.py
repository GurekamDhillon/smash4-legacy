"""False completion and folder ownership checks, using only temporary files.

All cleanup calls under test have mocked deletion primitives.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import hashlib
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import build_game as build


class Proof(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve()
        self.game = self.root / "synthetic.wua"
        self.game.write_bytes(b"fixture")

    def call(self, *options):
        return self.invoke("--game", str(self.game), "--other-file", *options)

    def invoke(self, *options):
        with patch.object(sys, "argv", ["test", "--folder", str(self.root), *options]), \
                patch.object(build, "git", side_effect=lambda *args: "a" * 40 if args[0] == "rev-parse" else ""), \
                patch.object(build, "NEEDS_GB", 0), patch.object(build.shutil, "which", return_value="tool"):
            return build.main()

    def fake_run(self, command, log, **opts):
        if Path(command[0]).stem == "wua_get":
            target = Path(opts["cwd"]) / command[-1]
            self.assertFalse(target.exists())
            target.write_bytes(self.game.read_bytes())
        if command[0] == sys.executable:
            digest = hashlib.sha1(Path(command[2]).read_bytes()).hexdigest()
            gen = Path(command[3])
            gen.mkdir(exist_ok=True)
            (gen / "report.json").write_text(json.dumps(dict(sha1=digest, files=1, instructions=1, functions=1)))
        return 0

    def test_rpx_must_be_a_standalone_build(self):
        with patch.object(build, "run") as runner:
            for flags in ((), ("--game", str(self.game), "--build-only")):
                with self.assertRaisesRegex(build.Failed, "requires --build-only"):
                    self.invoke("--rpx", str(self.game), *flags)
            runner.assert_not_called()

    def test_rpx_checked_and_boot_mode_is_reversible(self):
        source = self.root / "original.rpx"
        source.write_bytes(b"local synthetic program")
        digest = hashlib.sha1(source.read_bytes()).hexdigest()
        with patch.object(build.check_smash4_dump, "KNOWN", digest):
            for flag, value in ((["--boot-build"], "ON"), ([], "OFF")):
                with patch.object(build, "run", side_effect=self.fake_run) as runner:
                    self.assertEqual(0, self.invoke("--rpx", str(source), "--build-only", *flag))
                    commands = [call.args[0] for call in runner.call_args_list]
                    self.assertEqual(len(commands), 3)
                    self.assertEqual(commands[0][2], source)
                    self.assertIn("-DS4_BOOT_BUILD=" + value, commands[1])
                    self.assertIn("-DS4_CHECK_RETURNS=ON", commands[1])
                    self.assertIn("-DS4_REVISION=" + "a" * 40, commands[1])
                    self.assertIn("headless", commands[2])
                    self.assertFalse((self.root / "dumps").exists())
                    self.assertEqual(source.read_bytes(), b"local synthetic program")
        self.assertIn("Input: RPX only", (self.root / "evidence/report.txt").read_text())

    def test_legacy_cpu_is_explicit_and_reversible_for_both_build_trees(self):
        for flags, value in ((["--legacy-cpu"], "ON"), ([], "OFF")):
            with patch.object(build, "run", side_effect=self.fake_run) as runner:
                self.assertEqual(0, self.call("--build-only", *flags))
            configs = [c.args[0] for c in runner.call_args_list if c.args[0][:2] == ["cmake", "-S"]]
            self.assertEqual(len(configs), 2)
            for command in configs:
                self.assertIn("-DS4_LEGACY_CPU=" + value, command)
            for name in ("HOT_UNITS", "STEP_MATH", "SINGLE_TRANSFER"):
                self.assertIn("-DS4_LOCAL_" + name + "=OFF", configs[-1])
            report = (self.root / "evidence/report.txt").read_text()
            self.assertEqual("CPU target: legacy-cpu" in report, value == "ON")
            self.assertIn("Revision: " + "a" * 40, report)

    def test_legacy_cpu_rejects_local_experiments_before_running_tools(self):
        with patch.object(build, "run") as runner, patch.object(sys, "stderr"):
            for flag in ("--local-hot-units", "--local-step-math", "--local-single-transfer"):
                with self.subTest(flag=flag), self.assertRaises(SystemExit) as rejected:
                    self.call("--legacy-cpu", flag)
                self.assertEqual(rejected.exception.code, 2)
            runner.assert_not_called()

    def test_legacy_cpu_requires_matching_log_identity(self):
        path = self.root / "trace"
        prefix = "s4 frame log 1\nrevision abc\nbuild clang "
        suffix = ("\nplatform synthetic\nstart_memory 0000000000000000\nscript 0000000000000000\n"
                  "start_time 0\nfrom 0\nframes 1\nsystem_functions_missing 0\n"
                  "frame pictures memory threads drawn heard\n0 1" + " 0000000000000000"*4 + "\ncomplete\n")
        flags = "-O3 -ffp-contract=off -fno-strict-aliasing -march=x86-64 legacy-cpu"
        path.write_text(prefix + flags + suffix, encoding="ascii")
        self.assertIsNone(build.compare(path, path, legacy_cpu=True))
        self.assertIsNotNone(build.compare(path, path))
        for bad in (flags.replace(" legacy-cpu", ""), flags.replace("x86-64", "x86-64-v3"),
                    flags.replace("contract=off", "contract=fast"), flags + " local-hot-units",
                    flags + " -march=native"):
            path.write_text(prefix + bad + suffix, encoding="ascii")
            self.assertIsNotNone(build.compare(path, path, legacy_cpu=True))

    def test_both_routes_reject_wrong_digest_before_recompiling(self):
        for args in (("--game", str(self.game)), ("--rpx", str(self.game), "--build-only")):
            with patch.object(build, "run", side_effect=self.fake_run) as runner:
                with self.assertRaisesRegex(build.Failed, "v304"):
                    self.invoke(*args)
                self.assertNotIn(sys.executable, [c.args[0][0] for c in runner.call_args_list])
                self.assertFalse((self.root / "dumps/cross_f.rpx").exists())

    def test_recompiler_proof_must_pin_checked_bytes(self):
        with patch.object(build, "run", return_value=0) as runner:
            with self.assertRaisesRegex(build.Failed, "recompiler report"):
                self.invoke("--rpx", str(self.game), "--build-only", "--other-file")
            self.assertEqual(runner.call_count, 1)

    def test_inputs_and_clean_do_not_overlap_managed_paths(self):
        target = self.root / "dumps/cross_f.rpx"
        target.parent.mkdir()
        target.write_bytes(b"retain")
        with patch.object(build, "run") as runner, patch.object(build.shutil, "rmtree") as remove:
            for args in (("--game", str(self.root)), ("--rpx", str(target), "--build-only"),
                         ("--game", str(target)), ("--game", str(target), "--clean"),
                         ("--game", str(self.game), "--script", str(target))):
                with self.assertRaisesRegex(build.Failed, "overlaps"):
                    self.invoke(*args)
            runner.assert_not_called()
            remove.assert_not_called()
        self.assertEqual(target.read_bytes(), b"retain")

    def test_different_existing_dump_is_never_replaced(self):
        target = self.root / "dumps/cross_f.rpx"
        target.parent.mkdir()
        target.write_bytes(b"retain")
        with patch.object(build, "run", side_effect=self.fake_run):
            with self.assertRaisesRegex(build.Failed, "existing program differs"):
                self.call("--build-only")
        self.assertEqual(target.read_bytes(), b"retain")

    def test_linked_output_cannot_truncate_the_input(self):
        logs = self.root / "logs"
        logs.mkdir()
        os.link(self.game, logs / "tools.txt")
        with patch.object(build, "run") as runner:
            with self.assertRaisesRegex(build.Failed, "linked"):
                self.call()
            runner.assert_not_called()
        self.assertEqual(self.game.read_bytes(), b"fixture")

    def test_clean_preserves_replaced_and_standalone_programs(self):
        source = self.root / "dumps/cross_f.rpx"
        with patch.object(build, "run", side_effect=self.fake_run):
            self.invoke("--rpx", str(self.game), "--build-only", "--other-file")
            source.parent.mkdir(exist_ok=True)
            source.write_bytes(b"unrelated")
            with patch.object(build.shutil, "rmtree"), patch.object(Path, "unlink", autospec=True) as delete:
                self.invoke("--clean")
                delete.assert_called_once_with(self.root / ".s4-build-owner")
            self.assertEqual(source.read_bytes(), b"unrelated")

    def test_clean_recognizes_only_matching_cached_program(self):
        source = self.root / "dumps/cross_f.rpx"
        with patch.object(build, "run", side_effect=self.fake_run):
            self.call("--build-only")
        with patch.object(build.shutil, "rmtree"), patch.object(Path, "unlink", autospec=True) as delete:
            self.invoke("--clean")
            self.assertEqual(delete.call_args_list[0].args, (source,))
            delete.reset_mock()
            source.write_bytes(b"replacement")
            self.invoke("--clean")
            delete.assert_called_once_with(self.root / ".s4-build-owner")

    def test_text_output_cannot_become_a_recursive_cleanup_target(self):
        with patch.object(build, "run", side_effect=self.fake_run):
            self.invoke("--rpx", str(self.game), "--build-only", "--other-file")
        (self.root / "evidence/run1.txt").mkdir()
        with patch.object(build.shutil, "rmtree") as remove, patch.object(Path, "unlink") as delete:
            with self.assertRaisesRegex(build.Failed, "wrong file type"):
                self.invoke("--clean")
            remove.assert_not_called()
            delete.assert_not_called()

    def test_unexpected_failure_does_not_certify_build(self):
        with patch.object(build, "run", side_effect=OSError("test interruption")):
            with self.assertRaises((OSError, build.Failed)):
                self.call()
        report = (self.root / "evidence/report.txt").read_text(encoding="utf-8")
        self.assertIn("Result: NOT DONE", report)

    def test_unowned_folder_is_untouched(self):
        (self.root / "build").mkdir()
        with patch.object(build.shutil, "rmtree") as remove, patch.object(Path, "unlink") as unlink:
            with self.assertRaises(build.Failed):
                self.call("--clean")
            remove.assert_not_called()
            unlink.assert_not_called()

    def test_clean_recognizes_a_new_workspace(self):
        with patch.object(build, "run", side_effect=build.Failed("synthetic stop")):
            with self.assertRaises(build.Failed):
                self.call()
        (self.root / "build").mkdir(exist_ok=True)
        with patch.object(build.shutil, "rmtree") as remove, patch.object(Path, "unlink", autospec=True) as unlink:
            self.assertEqual(0, self.call("--clean"))
            remove.assert_called_once_with(self.root / "build")
            unlink.assert_called_once_with(self.root / ".s4-build-owner")

    def test_equal_truncated_logs_with_footer(self):
        log = self.root / "trace"
        first = ("s4 frame log 1\nrevision abc\nbuild clang\nplatform synthetic\n"
                 "start_memory 0000000000000000\nscript 0000000000000000\nstart_time 0\n"
                 "from 8\nframes 10\nsystem_functions_missing 0\nframe pictures memory threads drawn heard\n")
        hashes = " 0000000000000000" * 4
        for rows in ("", f"8 1{hashes}\n", f"8 1{hashes}\n8 2{hashes}\n"):
            log.write_text(first + rows + "complete\n", encoding="ascii")
            self.assertIsNotNone(build.compare(log, log))
        log.write_text(first + f"8 1{hashes}\n9 2{hashes}\ncomplete\n", encoding="ascii")
        self.assertIsNone(build.compare(log, log))
        self.assertIsNotNone(build.compare(log, log, (8, 11)))
        self.assertIsNotNone(build.compare(log, log, (8, 10), "stale"))


if __name__ == "__main__":
    unittest.main()
