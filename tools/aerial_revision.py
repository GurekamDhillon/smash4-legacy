"""Audit linked aerial scripts between extracted USA base v16 and update v304.

python -B tools/aerial_revision.py --game BASE --update UPDATE --reference ZSS_FINISH
Optionally add --report private/air-revisions.json for per-action findings.
Add --image IMAGE to verify physical instruction widths against the linked
original and update labels and bind secondary aerial clips in both revisions.
Unresolved paths retain their physical flag
operands and differences from the current clip length and signed field.
These observations cannot establish execution, elapsed frames or gameplay.
An absent clear in both versions is still a review, never a pass.
"""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
from collections import Counter
import json
from pathlib import Path
import struct
import zlib

import base_readiness as ready
import hero_moves as moves
from dump import Dump, index, key
from hero_moves import need


class Original(Dump):
    """Read through v16's own embedded index, never the overlaid resource."""
    def __init__(self, root):
        need(ready._embedded_resource(root), "missing embedded resource")
        self.base = self.patch = root / "content"
        self.region, self.layers = "", []
        data = (self.base / "ls").read_bytes()
        self.base_files = {k: (at, size, part) for k, at, size, part in struct.iter_unpack("<IIIHxx", data[8:])}
        need(len(self.base_files)*16 + 8 == len(data), "ambiguous archive directory")
        at, size, part = self.base_files[key("resource")]
        need(128 < size <= 8 << 20 and part in (0, 1), "invalid embedded index")
        with (self.base / f"dt0{part}").open("rb") as stream:
            stream.seek(at)
            raw = stream.read(size)
        need(len(raw) == size and struct.unpack_from("<I", raw, 28)[0] <= 32 << 20, "bad index length")
        self.files = index(raw)

    def package(self, path):
        archive, start, end = super().package(path)
        need(archive in (self.base/"dt00", self.base/"dt01") and start is not None
             and end <= archive.stat().st_size, "base package not in native archives")
        return archive, start, end


def clip_links(actor, frames, ids, params, scripts, sizes):
    """Bind phases by their own motion IDs. Never splice their clocks or scripts."""
    from aerial_layout import walk
    prefix = ("fit" + actor + "bodymainc05").encode("ascii")
    primary = {kind + "air" + side for kind in ("attack", "landing") for side in moves.SIDES}
    # A missing phase must not silently reduce coverage. These names are
    # motion identities, not claims about which paths the engine selects.
    secondary = {
        "rockman": ("attackairnstart", "attackairnend"),
        "bayonetta": ("attackairf2", "attackairf3", "landingairf2", "landingairf3",
                      "attackairnhold", "attackairhihold"),
    }.get(actor, ())
    labels = {name[len(prefix):-4].decode("ascii") for name in frames
              if name.startswith((prefix + b"attackair", prefix + b"landingair"))
              and name.endswith(b".omo")}
    need(labels == primary.union(secondary), "missing or unclassified aerial motion")
    result = {side: {} for side in moves.SIDES}
    seen = set()
    for label in sorted(labels):
        clip = frames[prefix + label.encode("ascii") + b".omo"]
        need(len(clip) == 1 and type(clip[0]) is int and clip[0] > 0, "invalid or ambiguous aerial clip")
        key = zlib.crc32(label.encode("ascii"))
        need(ids.count(key) == 1 and key not in seen, "missing or ambiguous aerial identity")
        seen.add(key)
        index = ids.index(key)
        field, = struct.unpack_from("b", params, 18 + 12*index)
        script = scripts.get(key)
        if script is not None:
            walk(script, sizes)
        parent, = [p for p in primary if label.startswith(p)]
        result[parent.split("air")[1]][label] = dict(
            motion_index=index, clip_frames=clip[0], field_2=field,
            game_script=script is not None, secondary=label in secondary)
    return result


def actions(view, actor, *, sizes=None, clips=None):
    body = f"fighter/{actor}/script/animcmd/body/"

    def read(path):
        _, stored, full, _ = view.files[path]
        need(0 < stored <= 8 << 20 and 0 < full <= 8 << 20, "bad aerial resource size")
        return view.read(path)

    motion = read(body+"motion.mtable")
    params = read(f"param/fighter/fighter_param_vl_{actor}.bin")
    need(moves.roster.aligned_params(params, motion), "misaligned signed fields")
    ids = [k for k, in struct.iter_unpack(">I", motion)]
    scripts = moves.scripts(read(body+"game.bin"))
    if clips is not None:
        path = f"fighter/{actor}/motion/body/main.pac"
        _, stored, full, _ = view.files[path]
        need(0 < stored <= 24 << 20 and 0 < full <= 24 << 20, "bad motion pack size")
        frames = {}
        moves.animation_names(view.read(path), frame_counts=frames)
        clips.update(clip_links(actor, frames, ids, params, scripts, sizes))
    result = {}
    for side in moves.SIDES:
        attack, landing = [zlib.crc32((name+"air"+side).encode("ascii")) for name in ("attack", "landing")]
        need(ids.count(attack) == ids.count(landing) == 1 and attack in scripts, "unlinked motion")
        offset = 14+12*ids.index(attack)
        fields = struct.unpack("6b", params[offset:offset+12:2])
        script, land = scripts[attack], scripts.get(landing)
        trace, durations = {}, []
        loops = []
        events = moves.flag13_path(script, diagnostic=trace, durations=durations, loops=loops)
        checks = dict(signature=moves.signature(script), field_2=fields[2], commands=events,
                      landing=moves.signature(land) if land is not None else "absent")
        if trace:
            checks["incomplete"] = trace
        if sizes is not None and events is None:
            from aerial_layout import call_evidence
            calls = call_evidence(script, scripts, sizes)
            if calls:
                checks["local_call_model"] = calls
        if loops:
            checks["counted_loops"] = loops
        if durations:
            checks["frame_durations"] = durations
        result[side] = (script, land, fields, checks)
    return result


