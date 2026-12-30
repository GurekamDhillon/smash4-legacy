"""Bind two installed launcher rehearsals and the mounted US catalog to one source ZIP."""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
from hashlib import sha256
import json
from pathlib import Path
import sys

import first_run
import profile_upgrade
from profile_upgrade import archive, require

sys.path.insert(0, str(archive.audit.ROOT / "tools"))
import base_readiness
import dlc_inventory


def digest(value):
    return sha256(json.dumps(value, sort_keys=True, separators=(",", ":"),
                             allow_nan=False).encode()).hexdigest()


def current():
    git = archive.audit.git
    require(not git("status", "--porcelain"), "use a clean candidate checkout")
    return git("rev-parse", "HEAD").decode().strip()


def catalog(game):
    layout = base_readiness.inspect(game)
    require(layout["route"] == "layout_candidate", "need full base and update layout")
    base = [d for d in game.iterdir() if base_readiness._plain(d, True) and
            base_readiness._title(d) == (base_readiness.TITLE_IDS["base"], 16)]
    require(len(base) == 1, "expected US base v16")
    return dict(layout=layout, catalog=dlc_inventory.inventory(game, base[0]))


def bind(source, upgrade, first, before, after):
    expected = {k: source[k] for k in ("revision", "sha256", "files")}
    require(source["scope"] == "source-subset" and source["schema"] == "s4-source-review-1",
            "wrong source scope")
    require(digest(before) == digest(after), "installation inventory changed")
    for row, counts in (
        (upgrade, dict(profiles=2, prompts=12, preserved=6)),
        (first, dict(profiles=2, missing_prompts=4, synthetic_processes=12, complete=4,
                     truncated_rejected=4, process_failures_rejected=4, preserved=4)),
    ):
        require(row["candidate"] == expected, "different installed revision or package")
        require(row["native_started"] is False and row["gameplay_accepted"] is False,
                "unexpected test scope")
        require(all(type(row[k]) is int and row[k] == n for k, n in counts.items()),
                "incomplete launcher runs")
    require(upgrade["previous"]["revision"] == profile_upgrade.BASE and
            upgrade["previous"]["sha256"] == profile_upgrade.BASE_SHA, "wrong upgrade baseline")
    evidence = dict(source=source, upgrade=upgrade, first_run=first, installed_inventory=before)
    return dict(schema="source-rehearsal-1", revision=source["revision"],
                evidence=evidence, evidence_sha256=digest(evidence),
                native_started=False, gameplay_accepted=False, release_approved=False)


def rehearse(game, create):
    revision = current()
    source = archive.review(revision, create=create)
    before = catalog(game)
    upgrade = profile_upgrade.rehearse(game)
    first = first_run.rehearse(game)
    result = bind(source, upgrade, first, before, catalog(game))
    require(current() == revision and archive.review(revision) == source,
            "checkout or archive changed during rehearsal")
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", type=Path)
    parser.add_argument("--create", action="store_true", help="create the source ZIP exclusively")
    args = parser.parse_args()
    print(json.dumps(rehearse(args.game.resolve(strict=True), args.create), sort_keys=True))
