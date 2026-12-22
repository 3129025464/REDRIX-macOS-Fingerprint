#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Compile and run simulated fingerprint protocol tests without device access."""
import argparse
import json
import os
import shutil
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def run(work, compiler):
    commands = [[compiler, '-std=c11', '-O2',
                 str(ROOT / 'Source/tests/protocol.c'),
                 str(ROOT / 'Source/rx_fp_protocol.c'), '-o', str(work / 'protocol-test')],
                [str(work / 'protocol-test')]]
    records = []
    for command in commands:
        result = subprocess.run(command, capture_output=True, text=True)
        print(result.stdout, end='')
        print(result.stderr, end='')
        records.append({'command': command, 'exit_code': result.returncode,
                        'stdout': result.stdout, 'stderr': result.stderr})
        if result.returncode:
            break
    passed = len(records) == 2 and all(r['exit_code'] == 0 for r in records)
    (work / 'results.json').write_text(json.dumps({'passed': passed, 'scope': 'simulated host protocol',
                                                 'commands': records}, indent=2) + '\n', encoding='utf-8')
    return 0 if passed else 1


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cc', default=os.environ.get('CC', 'cc'), help='C compiler executable')
    parser.add_argument('--out', type=Path, help='Optional parent for a new retained test directory')
    args = parser.parse_args()
    compiler = shutil.which(args.cc)
    if not compiler:
        parser.error('C compiler not found: ' + args.cc)
    if args.out:
        args.out.mkdir(parents=True, exist_ok=True)
        work = Path(tempfile.mkdtemp(prefix='fingerprint-host-', dir=args.out.resolve()))
        print('Test output:', work)
        return run(work, compiler)
    with tempfile.TemporaryDirectory(prefix='fingerprint-host-') as tmp:
        return run(Path(tmp), compiler)


if __name__ == '__main__':
    raise SystemExit(main())
