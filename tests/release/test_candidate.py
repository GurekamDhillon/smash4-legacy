"""Synthetic joins and mutation checks. No installed game needed."""
# SPDX-License-Identifier: GPL-3.0-or-later
import unittest
from copy import deepcopy
import candidate as c


class BoundReview(unittest.TestCase):
    def setUp(self):
        self.package = dict(revision="1"*40, sha256="2"*64, files=123)
        self.source = dict(self.package, scope="source-subset", schema="s4-source-review-1")
        flags = dict(profiles=2, native_started=False, gameplay_accepted=False)
        self.upgrade = dict(flags, candidate=self.package.copy(), prompts=12, preserved=6,
                            previous=dict(revision=c.profile_upgrade.BASE, sha256=c.profile_upgrade.BASE_SHA))
        self.first = dict(flags, candidate=self.package.copy(), missing_prompts=4, synthetic_processes=12,
                          complete=4, truncated_rejected=4, process_failures_rejected=4, preserved=4)
        self.before = dict(layout=dict(route="layout_candidate"), catalog=dict(markers=10))
        self.after = deepcopy(self.before)

    def join(self):
        return c.bind(self.source, self.upgrade, self.first, self.before, self.after)

    def test_digest(self):
        output = self.join()
        self.assertEqual(output["evidence_sha256"], c.digest(output["evidence"]))
        self.assertIs(output["release_approved"], False)
        self.assertIs(output["gameplay_accepted"], False)
        self.after["catalog"]["markers"] += 1
        with self.assertRaises(ValueError):
            self.join()
        self.before["catalog"]["markers"] += 1
        self.assertNotEqual(output["evidence_sha256"], self.join()["evidence_sha256"])

    def test_mixed_artifacts(self):
        for row in (self.first, self.upgrade):
            for field in self.package:
                row["candidate"][field] = "changed"
                with self.subTest(field=field), self.assertRaises(ValueError):
                    self.join()
                row["candidate"][field] = self.package[field]
        self.upgrade["previous"]["revision"] = self.package["revision"]
        with self.assertRaises(ValueError):
            self.join()

    def test_incomplete(self):
        for row in (self.first, self.upgrade):
            for key, old in row.items():
                if type(old) not in (int, bool):
                    continue
                row[key] = True if type(old) is bool else old - 1
                with self.subTest(field=key), self.assertRaises(ValueError):
                    self.join()
                row[key] = old


if __name__ == "__main__":
    unittest.main()
