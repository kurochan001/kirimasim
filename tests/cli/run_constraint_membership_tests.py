#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Arrays in the list of an inside in constraints
(IEEE 1800-2023 11.4.13, 18.5.4).

The script crosses the array (its kind, and where it is declared) with the
form of the constraint and with who randomizes. Each design asks the operator
itself, outside a constraint, which values of the variable fit, and compares
them with those that many calls give."""

import argparse
import itertools
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

CALLS = 250  # 16 values miss one in 1 of 600,000 runs of these.

# The kinds: a declaration, with {} for the name, and its value.
KINDS = {
    'fixed': ('int {}[4]', "'{3, 5, 9, 3}"),
    'descending': ('byte {}[2:-1]', "'{3, -5, 9, 12}"),
    'dimensions': ('bit [3:0] {}[2][2]', "'{'{1, 2}, '{7, 8}}"),
    'queue': ('int {}[$]', "'{4, 6, 15}"),
    'dynamic': ('shortint {}[]', "'{0, 13, 700}"),
    'integer keys': ('bit [7:0] {}[int]', "'{-4: 11, 9: 14}"),
    'string keys': ('int {}[string]', "'{\"b\": 2, \"a\": 10}"),
    'nested': ('int {}[$][$]', "'{'{1, 6}, '{}, '{12}}"),
    'mixed': ('bit [3:0] {}[2][$]', "'{'{5}, '{6, 7}}"),
    'empty': ('int {}[$]', "'{}"),
    'wide': ('longint {}[3]', "'{64'd8, 64'h1_0000_0003, -1}"),
    'named': ('color {}[2]', "'{GREEN, BLUE}"),
    'states': ('logic signed [4:0] {}[3]', "'{-3, 2, 5}"),
}
# Where the array is: in what a constraint of a class can read, or only in the
# routine that randomizes.
PLACES = ('constant', 'module', 'property', 'static', 'object', 'argument', 'local')
TYPES = {'unsigned': 'bit [3:0]', 'signed': 'bit signed [3:0]', 'enum': 'color', 'int': 'int'}

# The forms: the constraint, and what a value of x has to fulfil by the
# operator outside a constraint. {} is the array and v the value.
FORMS = {
    'alone': ('x inside {{{}}};', 'v inside {{{}}}'),
    'with others': ('x inside {{{}, 1, [13:14]}};', 'v inside {{{}, 1, [13:14]}}'),
    'after others': ('x inside {{0, {}}};', 'v inside {{0, {}}}'),
    'twice': ('x inside {{{0}, 11, {0}}};', 'v inside {{{0}, 11}}'),
    'not': ('!(x inside {{{}}});', '!(v inside {{{}}})'),
    'guard': ('k inside {{{}}} -> x == 1; !(k inside {{{}}}) -> x == 2;',
              'v == (k inside {{{}}} ? 1 : 2)'),
    'condition': ('if (x inside {{{}}}) y == 1; else y == 0; y == 1;', 'v inside {{{}}}'),
    'expression': ("(x ^ 1) inside {{{}}};", '(v ^ 1) inside {{{}}}'),
    'reduction': ("zeros.sum(e) with (int'(x inside {{{}}} && e == 0)) == 1;", 'v inside {{{}}}'),
    'soft': ('soft x inside {{{}}}; soft x == 1;', None),
    'loop': ('foreach ({0}[{1}]) x != {0}{2};', '!(v inside {{{}}})'),
    'later loops': ('foreach ({0}[{1}]) soft x == {0}{2};', None),
}


def program(kind, place, form, type_name, caller):
    declared, value = KINDS[kind]
    name = 'g.list' if place == 'object' else 'list'
    if kind.endswith('keys') and (place != 'property' or caller == 'std'):
        return None  # Only of the randomized object (RANDOMIZE_SPEC.md).
    if kind == 'mixed' and place == 'constant':
        return None  # A constant of this type has no index that a run gives.
    if form == 'reduction' and caller == 'std':
        return None  # `zeros` is no property there (RANDOMIZE_SPEC.md).
    constraint, fits = FORMS[form]
    if caller == 'std' and place in ('property', 'static', 'object'):
        name = 'o.g.list' if place == 'object' else 'o.list'
    if caller == 'block' and place in ('argument', 'local'):
        return None
    outside = 'o.' + name if caller != 'std' and place in ('property', 'static', 'object') else name
    type_ = TYPES[type_name]
    # An int takes the values around the elements only; what fits is asked for
    # those, so the forms that leave most values are for the narrow types.
    if type_name == 'int' and form in ('not', 'guard', 'condition', 'expression', 'soft'):
        return None
    if type_name == 'enum' and form in ('expression', 'with others', 'after others', 'guard'):
        return None
    indices, element = ('i, j', '[i][j]') if kind in ('dimensions', 'nested', 'mixed') else ('i', '[i]')
    if 'loop' in form:
        # The last iteration whose value x can have wins; without one, any x fits.
        if type_name in ('int', 'enum') or (form == 'later loops' and kind == 'empty'):
            return None
        constraint = constraint.format(name, indices, element)
    else:
        constraint = constraint.format(*[name] * 2)
    lines = ['typedef enum bit [2:0] {RED = 1, GREEN = 4, BLUE = 6} color;',
             'module top;']
    array = declared.format('list')
    if place == 'constant':
        lines.append(f'  localparam {array} = {value};')
    if place == 'module':
        lines.append(f'  {array} = {value};')
    if place == 'object':
        lines.append(f'  class config_; {array} = {value}; endclass')
    lines.append(f'  class holder;\n    rand {type_} x; rand bit y; int k = 5; int zeros[1];')
    if place in ('property', 'static'):
        lines.append(f'    {"static " if place == "static" else ""}{array} = {value};')
    if place == 'object':
        lines.append('    config_ g = new;')
    if caller == 'block':
        lines.append(f'    constraint c {{ {constraint} }}')
    lines.append('  endclass')
    formal = array if place == 'argument' else 'int unused'
    lines += [f'  function automatic void check(holder o, input {formal});']
    if place == 'local':
        lines.append(f'    {array} = {value};')
    lines += [f'    bit expected[int], seen[int]; int wrong = 0; {type_} x, v; bit y;',
              '    int k = 5; int zeros[1];',
              '    for (int n = -8; n < 16; n++) begin',
              '      v = color\'(n);' if type_name == 'enum' else '      v = n;']
    if type_name == 'enum':
        lines.append('      if (!(v inside {RED, GREEN, BLUE})) continue;')
    if fits is not None:
        lines.append(f'      if ({fits.format(*[outside] * 2)}) expected[int\'(v)] = 1;')
    elif form == 'soft':
        lines.append('      if (v == 1) expected[int\'(v)] = 1;')
    lines.append('    end')
    if form == 'later loops':
        lines.append(f'    foreach ({outside}[{indices}]) begin v = {outside}{element}; '
                     f'if (v == {outside}{element}) begin '
                     'expected.delete(); expected[int\'(v)] = 1; end end')
    lines.append(f'    repeat ({CALLS}) begin')
    call = {'block': 'o.randomize()', 'inline': f'o.randomize() with {{ {constraint} }}',
            'std': f'std::randomize(x, y) with {{ {constraint} }}'}[caller]
    got = 'x' if caller == 'std' else 'o.x'
    lines += [f'      if ({call}) seen[int\'({got})] = 1;',
              '      else if (expected.size() != 0) wrong++;', '    end']
    if type_name == 'int':
        # Values beyond the range that was asked, as 700, are of the array too.
        lines.append(f'    foreach (seen[n]) begin v = n; if (!({fits.format(*[outside] * 2)})) '
                     'wrong++; else expected[n] = 1; end')
    lines += ['    if (wrong != 0 || expected != seen) $display("%0d wrong, %p, not %p", wrong, seen,',
              '                                               expected);',
              '    $display("%0d values", expected.size());', '  endfunction',
              '  holder o = new;']
    if place == 'argument':
        lines.append(f'  {declared.format("given")} = {value};')
    lines += [f'  initial check(o, {"given" if place == "argument" else 0});', 'endmodule', '']
    return '\n'.join(line for line in lines if line)


def judge(args, case):
    name, text = case
    with tempfile.TemporaryDirectory() as folder:
        folder = Path(folder)
        (folder / 't.sv').write_text(text, encoding='utf-8')
        outputs = []
        for tier in ('vm', 'native'):
            done = subprocess.run([args.kirimasim, f'--tier={tier}', 't.sv'], cwd=folder,
                                  capture_output=True, text=True, check=False, timeout=240)
            lines = done.stdout.splitlines()
            if done.returncode or len(lines) != 1 or not lines[0].endswith(' values'):
                return f'{name} --tier={tier}: exit code {done.returncode}, {lines[:1]} ' \
                       f'{done.stderr[:400]}\n{text}'
            outputs.append(done.stdout)
        if len({*outputs}) != 1:
            return f'{name}: the tiers differ\n{text}'
    return ''


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--kirimasim', required=True)
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('--every', type=int, default=29, help='run one of so many of the cases')
    parser.add_argument('--first', type=int, default=0, help='from this one on')
    parser.add_argument('--only', default='', help='the cases whose name has this text')
    parser.add_argument('--show', action='store_true', help='print the designs and stop')
    args = parser.parse_args()
    args.kirimasim = str(Path(args.kirimasim).resolve())
    cases = []
    for number, key in enumerate(itertools.product(KINDS, PLACES, FORMS, TYPES,
                                                   ('block', 'inline', 'std'))):
        # A number that shares no factor with the lengths of the axes: every
        # pair of their values comes again and again.
        if number % args.every != args.first:
            continue
        text = program(*key)
        if text:
            cases.append((' / '.join(key), text))
    cases = [c for c in cases if args.only in c[0]]
    if args.show:
        for name, text in cases:
            print(f'// {name}\n{text}')
        return 0
    with ThreadPoolExecutor(args.jobs) as pool:
        failures = [f for f in pool.map(lambda c: judge(args, c), cases) if f]
    for failure in failures:
        print(failure)
    print(f'{len(cases)} cases, {len(failures)} failed')
    return int(bool(failures) or not cases)


if __name__ == '__main__':
    sys.exit(main())
