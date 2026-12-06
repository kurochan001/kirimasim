#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Run the matrix of tools/gen_vpi_delay_write_matrix.py (P6 M7):
vpi_put_delays on module paths and timing checks, from the source and from
the design saved as SIR format 1 and loaded again. Each case's script goes to
the library by the plusarg +writes=<file>. Standard error holds exactly the
timing violations the case expects, with their count at the end."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import importlib.util
from pathlib import Path
import re
import sys
import tempfile

from run_vpi_tests import ROOT, build_plugin
import bounded_run

spec = importlib.util.spec_from_file_location('matrix', ROOT / 'tools/gen_vpi_delay_write_matrix.py')
matrix = importlib.util.module_from_spec(spec)
spec.loader.exec_module(matrix)


# The proposal's exit (section 7): the matrix passes on both tiers. On
# either tier the VM registers the objects, and the kernel holds the rows of
# paths and checks that both tiers run with.
TIERS = ('vm', 'native')
VIOLATION = re.compile(r'^\S+:\d+:\d+: warning: (timing violation in .*)$')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', type=Path, required=True)
    parser.add_argument('--cc', default='cc')
    parser.add_argument('--case', action='append')
    parser.add_argument('--jobs', type=int, default=4)
    args = parser.parse_args()
    exe = str(args.kirimasim.resolve())
    with tempfile.TemporaryDirectory(prefix='vpi delay writes ') as tmp:
        root = Path(tmp)
        plugin = root / 'delay_writes.vpi'
        build_plugin(args.cc, ROOT / 'tests/probes/vpi/delay_writes.c', plugin)
        rows = [c for c in matrix.cases() if not args.case or c[0] in args.case]

        def check(label, ran, expected, violations):
            errors = [s for s in ran.stderr.splitlines() if not s.startswith('kirimasim: info:')]
            found = sorted(m[1] for m in map(VIOLATION.match, errors) if m)
            count = len(violations)
            end = [f'kirimasim: warning: {count} timing violation' + ('s' if count != 1 else '')]
            others = [s for s in errors if not VIOLATION.match(s)]
            if (ran.returncode == 0 and ran.stdout.splitlines() == expected and
                    found == sorted(violations) and others == (end if count else [])):
                return None
            return (f'{label}: exit {ran.returncode}\nexpected {expected}\n'
                    f'actual   {ran.stdout.splitlines()}\n'
                    f'violations missing {sorted(set(violations) - set(found))[:6]}, '
                    f'unexpected {sorted(set(found) - set(violations))[:6]}\n{others}')

        def tiered(tier, name):
            return ['--tier=' + tier, '--cache-dir=' + str(root / ('cache ' + name))]

        def run(row):
            name, source, script, expected, options = row[:5]
            violations = row[5] if len(row) > 5 else []
            path = root / (name + '.sv')
            path.write_text(source)
            (root / (name + '.writes')).write_text('\n'.join(script) + '\n')
            writes = '+writes=' + name + '.writes'
            vpi = '--vpi=' + str(plugin)
            for tier in TIERS:
                ran = bounded_run.run([exe, *tiered(tier, name), '--top=top', vpi, *options,
                                       path.name, writes], cwd=root, timeout=120)
                failure = check(f'{name} ({tier})', ran, expected, violations)
                if failure:
                    return failure
            saved = bounded_run.run([exe, '--top=top', vpi, *options, '--dump-sir=1', path.name,
                                     writes], cwd=root, timeout=60)
            if saved.returncode:
                return f'{name} saved: exit {saved.returncode}\n{saved.stderr}'
            # A command that only compiles still reaches cbEndOfCompile
            # (VPI_SPEC.md), so the library's lines of that callback come
            # before the design on standard output.
            lines = saved.stdout.splitlines(keepends=True)
            early = [line.rstrip('\n') for line in lines if line.startswith('compile ')]
            compiled = [line for line in expected if line.startswith('compile ')]
            if early != compiled or lines[:len(early)] != [e + '\n' for e in early]:
                return f'{name} saved: end of compilation\nexpected {compiled}\nactual   {early}'
            (root / (name + '.sir')).write_text(''.join(lines[len(early):]))
            for tier in TIERS:
                loaded = bounded_run.run([exe, *tiered(tier, name), vpi,
                                          '--load-sir=' + name + '.sir', writes],
                                         cwd=root, timeout=120)
                failure = check(f'{name} loaded ({tier})', loaded, expected, violations)
                if failure:
                    return failure
            return None

        with ThreadPoolExecutor(args.jobs) as pool:
            failures = [f for f in pool.map(run, rows) if f]
    for failure in failures:
        print(failure, flush=True)
    print(f'VPI delay writes: {len(rows) - len(failures)}/{len(rows)} passed')
    return 1 if failures or not rows else 0


if __name__ == '__main__':
    sys.exit(main())
