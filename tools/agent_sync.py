"""One public progress snapshot for a Smash 4 Legacy contributor. Python 3.12.

python tools/agent_sync.py --role hero
python tools/agent_sync.py --role t26 --from-file snapshot.json --format json

This helper never runs commands or prints arbitrary text from a snapshot.
Titles, labels and refs are hints for classification only. Open the public
links to review the actual diff before assuming ownership or integration.
"""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
from datetime import datetime, timezone
from http.client import HTTPException
import json
from pathlib import Path
import re
import sys
import urllib.request

URL = "https://smash4-legacy.pages.dev/api/progress"
REPO = "https://github.com/seiiimy/smash4-legacy"
LIMIT = 4_000_000
ROLES = {
    "hero": ("Gameplay, rollback, networking, host devices and release",
             "Reproduce the controlled match and compare corrected frames. Profile restore and replay separately.",
             "Obtain Seimy’s Vulkan surface contract, Peace’s menu model and T26’s restore evidence."),
    "seimy": ("Vulkan renderer, swapchain and pacing",
              "Compare continuous CPU and Vulkan output through pause and results. Isolate the first bad draw.",
              "Hero owns the host window, device hooks, corrections and output confirmation."),
    "peace": ("Menus, outfits, settings and accessibility",
              "Complete player two, publish the preview contract and test settings persistence and host navigation.",
              "Give Hero stable view IDs and T26 the existing stage, friendlies, practice and replay models."),
    "t26": ("Mode adapters, deterministic restore and compatibility",
            "Test stage selection across processes, then friendlies, practice and replay restart.",
            "Build on Peace’s presentation models and request missing host hooks from Hero."),
}
AUTHORS = {"hero88go": "hero", "seiiimy": "seimy", "gurekamdhillon": "peace"}
# Only these fixed strings can appear as topic names in shared output.
TOPICS = {
    "host": ("hero", r"host|window|xinput|wasapi|devices?|controllers?|audio"),
    "rollback": ("hero", r"rollback|rewind|netcode|subframe|direct connect|online"),
    "gameplay": ("hero", r"gameplay|movement|combat|landing|physics"),
    "tracker": ("hero", r"tracker|relay"),
    "graphics": ("seimy", r"vulkan|renderer|shader|gpu|gx2|swapchain|true color|pacing"),
    "menus": ("peace", r"menus?|outfits?|costumes?|portraits?|accessibility|remapping|settings|player options"),
    "modes": ("t26", r"modes?|practice|training|friendlies|replays?|stage[s]?|cross process"),
}
TEMPLATE = ("[ROLE] Deliverable | PR and base/head SHA | owned paths | dependency or overlap | "
            "tests and counts | synthetic vs live | blockers | next action and owner")


class NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, *args, **kwargs):
        return None


def load(path):
    if path:
        source = path.open("rb")
    else:
        client = urllib.request.build_opener(urllib.request.ProxyHandler({}), NoRedirect())
        source = client.open(URL, timeout=15)
    with source:
        data = source.read(LIMIT + 1)
    if len(data) > LIMIT:
        raise ValueError()
    doc = json.loads(data)
    if not isinstance(doc, dict) or not all(isinstance(doc.get(k), list) for k in ("pulls", "commits")):
        raise ValueError()
    return doc


def stamp(value):
    try:
        if type(value) is int:
            dt = datetime.fromtimestamp(value / 1000, timezone.utc)
        elif isinstance(value, str):
            dt = datetime.fromisoformat(value)
        else:
            return None
        if dt.tzinfo:
            return dt.astimezone(timezone.utc).isoformat(timespec="seconds").replace("+00:00", "Z")
    except (OSError, ValueError, OverflowError):
        return None


def rows(data, key):
    values = data.get(key)
    return (x for x in values if isinstance(x, dict)) if isinstance(values, list) else ()


def topics(row):
    labels = row.get("labels")
    hints = [row.get("title"), row.get("ref")]
    if isinstance(labels, list):
        hints.extend(x.get("name") if isinstance(x, dict) else x for x in labels)
    words = re.sub("[^a-z0-9]+", " ", " ".join(x[:300].lower() for x in hints if isinstance(x, str)))
    return [name for name, (_, pattern) in TOPICS.items() if re.search(r"\b(?:" + pattern + r")\b", words)]


def owner(row):
    known = AUTHORS.get(str(row.get("user", "")).lower())
    if known:
        return known
    if str(row.get("title", "")).lower().startswith("[t26]") or str(row.get("ref", "")).lower().startswith("t26/"):
        return "t26 (tentative)"
    return "unconfirmed"


def revision(value):
    return value[:12] if isinstance(value, str) and re.fullmatch("[a-f0-9]{40}", value) else None


