#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Generate and cross-check P12 M4 expression coverage (VALUE_SEMANTICS).

The model evaluates logical trees, leaving a record of which terms it read.
It flips one known input at a time, treating an unread term as unknown.
The reference in valsem tests each edge independently.
"""

import argparse
from itertools import product
from pathlib import Path
import subprocess


def trees(n):
    """All full binary trees, with an optional negation on every node."""
    if n == 1:
        yield 0
        yield ('!', 0)
        return
    for width in range(1, n):
        for op, left, right in product('&|>=', trees(width), trees(n - width)):
            tree = op, left, right
            yield tree
            yield '!', tree


def number(tree, counter):
    if tree == 0:
        return next(counter)
    return (tree[0], *(number(child, counter) for child in tree[1:]))


def postfix(tree):
    if isinstance(tree, int):
        return 't'
    return ''.join(map(postfix, tree[1:])) + tree[0]


def invert(value):
    return None if value is None else not value


def evaluate(tree, values, seen):
    if isinstance(tree, int):
        seen.add(tree)
        return values[tree]
    op = tree[0]
    a = evaluate(tree[1], values, seen)
    if op == '!':
        return invert(a)
    if op == '>':
        a = invert(a)
        op = '|'
    if op == '&' and a is False:
        return False
    if op == '|' and a is True:
        return True
    b = evaluate(tree[2], values, seen)
    if op == '&':
        return b if a is True or b is False else None
    if op == '|':
        return b if a is False or b is True else None
    assert op == '='
    return None if a is None or b is None else a == b


def classify(tree, terms):
    """One of true, false, true-masked, false-masked, unknown and skipped."""
    values = [{'0': False, '1': True}.get(t) for t in terms]
    seen = set()
    result = evaluate(tree, values, seen)
    for i in range(len(values)):
        if i not in seen:
            values[i] = None
    arms = []
    for i, value in enumerate(values):
        if i not in seen:
            arms.append('s')
        elif value is None:
            arms.append('x')
        else:
            changed = values.copy()
            changed[i] = not value
            decides = result is not None and evaluate(tree, changed, set()) != result
            arm = 'T' if value else 'F'
            arms.append(arm if decides else arm.lower())
    return ''.join(arms)


def cases():
    for n in (2, 3):
        for shape in trees(n):
            tree = number(shape, iter(range(n)))
            text = postfix(tree)
            for values in product('01xz', repeat=n):
                yield text, ''.join(values), classify(tree, values)
    # The long chains also straddle the 32-term packing boundary of service 23.
    for n in (4, 14, 33, 65):
        for op in ('&', '|', '>', '=', '&|'):
            for right in (False, True):
                tree = 0
                for i in range(n - 1):
                    kind = op[i % len(op)]
                    tree = (kind, 0, tree) if right else (kind, tree, 0)
                tree = number(tree, iter(range(n)))
                for pattern in ('0', '1', '01', '1x', 'z0', 'x1z0', '00111'):
                    values = (pattern * n)[:n]
                    yield postfix(tree), values, classify(tree, values)
    for shape, values in [('t', '0'), ('tt', '01'), ('t&', '01'), ('!tt&', '10'),
                          ('tt&', '1'), ('tt&', '100'), ('tt&|', '1z')]:
        yield shape, values, '-'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check', required=True, type=Path, help='C++ reference checker')
    args = parser.parse_args()
    rows = [' '.join(row) for row in cases()]
    proc = subprocess.run([args.check], input='\n'.join(rows) + '\n', text=True,
                          stdout=subprocess.PIPE, check=True, timeout=90)
    assert int(proc.stdout) == len(rows)
    print(f'expression coverage: {len(rows)} cases matched')


if __name__ == '__main__':
    main()