def compare(original, current):
    script, land, fields, check = current
    row = dict(update=check, review=check["signature"] != "paired" or fields[2] <= 0)
    if original is not None:
        old, landing, params, before = original
        row.update(base=before, same_attack=script == old, same_landing=land == landing,
                   same_fields=fields == params, same_diagnostic=before == check)
    return row


def command_coverage(rows):
    """Count only decoded flag commands. Raw word pairs can be operands.
    A complete body without a clear says nothing about runtime state exits.
    """
    sets = []
    unsupported = {}
    pairs = incomplete = 0
    for row in rows:
        report = row["update"]
        events = report["commands"]
        if events is None:
            incomplete += 1
            opcode = report.get("incomplete", {}).get("unsupported_opcode")
            if opcode:
                unsupported[opcode] = unsupported.get(opcode, 0) + 1
            continue
        last = next((n for n in reversed(range(len(events))) if events[n]["command"] == "set"), None)
        if last is None:
            continue
        if any(e["command"] == "clear" for e in events[last+1:]):
            pairs += 1
        else:
            sets.append(dict(actor=row["actor"], side=row["side"], timer=events[last]["timer"]))
    return dict(complete_pairs=pairs, complete_set_without_later_clear=sets,
                incomplete=incomplete, unsupported_opcodes=unsupported)


