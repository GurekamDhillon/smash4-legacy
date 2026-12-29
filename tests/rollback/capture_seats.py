"""Run the three independent seat diagnostics once. Resume at the next missing seat.

Use the private directory containing repeat1/title.txt and both replay/straight-*.txt
baselines for this exact build. Inputs are scripted. No window, audio device,
tracker write or automatic gameplay approval.
"""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
import ctypes
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

import review_seats as review
from review_seats import need


def digest(path):
    with path.open('rb') as stream:
        h = hashlib.sha256()
        for block in iter(lambda: stream.read(1024 * 1024), b''):
            h.update(block)
        return h.hexdigest()


def command(binary, image, game):
    return [binary, '--image', image, '--game', game, '--profile', 'vanilla',
            '--script', 'input.txt', '--frames', '3007', '--from', '2998',
            '--log', 'trace.txt', '--draw', 'cpu', '--sample-only',
            '--pictures', '3006', '--check-restore', '3007']


def launch(args, folder, timeout):
    flags = 0
    if os.name == 'nt':
        flags = subprocess.CREATE_NO_WINDOW | subprocess.IDLE_PRIORITY_CLASS
    with (folder/'stderr.log').open('xb') as err:
        subprocess.run(args, cwd=folder, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                       stderr=err, creationflags=flags, check=True, timeout=timeout)


def run(home, binary, image, game, timeout):
    home, binary, image, game = (p.resolve(strict=True) for p in (home, binary, image, game))
    need(home.is_dir() and game.is_dir() and binary.is_file() and image.is_file(), 'invalid paths')
    need(timeout > 0, 'timeout must be positive')
    recording = review.verify.preview_records(review.ROOT/'tools/native-preview/GamePad-Pro.txt')
    need(recording, 'unrecognized recording')
    ref = review.baseline(home, recording)
    identity = dict(binary=digest(binary), image=digest(image), baseline=digest(home/'repeat1/title.txt'))
    # Reject stale or incomplete evidence before paying for any boot. Never overwrite
    # someone else's captures or use an old review to bypass the trace checks.
    missing = []
    for name in review.SEATS:
        folder = home/('stick-'+name)
        if not folder.exists():
            missing.append(name)
            continue
        need(not folder.is_symlink() and folder.resolve().parent == home, 'unexpected seat path')
        review.seat(home, name, recording, ref)
        need(json.loads((folder/'review.json').read_text())['identity'] == identity,
             'existing seat uses different inputs or binaries')
    for name in missing:
        # Keep any failed attempt separate. Only a fully checked folder receives
        # the canonical name. The next invocation resumes without a background task.
        staging = Path(tempfile.mkdtemp(prefix='attempt-'+name+'-', dir=home))
        folder = staging/('stick-'+name)
        folder.mkdir()
        print(f'Running {name} in {staging.name}', file=sys.stderr, flush=True)
        rows = review.inputs(recording, name)
        (folder/'input.txt').write_text('\n'.join(rows)+'\n', encoding='ascii')
        launch(command(binary, image, game), folder, timeout)
        trace = (folder/'trace.txt').read_text(encoding='ascii').splitlines()
        review.trace(trace, ref, review.script_id(rows))
        need(digest(binary) == identity['binary'] and digest(image) == identity['image']
             and digest(home/'repeat1/title.txt') == identity['baseline'], 'inputs changed during capture')
        receipt = dict(seat=name, frame=3006, restores=1, differences=0, accepted=False, identity=identity)
        (folder/'review.json').write_text(json.dumps(receipt), encoding='ascii')
        review.seat(staging, name, recording, ref)
        folder.rename(home/folder.name)
        staging.rmdir()
    return review.review(home, recording)


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('home', type=Path)
    for key in ('binary', 'image', 'game'):
        p.add_argument('--'+key, type=Path, required=True)
    p.add_argument('--timeout', type=int, default=900)
    if os.name == 'nt':
        ctypes.windll.kernel32.SetErrorMode(0x8003)
    try:
        print(json.dumps(run(**vars(p.parse_args())), indent=2))
    except (OSError, ValueError, KeyError, TypeError, review.verify.Failed, subprocess.SubprocessError) as e:
        sys.exit(f'Incomplete seat capture: {e}')
