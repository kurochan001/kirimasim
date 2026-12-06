#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Run the matrix of tools/gen_sdf_matrix.py (P6 M6): each case's design
with its SDF files, on both tiers, checking the exit code, standard output,
the lines of standard error that are not information, and the log file."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import importlib.util
from pathlib import Path
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
import bounded_run  # noqa: E402
spec = importlib.util.spec_from_file_location('matrix', ROOT / 'tools/gen_sdf_matrix.py')
matrix = importlib.util.module_from_spec(spec)
spec.loader.exec_module(matrix)

# Section 2 of the proposal: a call annotates from either tier.
TIERS = ('vm', 'native')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', type=Path, required=True)
    parser.add_argument('--case', action='append')
    parser.add_argument('--tier', action='append', choices=TIERS)
    parser.add_argument('--jobs', type=int, default=4)
    args = parser.parse_args()
    exe = str(args.kirimasim.resolve())
    tiers = args.tier or TIERS
    cases = [c for c in matrix.cases() if not args.case or c['name'] in args.case]
    if args.case and len(cases) != len(set(args.case)):
        print('unknown case', file=sys.stderr)
        return 1
    with tempfile.TemporaryDirectory(prefix='sdf ') as tmp:
        root = Path(tmp)

        def simulate(case, tier, work, source):
            (work / 'top.sv').write_text(source)
            for name, text in case['sdf'].items():
                (work / name).write_text(text)
            ran = bounded_run.run([exe, '--tier=' + tier, '--cache-dir=' + str(work / 'cache'),
                                   '--top=top', *case['args'], 'top.sv'], cwd=work, timeout=180)
            stderr = [s for s in ran.stderr.splitlines() if not s.startswith('kirimasim: info:')]
            return ran, stderr

        def run(case, tier):
            label = f'{case["name"]} ({tier})'
            work = root / f'{case["name"]} {tier}'
            work.mkdir()
            if 'plain' in case:
                # The same design without the call: its run is the expectation.
                (work / 'plain').mkdir()
                ran, stderr = simulate(case, tier, work / 'plain', case['plain'])
                if ran.returncode != case['plain_exit'] or not (ran.stdout or stderr):
                    return f'{label}: the design without the call: exit {ran.returncode}, {stderr}'
                case = dict(case, expected_exit=ran.returncode,
                            expected_stdout=ran.stdout.splitlines(), expected_stderr=stderr)
            ran, stderr = simulate(case, tier, work, case['source'])
            problems = []
            if ran.returncode != case['expected_exit']:
                problems.append(f'exit {ran.returncode}, expected {case["expected_exit"]}')
            if ran.stdout.splitlines() != case['expected_stdout']:
                problems.append(f'stdout {ran.stdout.splitlines()}\n'
                                f'expected {case["expected_stdout"]}')
            if stderr != case['expected_stderr']:
                problems.append(f'stderr {stderr}\nexpected {case["expected_stderr"]}')
            if case['log'] is not None:
                log = work / case['log']
                lines = log.read_text().splitlines() if log.exists() else None
                if lines != case['expected_log']:
                    problems.append('log:\n  ' + '\n  '.join(lines or ['(none)']) +
                                    '\nexpected:\n  ' + '\n  '.join(case['expected_log']))
            return f'{label}: ' + '\n'.join(problems) if problems else None

        jobs = [(c, t) for c in cases for t in tiers]
        with ThreadPoolExecutor(max_workers=args.jobs) as pool:
            failures = [f for f in pool.map(lambda j: run(*j), jobs) if f]
    for failure in failures:
        print(failure, file=sys.stderr)
    print(f'sdf: {len(jobs) - len(failures)} of {len(jobs)} runs passed')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
