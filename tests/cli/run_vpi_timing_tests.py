#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Run the matrix of tools/gen_vpi_timing_matrix.py (P6 M7): the module path,
path term, timing check and timing check term objects, from the source and
from the design saved as SIR format 1 and loaded again."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import importlib.util
from pathlib import Path
import sys
import tempfile

from run_vpi_tests import ROOT, build_plugin
import bounded_run

spec = importlib.util.spec_from_file_location('matrix', ROOT / 'tools/gen_vpi_timing_matrix.py')
matrix = importlib.util.module_from_spec(spec)
spec.loader.exec_module(matrix)


# The proposal's exit (section 7): the matrix passes on both tiers. On
# either tier the VM registers the objects, and the kernel holds the rows of
# paths and checks that both tiers run with.
TIERS = ('vm', 'native')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', type=Path, required=True)
    parser.add_argument('--cc', default='cc')
    parser.add_argument('--case', action='append')
    parser.add_argument('--jobs', type=int, default=4)
    args = parser.parse_args()
    exe = str(args.kirimasim.resolve())
    with tempfile.TemporaryDirectory(prefix='vpi timing ') as tmp:
        root = Path(tmp)
        plugin = root / 'timing.vpi'
        build_plugin(args.cc, ROOT / 'tests/probes/vpi/timing.c', plugin)
        rows = [c for c in matrix.cases() if not args.case or c[0] in args.case]

        def check(label, ran, expected):
            errors = [s for s in ran.stderr.splitlines() if not s.startswith('kirimasim: info:')]
            if ran.returncode == 0 and ran.stdout.splitlines() == expected and not errors:
                return None
            return (f'{label}: exit {ran.returncode}\nexpected {expected}\n'
                    f'actual   {ran.stdout.splitlines()}\n{errors}')

        def tiered(tier, name):
            return ['--tier=' + tier, '--cache-dir=' + str(root / ('cache ' + name))]

        def run(row):
            name, source, expected, options = row
            path = root / (name + '.sv')
            path.write_text(source)
            vpi = '--vpi=' + str(plugin)
            for tier in TIERS:
                ran = bounded_run.run([exe, *tiered(tier, name), '--top=top', vpi, *options,
                                       path.name], cwd=root, timeout=120)
                failure = check(f'{name} ({tier})', ran, expected)
                if failure:
                    return failure
            saved = bounded_run.run([exe, '--top=top', vpi, *options, '--dump-sir=1', path.name],
                                    cwd=root, timeout=60)
            if saved.returncode:
                return f'{name} saved: exit {saved.returncode}\n{saved.stderr}'
            (root / (name + '.sir')).write_text(saved.stdout)
            for tier in TIERS:
                loaded = bounded_run.run([exe, *tiered(tier, name), vpi,
                                          '--load-sir=' + name + '.sir'],
                                         cwd=root, timeout=120)
                failure = check(f'{name} loaded ({tier})', loaded, expected)
                if failure:
                    return failure
            return None

        with ThreadPoolExecutor(args.jobs) as pool:
            failures = [f for f in pool.map(run, rows) if f]
    for failure in failures:
        print(failure, flush=True)
    print(f'VPI timing objects: {len(rows) - len(failures)}/{len(rows)} passed')
    return 1 if failures or not rows else 0


if __name__ == '__main__':
    sys.exit(main())
