#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Waits whose values the collector must keep.

A wait on an expression of type string holds the string it saw last (9.4.2),
and a pending ->> holds its event (15.5.1). Nothing else may refer to either.
The script runs the matrices of tests/suite/sched/ on such waits with a
collection at every safe point, on the VM and with native execution."""

import argparse
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

SUITE = Path(__file__).resolve().parent.parent / 'suite' / 'sched'
DESIGNS = ['string_event_matrix', 'nba_control_type_matrix', 'trigger_control_matrix']


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n', 1)[0])
    parser.add_argument('--kirimasim', required=True)
    args = parser.parse_args()

    def run(job):
        name, tier = job
        got = subprocess.run([args.kirimasim, f'--tier={tier}', '--collect=every-safe-point',
                              str(SUITE / f'{name}.sv')], capture_output=True, text=True,
                             timeout=600, check=False)
        want = (SUITE / f'{name}.expected').read_text(encoding='utf-8')
        if got.returncode == 0 and got.stdout == want:
            return None
        differs = next((f'"{g}" and not "{w}"' for g, w in
                        zip(got.stdout.split('\n'), want.split('\n')) if g != w), 'the length')
        return f'FAIL {name} {tier}: exit {got.returncode}, {differs}\n{got.stderr[-500:]}'

    with ThreadPoolExecutor(4) as pool:
        failures = [f for f in pool.map(run, [(d, t) for d in DESIGNS for t in ('vm', 'native')])
                    if f]
    print('\n'.join(failures) or f'{2 * len(DESIGNS)} runs')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
