#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Build the fingerprint probe from explicit local dependencies; never install it."""
import argparse
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--sdk', required=True, type=Path, help='MacKernelSDK root')
    parser.add_argument('--ld', required=True, type=Path, help='ld64 supporting -kext')
    parser.add_argument('--out', required=True, type=Path, help='Build output directory')
    args = parser.parse_args()
    sdk, linker, out = args.sdk.resolve(), args.ld.resolve(), args.out.resolve()
    for path in (sdk / 'Headers/IOKit', sdk / 'Library/universal/libkmod.a', linker):
        if not path.exists():
            parser.error('Missing dependency: ' + str(path))
    for name in ('clang-19', 'clang++-19', 'llvm-nm-19'):
        if not shutil.which(name):
            parser.error('Required tool is not on PATH: ' + name)
    if out == ROOT or out.is_relative_to(ROOT / 'Source'):
        parser.error('Choose an output directory outside Source and the repository root.')
    return subprocess.run([sys.executable, '-B', str(ROOT / 'Source/build.py'),
                           '--sdk', str(sdk), '--ld', str(linker), '--out', str(out)]).returncode


if __name__ == '__main__':
    raise SystemExit(main())
