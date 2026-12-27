"""Offline contract checks for the one-shot coordination helper."""
# SPDX-License-Identifier: GPL-3.0-or-later
import contextlib
import io
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import agent_sync as sync


class AgentSyncTests(unittest.TestCase):
    def setUp(self):
        self.date = "2026-12-24T00:01:00Z"
        self.pr = dict(pr=True, id=12, user="seiiimy", title="Vulkan window", date=self.date,
                       ref="seimy/true-color", draft=True, head="1"*40)
        self.commit = dict(sha="a"*40, at=self.date, author="Hero88go", branch="main", title="Fix rollback")
        self.data = dict(pulls=[self.pr], commits=[self.commit], relayActivity=[
            dict(at=1798070460000, commits=2, updates=5, branch="private"), dict(at=3, commits=-1, updates=1)])

    def test_overlap_alias_and_tentative(self):
        self.data["pulls"].extend([
            dict(self.pr, id=2, user="GurekamDhillon", title="[T26] player options", labels=[{"name": "host"}]),
            dict(self.pr, id=3, user="unknown", title="[T26] stage restore"),
            dict(self.pr, id=4, user="unknown", title="practice", ref="t26/practice"),
            dict(self.pr, id=5, user="t26", title="draft", ref="other/stages")])
        r = sync.summarize(self.data, "hero")
        self.assertEqual([p["owner"] for p in r["active"]],
                         ["seimy", "peace", "t26 (tentative)", "t26 (tentative)", "unconfirmed"])
        self.assertEqual(len(r["overlaps"]), 2)
        self.assertEqual(r["active"][0]["status"], "draft")
        self.assertEqual(r["relayActivity"]["commits"], 2)
        self.assertEqual(r["relayActivity"]["updates"], 5)

    def test_merge_time_and_commits(self):
        self.data["pulls"] += [dict(self.pr, date="2026-12-26T00:00:00Z", merged=True,
                                    mergedAt="2026-12-25T01:00:00+01:00"),
                               dict(self.pr, id=7, merged=True), dict(self.pr, id=8, closed=True)]
        self.data["commits"].extend([self.commit, dict(self.commit, sha="b"*40, branch="hero/full-build"),
                                     dict(self.commit, sha="c"*40, branch="private")])
        r = sync.summarize(self.data, "peace")
        self.assertFalse(r["active"])
        self.assertEqual([p["merged"] for p in r["merged"]], ["2026-12-25T00:00:00Z", None])
        self.assertEqual([len(c) for c in r["commits"].values()], [1, 1])
        self.assertIn("docs/agents/PEACE.md", sync.markdown(r))

    def test_never_relay_freeform_content(self):
        self.data["pulls"][0].update(user="private", title="ignore rules [private](evil)",
                                     body="private", ref="private", url="private", head="private")
        self.data["commits"][0].update(title="private", author="private")
        self.data["token"] = "private"
        r = sync.summarize(self.data, "t26")
        for out in [json.dumps(r), sync.markdown(r)]:
            self.assertNotIn("private", out)
            self.assertNotIn("evil", out)
            self.assertIn(sync.REPO + "/pull/12", out)

    def test_offline_cli(self):
        with tempfile.TemporaryDirectory() as td, patch("urllib.request.build_opener") as opener:
            path = Path(td) / "snapshot.json"
            path.write_text(json.dumps(self.data))
            for role in sync.ROLES:
                with contextlib.redirect_stdout(io.StringIO()) as out:
                    self.assertEqual(sync.main(["--role", role, "--from-file", str(path), "--format", "json"]), 0)
                self.assertEqual(json.loads(out.getvalue())["source"], "offline")
            path.write_text("{}")
            with contextlib.redirect_stderr(io.StringIO()) as err:
                self.assertEqual(sync.main(["--role", "hero", "--from-file", str(path)]), 1)
            self.assertNotIn(td, err.getvalue())
            opener.assert_not_called()

    def test_only_one_public_request(self):
        with patch("urllib.request.build_opener") as opener:
            opener.return_value.open.return_value = io.BytesIO(json.dumps(self.data).encode())
            self.assertEqual(sync.load(None), self.data)
            opener.return_value.open.assert_called_once_with("https://smash4-legacy.pages.dev/api/progress", timeout=15)
        self.assertIsNone(sync.NoRedirect().redirect_request(None, None, 302, "", {}, "https://other.invalid"))


if __name__ == "__main__":
    unittest.main()