def audit(base, update, ref, image=None):
    for folder, kind, version in ((base, "base", 16), (update, "update", 304)):
        need(ready._title(folder) == (ready.TITLE_IDS[kind], version), "wrong title or version")
    need(ready._matching_update(update/"code/cross_f.rpx"), "wrong update program")
    original, current = Original(base), Dump(base, update)
    ab = moves.bindings
    body = ab.BODY+"/game.bin"
    reference = ab.read(ref/"references/source-contracts-update"/body)
    need(current.read(body.removeprefix("data/")) == reference, "different reference revision")
    commands = moves.scripts(reference)
    labels = ab.load_reports(ref/"reports")[ab.COMMANDS]
    moves.verify_reverse_reference(commands, labels)
    moves.verify_duration_reference(commands, labels)
    moves.verify_delete_reference(commands, labels)
    moves.verify_damage_reference(current, ref, labels)
    moves.aerial_body.verify(commands, labels, body, moves.LINEAR)
    moves.verify_loop_reference(commands, labels)
    for side in ("n", "f", "b", "hi"):
        crc = zlib.crc32(("attackair"+side).encode("ascii"))
        row, = (r for r in labels if r["file"] == body and r["hash"] == crc)
        moves.verify_flag_reference(commands[crc], row["commands"])

    layout = None
    if image is not None:
        from aerial_layout import Layout, verify_calls
        from aerial_markers import MarkerAudit
        layout = Layout(image, ref, original, current, labels)
        verify_calls(commands, labels, layout.sizes)
        from aerial_branches import choice_model, flag_paths, verify_branches
        verify_branches(current, labels, layout.sizes)
        markers = MarkerAudit(current, layout.sizes)
    rows = []
    for actor in moves.roster.outfits.NAMES:
        path = f"fighter/{actor}/script/animcmd/body/game.bin"
        need(current.package(path)[0].is_relative_to(current.patch), "not an independent update script")
        dlc = actor in moves.roster.DLC
        need((path not in original.files) == dlc, "unexpected base roster")
        sizes = layout.sizes if layout else None
        before, after = ({}, {}) if layout else (None, None)
        old = None if dlc else actions(original, actor, sizes=sizes, clips=before)
        new = actions(current, actor, sizes=sizes, clips=after)
        for side in moves.SIDES:
            previous = None if dlc else old[side]
            row = compare(previous, new[side])
            if layout:
                nodes = layout.add(actor, previous, new[side])
                if nodes is not None:
                    row["six_word_comparison"] = nodes
                row["motion_clips"] = dict(update=after[side])
                if not dlc:
                    row["motion_clips"]["base"] = before[side]
                if row["update"]["commands"] is None:
                    row["marker_evidence"] = markers.add(actor, side, previous, new[side])
                    if actor == "reflet":
                        branch = flag_paths(new[side][0], sizes)
                        if branch:
                            row["conditional_paths"] = branch
                    if actor == "murabito" and side in ("hi", "lw"):
                        model = choice_model(new[side][0], sizes)
                        if model:
                            row["choice_model"] = dict(update=model, base=choice_model(previous[0], sizes))
            rows.append(dict(actor=actor, side=side, **row))
    shared = [r for r in rows if "base" in r]
    need(len(rows) == 290 and len(shared) == 255, "incomplete aerial coverage")
    review = [r for r in shared if r["review"]]
    summary = dict(shared=len(shared), update_only=len(rows)-len(shared),
                   changed_scripts=sum(not r["same_attack"] for r in shared),
                   reviews=sum(r["review"] for r in rows), shared_reviews=len(review),
                   unchanged_review_diagnostics=sum(r["same_diagnostic"] for r in review),
                   review_scripts_changed=sum(not r["same_attack"] for r in review),
                   review_fields_unchanged=sum(r["same_fields"] for r in review),
                   review_landing_unchanged=sum(r["same_landing"] for r in review),
                   command_coverage=command_coverage(rows), gameplay_accepted=False)
    if layout:
        for revision in ("base", "update"):
            links = [v for r in rows for v in r["motion_clips"].get(revision, {}).values()]
            extra = [v for v in links if v["secondary"]]
            layout.report[revision+"_clips"] = dict(
                canonical=len(links)-len(extra), secondary=len(extra),
                secondary_with_script=sum(v["game_script"] for v in extra),
                secondary_zero_fields=sum(v["field_2"] == 0 for v in extra),
                runtime_verified=False)
        need(markers.counts["bodies"] == layout.counts["incomplete_bodies"]
             == summary["command_coverage"]["incomplete"], "scope drift")
        layout.report["marker_evidence"] = markers.report
        nodes = [r["six_word_comparison"] for r in rows if "six_word_comparison" in r]
        layout.report["six_word_comparison"] = dict(
            bodies=len(nodes), alignment=Counter(n["alignment"] for n in nodes),
            update=sum((n["update"] for n in nodes), Counter()),
            aligned_xyz_changes=sum((n["xyz_changes"] for n in nodes if "xyz_changes" in n), Counter()),
            new_xyz_mismatches=sum((n["new_xyz_mismatches"] for n in nodes if "xyz_changes" in n), Counter()),
            runtime_verified=False)
        callers = [r for r in rows if "local_call_model" in r["update"]]
        models = [r["update"]["local_call_model"] for r in callers]
        sites = [s for m in models for s in m["sites"]]
        layout.report["local_calls"] = dict(
            bodies=len(callers), sites=len(sites), local_keys=sum(s["local"] for s in sites),
            supported_sites=sum("leaf" in s for s in sites),
            hypothetical_traces=sum(m["hypothetical_commands"] is not None for m in models),
            same_base_model=sum(r.get("base", {}).get("local_call_model") == r["update"]["local_call_model"]
                                for r in callers), runtime_verified=False)
        branched = [r["conditional_paths"] for r in rows if "conditional_paths" in r]
        layout.report["conditional_paths"] = dict(
            bodies=len(branched), paths=sum(b["paths"] for b in branched),
            common_flags=sum(bool(b["common_commands"]) for b in branched), runtime_verified=False)
        choices = [r["choice_model"] for r in rows if "choice_model" in r]
        layout.report["choice_model"] = dict(
            bodies=len(choices), same_base_model=sum(c["update"] == c["base"] for c in choices),
            candidate_paths=sum(c["update"]["candidate_paths"] for c in choices),
            unlinked_deletes=sum(len(c["update"]["unlinked_deletes"]) for c in choices),
            selector_verified=False, runtime_verified=False)
        summary["physical_layout"] = layout.report
    return dict(summary=summary, actions=rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("game", "update", "reference"):
        parser.add_argument("--"+name, required=True, type=Path)
    parser.add_argument("--report", type=Path)
    parser.add_argument("--image", type=Path, help="Verify physical widths from the generated US v304 image")
    args = parser.parse_args()
    try:
        result = audit(args.game, args.update, args.reference, args.image)
        if args.report:
            private = moves.roster.ROOT/"private"
            need(private.resolve() == private and args.report.resolve().parent == private
                 and args.report.suffix == ".json" and ":" not in args.report.name, "private output required")
            with args.report.open("x", encoding="utf8") as output:
                json.dump(result, output, allow_nan=False, sort_keys=True)
    except (ValueError, OSError, KeyError, IndexError, TypeError, AttributeError, struct.error, zlib.error):
        raise SystemExit("Aerial revision audit incomplete. Check local inputs and report path.") from None
    print(json.dumps(result["summary"], sort_keys=True))


if __name__ == "__main__":
    main()
