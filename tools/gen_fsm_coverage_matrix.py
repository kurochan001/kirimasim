#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""P12 M5. Model end-of-slot samples and check valsem and the kernel."""

import argparse
from collections import Counter
from itertools import product
from pathlib import Path
import subprocess


def hits(states, arcs, samples):
    """Name the rows hit by each completed time slot, including no change."""
    previous = None
    for value in samples:
        rows = []
        if value != previous:
            name = str(int(value, 2)) if value in states else (
                'unknown' if set(value) & set('xz') else 'other')
            rows.append(f'state@{name}')
            if value in states and previous in states:
                arc = f'{int(previous, 2)}-{int(value, 2)}' if (previous, value) in arcs else 'other'
                rows.append(f'arc@{arc}')
        yield rows
        previous = value


def counts(states, arcs, samples):
    return Counter(row for rows in hits(states, arcs, samples) for row in rows)


def cases():
    for width in (1, 2, 3, 32, 63, 64, 65, 129):
        states = [format(n, f'0{width}b') for n in sorted({0, 1, 1 << (width - 1)})]
        arcs = list(zip(states, states[1:]))
        for four in (False, True):
            values = [''.join(bits) for bits in product('01xz' if four else '01',
                                                         repeat=min(width, 3))]
            if width > 3:
                values = [v[0] + '0' * (width - 3) + v[1:] for v in values]
            # Every ordered pair, including cases where two different
            # values both hit unknown or both hit other.
            for first in values:
                sequence = [v for second in values for v in (first, second)]
                yield states, arcs, four, sequence


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check', type=Path, required=True)
    args = parser.parse_args()
    lines = []
    samples = 0
    for states, arcs, four, sequence in cases():
        lines.append(f'{int(four)} {len(states)} {len(arcs)} {len(sequence)}')
        lines.extend(states)
        lines.extend(f'{states.index(a)} {states.index(b)}' for a, b in arcs)
        lines.extend(f'{value} {",".join(rows) or "-"}'
                     for value, rows in zip(sequence, hits(states, arcs, sequence)))
        samples += len(sequence)
    run = subprocess.run([args.check], input='\n'.join(lines) + '\n',
                         text=True, stdout=subprocess.PIPE, check=True, timeout=90)
    assert int(run.stdout) == samples
    print(f'FSM coverage: {samples} end-of-slot samples matched')


if __name__ == '__main__':
    main()
