# SPDX-License-Identifier: GPL-3.0-or-later
"""Audit CMake/Ninja Clang commands and local Dolphin estimate coefficients.

python tests/oracle/strict_floats.py --build BUILD --reference FloatUtils.cpp
Only read build metadata. Neither compiles nor runs a target. Output excludes
paths, compiler command lines, estimate tables and unpublished identifiers.
"""
import argparse
import json
from pathlib import Path
import re
import subprocess
import sys


def numbers(text, name, count):
    rows = re.findall(r'\b' + name + r'(?:\[\])?\s*=\s*\{(.*?)\};', text, re.S)
    if len(rows) != 1:
        raise ValueError
    fields = re.sub(r'[{}\s]', '', rows[0]).rstrip(',').split(',')
    if len(fields) != count or not all(re.fullmatch(r'-?(?:0x[0-9a-fA-F]+|[0-9]+)', f) for f in fields):
        raise ValueError
    return [int(f, 0) for f in fields]


def coefficients(runtime, reference):
    counts = {}
    for op in ('fres', 'frsqrte'):
        name = op + '_expected'
        pairs = numbers(reference, name, 64)
        base = numbers(runtime, name + '_base', 32)
        dec = numbers(runtime, name + '_dec', 32)
        # Dolphin indexes by the exponent low bit and adds its signed
        # frsqrte slope. The runtime inverts that bit and subtracts.
        parity, sign = (16, -1) if op == 'frsqrte' else (0, 1)
        counts[op] = sum(base[i ^ parity] == pairs[2*i] and
                         dec[i ^ parity] == sign * pairs[2*i+1] for i in range(32))
    return counts


def flags(command):
    # Fail closed on other -f options, target/LLVM overrides, response
    # files or Windows FP switches. Intended for this Clang Ninja project.
    raw = [s.strip('"') for s in command.split()]
    words = [s.lower() for s in raw]
    if ' -c ' not in command or not re.search(r'clang|clang_~', words[0]):
        return 'unknown'
    for i, w in enumerate(words):
        if raw[i] in ('-MD', '-MT', '-MF'):
            continue
        if w == '-xclang' and words[i+1:i+2] == ['--dependent-lib=msvcrt']:
            continue
        if w in ('-ffp-contract=off', '-fno-strict-aliasing', '-fno-fast-math'):
            continue
        if w.startswith(('-march=', '-mtune=')):
            continue
        if w.startswith(('-f', '-m', '-ofast', '-xclang', '/fp:', '/clang:', '@', '-xarch',
                         '-d__fast_math__', '-d__finite_math_only__')):
            return 'unknown'
    return 'off' if '-ffp-contract=off' in words else 'missing'


def audit(rows, build):
    logged = {line.split('\t')[3].replace('\\', '/') for line in
              (build / '.ninja_log').read_text(encoding='utf-8').splitlines()
              if len(line.split('\t')) >= 5}
    groups = {name: dict(total=0, off=0, missing=0, unknown=0, built=0)
              for name in ('generated', 'engine', 'drivers', 'content', 'runtime-other', 'other')}
    for item in rows:
        src = item['file'].replace('\\', '/').lower()
        out = item['output'].replace('\\', '/')
        if not out.lower().endswith(('.obj', '.o')) or not src.endswith(('.c', '.cc', '.cpp', '.cxx')):
            continue
        if 'game_code.dir/' in out:
            group = 'generated'
        elif 'engine.dir/' in out:
            group = 'engine'
        elif '/runtime/' not in '/' + src:
            group = 'other'
        elif '/driver/' in src:
            group = 'drivers'
        elif src.endswith('/files/content.cpp'):
            group = 'content'
        else:
            group = 'runtime-other'
        counts = groups[group]
        counts['total'] += 1
        counts[flags(item['command'])] += 1
        counts['built'] += int(out in logged and (build / out).is_file())
    return groups


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build', type=Path, required=True)
    parser.add_argument('--reference', type=Path, required=True)
    parser.add_argument('--runtime', type=Path, default=Path(__file__).resolve().parents[2] / 'runtime')
    parser.add_argument('--manifest', choices=('build.ninja', 'card.ninja'), default='build.ninja')
    args = parser.parse_args()
    rows = json.loads(subprocess.check_output(['ninja', '-f', args.manifest, '-t', 'compdb', '-x'],
                                             cwd=args.build, stderr=subprocess.DEVNULL))
    groups = audit(rows, args.build)
    tables = coefficients((args.runtime / 'ppc/ppc_estimates.inc').read_text(encoding='utf-8'),
                          args.reference.read_text(encoding='utf-8'))
    ok = (all(n == 32 for n in tables.values()) and
          all(groups[g]['total'] for g in ('generated', 'engine', 'drivers', 'content')) and
          all(c['total'] == c['off'] == c['built'] for g, c in groups.items() if g != 'other'))
    print(json.dumps(dict(groups=groups, matching_pairs=tables, passed=ok)))
    return 0 if ok else 1


if __name__ == '__main__':
    try:
        sys.exit(main())
    except (OSError, ValueError, KeyError, IndexError, subprocess.SubprocessError):
        sys.exit('Audit incomplete. Check the Ninja manifest, build log and table inputs.')
