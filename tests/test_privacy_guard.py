"""Regression checks in disposable repositories with invented data only."""
import json
import pathlib
import runpy
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

ROOT = pathlib.Path(__file__).resolve().parents[1]


class PrivacyCheck(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.repo = pathlib.Path(tmp.name)
        (self.repo / "tests").mkdir()
        self.check = self.repo / "tests/test_no_game_files.py"
        shutil.copyfile(ROOT / "tests/test_no_game_files.py", self.check)
        shutil.copyfile(ROOT / ".gitignore", self.repo / ".gitignore")
        self.git("init", "-q")
        self.git("add", ".")
        self.git("commit", "-qm", "baseline")
        self.file = self.repo / "example.bin"

    def git(self, *args, data=None):
        cmd = ["git", "-c", "user.name=Test", "-c", "user.email=test@example.invalid",
               "-c", "commit.gpgsign=false", "-c", "core.autocrlf=false", *args]
        return subprocess.run(cmd, cwd=self.repo, input=data, check=True, capture_output=True).stdout.strip()

    def expect(self, code, message):
        result = subprocess.run([sys.executable, str(self.check)], cwd=self.repo,
                                capture_output=True, text=True)
        output = result.stdout + result.stderr
        self.assertEqual(result.returncode, code, output)
        self.assertIn(message, output)
        return output

    def test_clean(self):
        self.expect(0, "OK:")

    def test_ignore_exceptions_and_tracked_probe(self):
        with (self.repo / ".gitignore").open("a", encoding="utf-8") as rules:
            rules.write("\n!test.dat\n")
        (self.repo / "test.gcm").write_bytes(b"fixture")
        self.git("add", "-f", ".gitignore", "test.gcm")
        output = self.expect(1, "not ignored by git: test.dat")
        self.assertIn("not ignored by git: test.gcm", output)
        self.assertEqual(output.count("not ignored by git:"), 2)

    def test_ignore_batch(self):
        probe = runpy.run_path(str(self.check))["not_ignored"]
        with mock.patch.object(subprocess, "run", wraps=subprocess.run) as run:
            self.assertEqual(probe(["test.gcm", "test.dat", "model.vbn"]), [])
            run.assert_called_once()
        self.assertEqual(probe(["one.txt", "two.txt"]), ["one.txt", "two.txt"])

    def test_ignore_batch_errors(self):
        probe = runpy.run_path(str(self.check))["not_ignored"]
        for code, out in ((0, b"test.dat"), (0, b"other.dat\0"), (1, b"test.dat\0"),
                          (0, b"test.dat\0test.dat\0"), (128, b"test.dat\0")):
            result = subprocess.CompletedProcess(["git"], code, stdout=out)
            with self.subTest(code=code, out=out), mock.patch.object(subprocess, "run", return_value=result):
                with self.assertRaises(subprocess.CalledProcessError if code == 128 else ValueError):
                    probe(["test.dat"])

    def history_only(self, tree):
        # A merge containing files absent from either parent, deleted again
        # before the tip. Leave the baseline index and working tree alone.
        parent = self.git("rev-parse", "HEAD")
        base = self.git("rev-parse", "HEAD^{tree}")
        side = self.git("commit-tree", base, "-p", parent, "-m", "side")
        merge = self.git("commit-tree", tree, "-p", parent, "-p", side, "-m", "merge")
        tip = self.git("commit-tree", base, "-p", merge, "-m", "remove")
        self.git("update-ref", "HEAD", tip)

    def test_shared_subtree_in_merge_only(self):
        oid = self.git("rev-parse", "HEAD:.gitignore")
        shared = self.git("mktree", "-z", data=b"100644 blob " + oid + b"\todd\t\n\xff.txt\0")
        self.history_only(self.git("mktree", "-z", data=b"040000 tree " + shared + b"\ta\0" +
                                   b"040000 tree " + shared + b"\tprivate\0"))
        self.expect(1, "must not be in git: 'private/odd")

    def test_nested_repository_in_merge_only(self):
        oid = self.git("rev-parse", "HEAD")
        self.history_only(self.git("mktree", "-z", data=b"160000 commit " + oid + b"\tnested\0"))
        self.expect(1, "cannot audit nested repository")

    def test_missing_historical_subtree(self):
        missing = b"1" * len(self.git("rev-parse", "HEAD"))
        tree = self.git("mktree", "-z", "--missing", data=b"040000 tree " + missing + b"\tmissing\0")
        self.history_only(tree)
        self.expect(2, "Audit incomplete")

    def test_private_slot_comparison(self):
        self.file.write_text("// Private build output. Do not distribute.\n")
        self.git("add", "example.bin")
        self.expect(1, "C++ generated from the game")

    def stage_layout(self):
        layers = self.repo / "mod/menus/layers"
        layers.mkdir(parents=True)
        layout = layers / "layout.json"
        layout.write_text(json.dumps({"assets": {"demo": {
            "a": {"file": "layers/local.png", "in_repo": False},
            "b": {"file": "layers/public.png"}
        }}}), encoding="utf-8")
        self.git("add", "mod")
        return layers

    def test_public_layer_and_untracked_private_layer(self):
        layers = self.stage_layout()
        (layers / "local.png").write_bytes(b"local only")
        (layers / "public.png").write_bytes(b"public")
        self.git("add", "mod/menus/layers/public.png")
        self.expect(0, "OK:")

    def test_private_layer_in_index(self):
        layers = self.stage_layout()
        (layers / "LOCAL.png").write_bytes(b"synthetic")
        self.git("add", "-f", "mod/menus/layers/LOCAL.png")
        self.expect(1, "private menu layer in git")

    def test_deleted_manifest_does_not_clear_exclusion(self):
        layers = self.stage_layout()
        self.git("commit", "-qm", "add layout")
        self.git("rm", "--cached", "mod/menus/layers/layout.json")
        (layers / "local.png").write_bytes(b"synthetic")
        self.git("add", "-f", "mod/menus/layers/local.png")
        self.expect(1, "private menu layer in git")

    def test_unreadable_manifest(self):
        layers = self.stage_layout()
        (layers / "layout.json").write_bytes(b"not json")
        self.git("add", "mod")
        self.expect(2, "invalid menu layout")

    def test_staged_then_rewritten(self):
        self.file.write_bytes(b"NTWU synthetic")
        self.git("add", "example.bin")
        self.file.write_bytes(b"clean")
        self.expect(1, "Wii U texture")

    def test_deleted_from_history_tip(self):
        self.file.write_bytes(b"\x7fELF synthetic")
        self.git("add", "example.bin")
        self.git("commit", "-qm", "synthetic marker")
        self.git("rm", "-q", "example.bin")
        self.git("commit", "-qm", "delete")
        self.expect(1, "ELF/RPX")

    def test_forced_private_name(self):
        (self.repo / "private").mkdir()
        (self.repo / "private/test file.txt").write_bytes(b"hello")
        self.git("add", "-f", "private/test file.txt")
        self.expect(1, "must not be in git")

    def test_generated_code(self):
        (self.repo / "generated").mkdir()
        (self.repo / "generated/test.cpp").write_bytes(b"hello")
        self.git("add", "-f", "generated/test.cpp")
        self.expect(1, "must not be in git")

    def test_forced_build_output(self):
        (self.repo / "build").mkdir()
        (self.repo / "build/result.bin").write_bytes(b"synthetic")
        self.git("add", "-f", "build/result.bin")
        self.expect(1, "must not be in git")

    def test_forced_executable_outside_build(self):
        (self.repo / "output.EXE").write_bytes(b"synthetic")
        self.git("add", "-f", "output.EXE")
        self.expect(1, "must not be in git")

    def stage(self, name, data):
        path = self.repo / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
        self.git("add", "-f", name)

    def test_generated_code_under_another_name(self):
        self.stage("game/fighter.txt", b"// Generated by recomp.py from the game. Private: never upload.\r\nint a;\r\n")
        self.expect(1, "C++ generated from the game")

    def test_generated_code_below_other_text(self):
        self.stage("game/notes.cpp", b"// my notes\n\n  // Generated by recomp.py from the game.\nint a;\n")
        self.expect(1, "C++ generated from the game")

    def test_generated_code_deleted_later(self):
        self.stage("game/a.cpp", b"// Generated by recomp.py.\n")
        self.git("commit", "-qm", "synthetic")
        self.git("rm", "-q", "game/a.cpp")
        self.git("commit", "-qm", "delete")
        self.expect(1, "C++ generated from the game")

    def test_renamed_loose_outfit_pack(self):
        self.stage("out/notes.txt", b"S4OUTF1\nsynthetic")
        self.expect(1, "loose outfit pack")

    def test_renamed_compiled_outfit_pack(self):
        self.stage("out/notes.txt", b"S4OUTF2\nsynthetic")
        self.expect(1, "compiled outfit pack")

    def test_forced_outfit_packages(self):
        names = ("content/patch/data/fighter/fox/model/body/c08/packed",
                 "Patch/Data(us_fr)/param/PACKED", "patch/resource(us_sp)",
                 "content/patch/patchlist", "model.NUD", "model.vbn")
        for name in names:
            self.stage(name, b"synthetic")
        output = self.expect(1, "must not be in git")
        for name in names:
            self.assertIn("must not be in git: " + repr(name.casefold()), output.casefold())

    def test_patch_source_unaffected(self):
        self.stage("tools/patch/data/packed.py", b"# source")
        self.stage("docs/patch/resource.md", b"Notes")
        self.expect(0, "OK:")

    def test_memory_image_under_another_name(self):
        self.stage("docs/picture.bin", b"S4IM\0\0\0\0")
        self.expect(1, "game memory image")

    def test_melee_stats_under_another_name(self):
        self.stage("docs/numbers.json", b'{\n "rules": {\n  "launch_speed_per_knockback": 0\n }\n}\n')
        self.expect(1, "stats read from the Melee disc")

    def test_generated_marker_not_staged(self):
        self.stage("example.cpp", b"clean")
        (self.repo / "example.cpp").write_bytes(b"// Generated by recomp.py.\n")
        self.expect(1, "C++ generated from the game")

    def test_recompiler_itself_is_allowed(self):
        for name in ("recomp/recomp.py", "runtime/ppc/image.h", "tools/melee_stats.py", "tests/test_privacy_guard.py"):
            self.stage(name, (ROOT / name).read_bytes())
        self.expect(0, "OK:")

    def test_missing_ignore(self):
        (self.repo / ".gitignore").write_bytes(b"")
        self.git("add", ".gitignore")
        self.expect(1, "not ignored by git")

    def test_unstaged_marker(self):
        self.file.write_bytes(b"clean")
        self.git("add", "example.bin")
        self.file.write_bytes(b"NTP3 synthetic")
        self.expect(1, "Wii U texture")

    def test_ignore_only_fixed_locally(self):
        ignore = self.repo / ".gitignore"
        ignore.write_bytes(b"")
        self.git("add", ".gitignore")
        shutil.copyfile(ROOT / ".gitignore", ignore)
        self.expect(1, "unstaged .gitignore")

    def test_oversize(self):
        self.file.write_bytes(b"x" * (10 * 1024 * 1024 + 1))
        self.git("add", "example.bin")
        self.expect(2, "larger than 10 MB")

    def test_missing_history(self):
        self.git("checkout", "--orphan", "empty")
        self.expect(2, "Audit incomplete")


if __name__ == "__main__":
    unittest.main()
