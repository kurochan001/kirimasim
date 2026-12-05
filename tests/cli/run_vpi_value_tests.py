#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Run the matrix of tools/gen_vpi_value_matrix.py (P5.6 slice 2): delay
modes, scheduled events, time and strength values and net bits."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import importlib.util
from pathlib import Path
import sys
import tempfile

from run_vpi_tests import ROOT, build_plugin
import bounded_run

spec = importlib.util.spec_from_file_location('matrix', ROOT / 'tools/gen_vpi_value_matrix.py')
matrix = importlib.util.module_from_spec(spec)
spec.loader.exec_module(matrix)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', type=Path, required=True)
    parser.add_argument('--cc', default='cc')
    parser.add_argument('--case', action='append')
    parser.add_argument('--jobs', type=int, default=4)
    args = parser.parse_args()
    exe = str(args.kirimasim.resolve())
    with tempfile.TemporaryDirectory(prefix='vpi values ') as tmp:
        root = Path(tmp)
        plugin = root / 'values.vpi'
        build_plugin(args.cc, ROOT / 'tests/probes/vpi/values.c', plugin)
        rows = [c for c in matrix.cases() if not args.case or c[0] in args.case]

        def run(row):
            name, source, expected = row
            path = root / (name + '.sv')
            path.write_text(source)
            ran = bounded_run.run([exe, '--top=top', '--vpi=' + str(plugin), path.name], cwd=root,
                                  timeout=60)
            errors = [s for s in ran.stderr.splitlines() if not s.startswith('kirimasim: info:')]
            if ran.returncode == 0 and ran.stdout.splitlines() == expected and not errors:
                return None
            return f'{name}: exit {ran.returncode}\nexpected {expected}\nactual   {ran.stdout.splitlines()}\n{errors}'

        with ThreadPoolExecutor(args.jobs) as pool:
            failures = [f for f in pool.map(run, rows) if f]
    for failure in failures:
        print(failure, flush=True)
    print(f'VPI values: {len(rows) - len(failures)}/{len(rows)} passed')
    return 1 if failures or not rows else 0


if __name__ == '__main__':
    sys.exit(main())
