"""Opening movie timing and skip controls. No decoding, rendering, game or device."""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
from bisect import bisect_left
from dataclasses import dataclass
import json
from pathlib import Path
import struct
import sys
import tempfile

TESTS = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(TESTS / "session"), str(TESTS / "rollback")]
from attack_control import inputs


def need(value, why):
    if not value:
        raise ValueError(why)


def boxes(source, end):
    """Only the simple 32-bit boxes used in the US file."""
    while source.tell() < end:
        at = source.tell()
        need(end - at >= 8, "short box")
        n, kind = struct.unpack(">I4s", source.read(8))
        need(8 <= n <= end-at, "invalid box size")
        yield kind, n-8
        source.seek(at+n)


def children(data):
    from io import BytesIO
    f = BytesIO(data)
    return [(kind, f.read(n)) for kind, n in boxes(f, len(data))]


def get(data, key):
    hits = [blob for k, blob in children(data) if k == key]
    need(len(hits) == 1, "missing or duplicate timing box")
    return hits[0]


def words(data, offset, n):
    need(len(data) >= offset+n*4, "short timing field")
    return struct.unpack_from(f">{n}I", data, offset)


def table(data, width):
    version, count = words(data, 0, 2)
    need(version == 0 and 0 < count <= 65536 and len(data) == 8+4*count*width, "invalid table")
    return list(struct.iter_unpack(">" + "I"*width, data[8:]))


def inspect(path, *, check_video=None):
    with path.open("rb") as f:
        metadata = None
        for key, size in boxes(f, path.stat().st_size):
            if key == b"moov":
                need(metadata is None and size <= 2**20, "unexpected movie metadata")
                metadata = f.read(size)
    need(metadata, "no timing metadata")
    mv = get(metadata, b"mvhd")
    scale, duration = words(mv, 12, 2)
    need(mv[0] == 0 and 0 < scale and 0 < duration <= 180*scale, "movie timing")
    tracks, edit = {}, None
    for kind, data in children(metadata):
        if kind != b"trak":
            continue
        media = get(data, b"mdia")
        role = get(media, b"hdlr")[8:12]
        need(role in (b"vide", b"soun") and role not in tracks, "unexpected track")
        header = get(media, b"mdhd")
        rate, span = words(header, 12, 2)
        need(header[0] == 0 and rate > 0, "track rate")
        edits = table(get(get(data, b"edts"), b"elst"), 3)
        need(len(edits) == 1, "unsupported edit count")
        length, start, speed = edits[0]
        need(0 < length <= duration and speed == 65536 and edit in (None, length), "edit mismatch")
        edit = length
        stbl = get(get(media, b"minf"), b"stbl")
        times = table(get(stbl, b"stts"), 2)
        need(len(times) == 1, "variable sample cadence")
        count, delta = times[0]
        need(0 < count <= 65536 and delta > 0 and span == count*delta and
             (count-1)*delta*scale < edit*rate <= count*delta*scale, "duration mismatch")
        sizes = get(stbl, b"stsz")
        need(words(sizes, 0, 3) == (0, 0, count) and len(sizes) == 12+count*4, "sample count mismatch")
        sizes = words(sizes, 12, count)
        need(min(sizes) > 0, "empty sample")
        if role == b"vide":
            offsets = table(get(stbl, b"ctts"), 2)
            need(sum(n for n, _ in offsets) == count and all(n for n, _ in offsets), "offset count")
            shifted = [offset for n, offset in offsets for _ in range(n)]
            pts = [i*delta+offset-start for i, offset in enumerate(shifted)]
            need(sorted(pts) == [i*delta for i in range(count)], "invalid presentation order")
            sync = [s-1 for s, in table(get(stbl, b"stss"), 1)] + [count]
            need(sync[0] == 0 and all(a < b for a, b in zip(sync, sync[1:])), "sync table")
            if check_video is not None:
                check_video(rate, tuple(pts), sizes, tuple(sync))
            groups = list(zip(sync, sync[1:]))
            facts = dict(decode_order_reversals=sum(a > b for a, b in zip(pts, pts[1:])),
                         max_sync_samples=max(b-a for a, b in groups),
                         max_sync_bytes=max(sum(sizes[a:b]) for a, b in groups),
                         reordered_indices=sum(i*delta != t for i,t in enumerate(pts)))
        else:
            need(start == 0 and all(k != b"ctts" for k, _ in children(stbl)), "audio presentation offset")
        tracks[role] = (count, delta, rate)
    need(len(tracks) == 2, "expected audio and video")
    return tracks[b"vide"], tracks[b"soun"], edit, scale, facts


@dataclass(frozen=True)
class State:
    tick: int = 0
    video: int = 0
    audio: int = 0
    menu: bool = False
    held: bool = False
    confirms: int = 0


def step(s, pressed, video, audio, length, scale):
    edge = pressed and not s.held
    menu = s.menu or edge or s.tick*scale >= length*60
    def advance(current, track):
        count, delta, rate = track
        while not menu and current < count and current*delta*60 < (s.tick+1)*rate:
            current += 1
        return current
    return State(s.tick+1, advance(s.video, video), advance(s.audio, audio), menu, pressed,
                 s.confirms + int(s.menu and edge))


def exercise(movie, skip_at):
    video, audio, length, scale, facts = movie
    end = (length*60 + scale-1)//scale
    need(8 <= skip_at < end-8, "skip outside film")
    out = {}
    with tempfile.TemporaryDirectory() as temp:
        for mode, transition in (("play", end), ("skip", skip_at)):
            rows = ["s4 input script 1", "0 1 gamepad none 0 0 0 0 0 0", "0 2 pro none 0 0 0 0 0 0"]
            def plus(at):
                rows.extend([f"{at} 1 gamepad plus 0 0 0 0 0 0", f"{at+8} 1 gamepad none 0 0 0 0 0 0"])
            if mode == "skip":
                plus(skip_at)
            plus(transition+12)
            source = Path(temp) / (mode + ".txt")
            source.write_text("\n".join(rows)+"\n", encoding="ascii")
            script_id, (pad, _) = inputs(source, transition+22)
            states, buttons = [State()], []
            down = False
            for tick in range(transition+22):
                if tick in pad:
                    down = "plus" in pad[tick][1]
                buttons.append(down)
                s = step(states[-1], down, video, audio, length, scale)
                # Independent count of sample onsets before the tick boundary.
                def expected(track):
                    count, delta, rate = track
                    at = min(tick+1, transition)
                    return min(count, (at*rate + 60*delta-1)//(60*delta))
                need(s.video == expected(video) and s.audio == expected(audio), "media clock drift")
                need(s.menu == (tick >= transition) and s.confirms == int(tick >= transition+12),
                     "skip leaked into confirmation")
                states.append(s)
            for start in (transition-7, transition-3, transition, transition+6, transition+10):
                restored = states[start]
                for k in range(start, start+7):
                    restored = step(restored, buttons[k], video, audio, length, scale)
                    need(restored == states[k+1], "divergent timeline after restore")
            out[mode] = dict(menu_tick=transition, video_samples=s.video, audio_packets=s.audio,
                             script=script_id, replay_ticks=35, confirm_edges=s.confirms)
    return dict(scope="Timing tables and simulated menu only", decoded=False, title_started=False,
                gameplay_accepted=False, edited_seconds=length/scale, **facts, **out)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("movie", type=Path)
    parser.add_argument("--skip-at", type=int, default=370)
    args = parser.parse_args()
    print(json.dumps(exercise(inspect(args.movie), args.skip_at), indent=2))
