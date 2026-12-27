"""Check paired private crossplay receipts. No launcher, matchmaking or game access."""
# SPDX-License-Identifier: GPL-3.0-or-later
import hashlib
import http.client
import json
from itertools import combinations
import re

from shootout import need, obj, pin, number, version, MIN_VERSION, MOD_VERSION

BACKENDS = ("native", "cemu-poyo")
PROFILES = ("vanilla", "legacy", "4xm-" + MOD_VERSION)
WINDOWS = "windows-x64"


def require_current(tested, release):
    need(type(release) is dict and release.get("product") == "4Glory", "wrong release feed")
    latest = version(release.get("latestVersion"))
    minimum = version(release.get("minOnlineVersion"))
    need(latest == version(tested) and latest >= max(MIN_VERSION, minimum),
         "4Glory release changed or unsupported")


def release_bytes():
    # Fixed public GET only. No redirects, credentials, local fields or cached fallback.
    conn = http.client.HTTPSConnection("4glory.gg", timeout=8)
    try:
        conn.request("GET", "/v1/releases", headers={"Accept": "application/json", "Cache-Control": "no-cache"})
        with conn.getresponse() as response:
            need(response.status == 200, "4Glory release check unavailable")
            raw = response.read(65537)
            need(0 < len(raw) <= 65536, "invalid 4Glory release feed size")
            return raw
    except (OSError, http.client.HTTPException):
        raise ValueError("4Glory release check unavailable") from None
    finally:
        conn.close()


def cases(platforms):
    # First platform is the candidate. Its slot is 0 as host and 1 as joiner.
    for role in ("host", "join"):
        for a, b in combinations(sorted(platforms), 2):
            yield a, b, role, "direct", "vanilla", 2
        for peer in BACKENDS:
            for profile in PROFILES:
                yield WINDOWS, peer, role, "direct", profile, 2
            for queue in ("ranked", "unranked"):
                yield WINDOWS, peer, role, queue, "vanilla", 2
            for size in range(2, 9):
                yield WINDOWS, peer, role, "room", "vanilla", size


def unique_pin(value, seen):
    need(pin(value) not in seen, "reused evidence")
    seen.add(value)


def outcome(row):
    obj(row, "confirmed inputs states result startFrame resultFrame")
    need(all(number(row[k]) for k in ("confirmed", "startFrame", "resultFrame")) and
         row["startFrame"] < row["resultFrame"] <= row["confirmed"], "missing confirmed gameplay interval")
    for key in ("inputs", "states", "result"):
        pin(row[key])
    return row


def witness_digest(session, index, player, row):
    # The recording side pins this normalized excerpt alongside the raw trace.
    record = [session, index, player, row["slot"], row["trace"], row["replayTrace"],
              row["played"], row["corrections"], row["witness"]]
    return hashlib.sha256(json.dumps(record, sort_keys=True, separators=(",", ":")).encode("ascii")).hexdigest()


def check_witness(session, index, player, row):
    w = obj(row["witness"], "target predicted actual events")
    played = row["played"]
    need(number(w["target"]) and played["startFrame"] < w["target"] < played["resultFrame"],
         "correction outside gameplay")
    need(pin(w["predicted"]) != pin(w["actual"]), "prediction was already correct")
    events = w["events"]
    need(type(events) is list and len(events) == 5 and all(number(v) for v in events)
         and all(a < b for a, b in zip(events, events[1:])), "invalid rollback chronology")
    need(pin(row["witnessHash"]) == witness_digest(session, index, player, row),
         "unbound gameplay evidence")


def game(rows, players, local, seen, session, index):
    need(type(rows) is list and len(rows) == len(players), "missing player results")
    expected = None
    for slot, row in enumerate(rows):
        fields = "slot machine trace replayTrace played replay frames corrections desyncs finished"
        obj(row, fields + (" witness witnessHash" if slot == local else ""))
        need(type(row["slot"]) is int and row["slot"] == slot and row["finished"] is True
             and row["machine"] == players[slot]["machine"],
             "incomplete game or slot order")
        unique_pin(row["trace"], seen)
        unique_pin(row["replayTrace"], seen)
        played = outcome(row["played"])
        need(outcome(row["replay"]) == played, "replay disagreement")
        need(expected is None or expected == played, "peer disagreement")
        expected = played
        frames = row["frames"]
        need(number(frames) and frames == played["confirmed"], "unconfirmed frames")
        need(type(row["desyncs"]) is int and row["desyncs"] == 0, "desync")
        need(type(row["corrections"]) is int and int(slot == local) <= row["corrections"] <= frames,
             "missing candidate rollback or invalid correction count")
        if slot == local:
            check_witness(session, index, players[slot], row)


