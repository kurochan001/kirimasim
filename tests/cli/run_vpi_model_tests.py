#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Run the matrix of tools/gen_vpi_model_matrix.py: the object model of VPI
in the VM, with generated code and from a saved design."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import difflib
import importlib.util
from pathlib import Path
import sys
import tempfile

from run_vpi_tests import ROOT, build_plugin
import bounded_run

spec = importlib.util.spec_from_file_location('matrix', ROOT / 'tools/gen_vpi_model_matrix.py')
matrix = importlib.util.module_from_spec(spec)
spec.loader.exec_module(matrix)
WAYS = ('vm', 'native', 'saved')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', type=Path, required=True)
    parser.add_argument('--cc', default='cc')
    parser.add_argument('--case', action='append')
    parser.add_argument('--way', action='append', choices=WAYS)
    parser.add_argument('--jobs', type=int, default=4)
    args = parser.parse_args()
    exe = str(args.kirimasim.resolve())
    with tempfile.TemporaryDirectory(prefix='vpi model ') as tmp:
        root = Path(tmp)
        plugin = root / 'model.vpi'
        build_plugin(args.cc, ROOT / 'tests/probes/vpi/object_model.c', plugin)
        rows = [(*c, way) for c in matrix.cases() if not args.case or c[0] in args.case
                for way in args.way or WAYS]

        def run(row):
            name, source, expected, way = row
            folder = root / (name + '_' + way)
            folder.mkdir()
            (folder / 'design.sv').write_text(source)

            def start(*options):
                return bounded_run.run([exe, '--vpi=' + str(plugin), *options], cwd=folder,
                                       timeout=60)

            if way == 'saved':
                saved = start('--top=top', '--dump-sir=1', 'design.sv')
                (folder / 'design.sir').write_text(saved.stdout)
                ran = start('--load-sir=design.sir')
            else:
                ran = start('--top=top', '--tier=' + way, 'design.sv')
            errors = [s for s in ran.stderr.splitlines() if not s.startswith('kirimasim: info:')]
            actual = ran.stdout.splitlines()
            if ran.returncode == 0 and actual == expected and not errors:
                return None
            difference = difflib.unified_diff(expected, actual, 'expected', 'actual', n=0,
                                              lineterm='')
            return '\n'.join([f'{name} {way}: exit {ran.returncode}', *difference, *errors])

        with ThreadPoolExecutor(args.jobs) as pool:
            failures = [f for f in pool.map(run, rows) if f]
    for failure in failures:
        print(failure, flush=True)
    print(f'VPI object model: {len(rows) - len(failures)}/{len(rows)} passed')
    return 1 if failures or not rows else 0


if __name__ == '__main__':
    sys.exit(main())