def summarize(data, role):
    assignment, action, dependency = ROLES[role]
    path = "docs/agents/" + role.upper() + ".md"
    active, merged, overlaps = [], [], []
    seen = set()
    for p in sorted(rows(data, "pulls"), key=lambda x: stamp(x.get("date")) or "", reverse=True):
        number = p.get("id")
        if p.get("pr") is not True or type(number) is not int or not 0 < number < 2**53 or number in seen:
            continue
        seen.add(number)
        landed = p.get("merged") is True
        if p.get("closed") is True and not landed:
            continue
        name, areas = owner(p), topics(p)
        item = dict(id=number, owner=name, topics=areas, head=revision(p.get("head")),
                    received=stamp(p.get("created")), updated=stamp(p.get("date")),
                    merged=stamp(p.get("mergedAt")) if landed else None,
                    status="merged" if landed else "draft" if p.get("draft") is True else "open",
                    url=f"{REPO}/pull/{number}")
        if landed:
            merged.append(item)
            continue
        active.append(item)
        for area in areas:
            target = TOPICS[area][0]
            if target != name.split()[0] and role in (target, name.split()[0]):
                overlaps.append(f"PR #{number} touches {area}. Coordinate with {target} and {name}.")
    merged.sort(key=lambda x: x["merged"] or "", reverse=True)
    branches = {"main": [], "hero/full-build": []}
    seen.clear()
    for c in sorted(rows(data, "commits"), key=lambda x: stamp(x.get("at")) or "", reverse=True):
        branch, sha = c.get("branch"), c.get("sha")
        if not isinstance(branch, str) or branch not in branches or not revision(sha) or sha in seen:
            continue
        seen.add(sha)
        if len(branches[branch]) < 5:
            branches[branch].append(dict(sha=revision(sha), at=stamp(c.get("at")), topics=topics(c),
                                         author=AUTHORS.get(str(c.get("author")).lower(), "unconfirmed"),
                                         url=f"{REPO}/commit/{sha}"))
    buckets = [r for r in rows(data, "relayActivity") if type(r.get("at")) is int and stamp(r["at"])
               and all(type(r.get(k)) is int and 0 <= r[k] < 2**53 for k in ("commits", "updates"))]
    activity = dict(minutes=len(buckets), commits=sum(x["commits"] for x in buckets),
                    updates=sum(x["updates"] for x in buckets),
                    latest=stamp(max((x["at"] for x in buckets), default=None)))
    return dict(role=role, assignment=assignment, guide=path, next_action=action, dependencies=dependency,
                sources={key: data.get(key) is True for key in ("prOnline", "branchOnline", "feedOnline", "relay")},
                active=active, merged=merged, overlaps=overlaps, commits=branches,
                relayActivity=activity, handoff=TEMPLATE.replace("ROLE", role.upper()))


def markdown(result):
    r = result["relayActivity"]
    lines = [f"# Smash 4 Legacy | {result['role'].upper()}", result["assignment"], result["guide"],
             result["next_action"], result["dependencies"],
             "Public snapshot only. Check the linked diffs before editing. Topic matches are provisional.",
             "Unavailable or unknown at snapshot time: " +
             (", ".join(k for k, v in result["sources"].items() if not v) or "none"),
             f"Relay | {r['commits']} local commits and {r['updates']} updates in {r['minutes']} reported minute buckets. "
             f"Latest {r['latest'] or 'unknown'}.", "## Possible overlap"]
    lines.extend(result["overlaps"] or ["No matches in this snapshot."])
    for key in ("active", "merged"):
        lines.append("## " + key.capitalize() + " PRs")
        for p in result[key]:
            when = ("merged " + (p["merged"] or "unknown")) if key == "merged" else "updated " + (p["updated"] or "unknown")
            lines.append(f"- [#{p['id']}]({p['url']}) {p['owner']} · {p['status']} · "
                         f"{', '.join(p['topics']) or 'review diff'} · {p['head'] or 'unknown head'} · "
                         f"received {p['received'] or 'unknown'} · {when}")
        if not result[key]:
            lines.append("None reported.")
    for branch, commits in result["commits"].items():
        lines.append("## " + branch)
        for c in commits:
            lines.append(f"- [{c['sha']}]({c['url']}) {c['at'] or 'unknown'} · {c['author']} · "
                         f"{', '.join(c['topics']) or 'review diff'}")
        if not commits:
            lines.append("None reported.")
    return "\n".join([*lines, "## PR handoff", result["handoff"]])


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--role", choices=ROLES, required=True)
    parser.add_argument("--from-file", type=Path)
    parser.add_argument("--format", choices=("markdown", "json"), default="markdown")
    args = parser.parse_args(argv)
    try:
        result = summarize(load(args.from_file), args.role)
        result["source"] = "offline" if args.from_file else URL
        print(json.dumps(result, indent=2) if args.format == "json" else
              markdown(result) + "\nSource: " + result["source"])
    except (ValueError, OSError, RecursionError, HTTPException):
        print("Tracker unavailable or invalid. Supply a public progress snapshot with --from-file.", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