def grade(doc, revision, candidate, platforms):
    obj(doc, "schema revision scope authorized version title update builds profiles sessions refusals")
    need(doc["schema"] == "s4-interop-2" and doc["scope"] == "real-4glory" and doc["authorized"] is True,
         "wrong scope or unauthorized opponents")
    need(type(revision) is str and re.fullmatch("[a-f0-9]{40}", revision) and int(revision, 16)
         and doc["revision"] == revision, "wrong candidate revision")
    need(doc["title"] == "0005000010144F00" and type(doc["update"]) is int and doc["update"] == 304,
         "expected USA v304")
    need(version(doc["version"]) >= MIN_VERSION, "obsolete 4Glory version")
    need({WINDOWS, "linux-x64"} <= set(platforms), "missing ordinary cross-platform pair")
    profiles = obj(doc["profiles"], " ".join(PROFILES))
    builds = obj(doc["builds"], " ".join((*platforms, *BACKENDS)))
    need(builds[WINDOWS] == pin(candidate), "different benchmark candidate")
    for values in (builds, profiles):
        need(len({pin(v) for v in values.values()}) == len(values), "indistinct builds or profile hashes")
    expected = set(cases(platforms))
    sessions = doc["sessions"]
    need(type(sessions) is list and len(sessions) == len(expected), "missing or extra sessions")
    seen = set()
    totals = dict(directGames=0, roomGames=0, rankedGames=0, unrankedGames=0)
    for s in sessions:
        obj(s, "candidate peer role queue profile size session players games")
        a, b, role, queue, profile, size = key = tuple(s[k] for k in
            ("candidate", "peer", "role", "queue", "profile", "size"))
        need(type(size) is int and all(type(x) is str for x in key[:-1]) and key in expected,
             "duplicate or unexpected pairing")
        expected.remove(key)
        unique_pin(s["session"], seen)
        local = int(role == "join")
        need(type(s["players"]) is list and len(s["players"]) == size, "missing player")
        machines = set()
        for i, player in enumerate(s["players"]):
            obj(player, "machine exe version profileHash authorized")
            unique_pin(player["machine"], machines)
            endpoint = a if i == local else b
            target = doc["version"] if endpoint in BACKENDS else revision
            need(player["authorized"] is True and player["exe"] == builds[endpoint]
                 and player["version"] == target and player["profileHash"] == profiles[profile],
                 "player identity, authorization, version or profile mismatch")
        need(type(s["games"]) is list and len(s["games"]) == 2, "game and rematch required")
        for index, rows in enumerate(s["games"]):
            game(rows, s["players"], local, seen, s["session"], index)
        if b in BACKENDS:
            totals[queue + "Games"] += len(s["games"])
    negative = {(peer, role, reason) for peer in BACKENDS for role in ("host", "join")
                for reason in ("profile", "version")}
    need(type(doc["refusals"]) is list and len(doc["refusals"]) == len(negative), "missing refusals")
    for r in doc["refusals"]:
        obj(r, "peer role reason trace version profileHash candidateProfileHash candidateMachine peerMachine "
               "candidateExe peerExe refused frames")
        key = (r["peer"], r["role"], r["reason"])
        need(all(type(x) is str for x in key) and key in negative, "missing or duplicate refusal")
        negative.remove(key)
        unique_pin(r["trace"], seen)
        need(pin(r["candidateMachine"]) != pin(r["peerMachine"]) and r["candidateExe"] == candidate
             and r["candidateProfileHash"] == profiles["vanilla"]
             and r["refused"] is True and type(r["frames"]) is int and r["frames"] == 0,
             "refusal must precede play on separate machines")
        same_version = version(r["version"]) == version(doc["version"])
        need(same_version == (r["reason"] == "profile") and
             same_version == (pin(r["peerExe"]) == builds[r["peer"]]) and
             (same_version or r["peerExe"] not in builds.values()) and
             r["profileHash"] == profiles["legacy" if same_version else "vanilla"],
             "wrong mismatch control")
    games = sum(totals.values())
    return dict(revision=revision, scope=doc["scope"], independent=True, version=doc["version"],
                backends=list(BACKENDS), matchedProfiles=list(PROFILES), runtimes=2, roles=2,
                roomSizes=7, games=games, rematches=games//2, correctedGames=games, matchedReplays=games,
                profileRefusals=4, versionRefusals=4, desyncs=0, **totals)
