#!/usr/bin/env python3
"""The screen and key tests in C, and the same through the ZX entry."""
from pathlib import Path
import subprocess
import tempfile

MODULE = Path(__file__).resolve().parents[1]
SDK = MODULE.parents[1]

with tempfile.TemporaryDirectory() as folder:
    vterm = MODULE / 'vendor/libvterm'
    for name, extra in (('keys', []), ('screen-diff', []), ('screen-output', []),
                         ('screen', [*sorted((vterm / 'src').glob('*.c'))])):
        subprocess.run(['cc', '-std=c99', '-O2', '-w', f'-I{vterm}/include', f'-I{vterm}/src',
                        MODULE / f'tests/{name}.c', *extra, '-o', f'{folder}/{name}'], check=True)
        subprocess.run([f'{folder}/{name}'], check=True)
    subprocess.run([SDK / 'ziran', 'run', MODULE / 'tests/tui.ts'], check=True)
print('terminal interface: every case passed')
