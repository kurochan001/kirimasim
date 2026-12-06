#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The matrix of P6 M7 step 2 (VPI_SPEC.md, "Module paths, timing checks and
their delays"): vpi_get_delays on module paths and timing checks.

Module paths: the five counts declared x the five counts read x the two
time types x with and without pulse limits, in two timescales, under the
default limits, percentages (--pulse-reject, --pulse-error) and
PATHPULSE$, declared so that the kernel's rows are not in the order given.
Timing checks: each kind's limits in both time types, and negative limits
as written. Errors: each form that fails, a delay of 2^64 ticks or more,
a path with nothing to delay, and that a call that fails writes nothing. At
the end of compilation a path's delays are not given yet, a check's are.

The expected lines come from tools/module_path_reference.py, whose table()
gives the twelve transition delays from the values declared (Tables 30-2 and
30-3), and from the rules of the proposal's section 3 written here: a
percentage p of a delay d reads as the least whole number of ticks not below
p x d / 100. It shares no code with kirimasim. tests/probes/vpi/delays.c is
the library; tests/cli/run_vpi_delay_tests.py runs the cases."""

import argparse
import json
import math
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import module_path_reference as reference  # noqa: E402

COUNTS = (1, 2, 3, 6, 12)
# The paths are declared in the reverse order of their outputs, so that the
# kernel's rows, sorted by destination, are not in the order given.
DECLARED = tuple(reversed(COUNTS))
GLOBAL = -12  # the top's precision, 1ps, finer than every cell's
# A timescale: the cell's unit and precision as powers of ten.
TIMESCALES = {'ns_10ps': (-9, -11), 'ps100_1ps': (-10, -12)}
TEXT = {-9: '1ns', -10: '100ps', -11: '10ps', -12: '1ps'}
CHECKS = (
    # (text with {0}, {1} for the limits, number of limits)
    ('$setup(d, posedge ck, {0});', 1),
    ('$hold(posedge ck, d, {0});', 1),
    ('$setuphold(posedge ck, d, {0}, {1}, n);', 2),
    ('$recovery(posedge rs, posedge ck, {0});', 1),
    ('$removal(posedge rs, posedge ck, {0});', 1),
    ('$recrem(posedge rs, posedge ck, {0}, {1});', 2),
    ('$skew(posedge ck, negedge c2, {0});', 1),
    ('$timeskew(posedge ck, negedge c2, {0});', 1),
    ('$fullskew(posedge ck, negedge c2, {0}, {1});', 2),
    ('$period(posedge ck, {0});', 1),
    ('$width(posedge ck, {0}, 1);', 1),
    ('$nochange(posedge ck, d, {0}, {1});', 2),
)


def steps_text(steps, scale):
    """A value of `steps` precision steps, written in the cell's unit."""
    unit, precision = scale
    value = steps * 10.0 ** (precision - unit)
    return f'{value:.6g}'


def ticks(steps, scale):
    return steps * 10 ** (scale[1] - GLOBAL)


def scaled(value, scale):
    """Ticks in the cell's unit, printed as the library prints them."""
    return f'{value * 10.0 ** (GLOBAL - scale[0]):.6g}'


def path_steps(count):
    return [40 + 13 * i + count for i in range(count)]


# Two paths to one output r, declared in the reverse order of their sources:
# the kernel sorts the rows of one output by source, so the second
# declaration's row comes first there. (source, the steps of its delays)
SHARED = (('e1', [70, 80]), ('e0', [60, 90]))


def cell(scale, pulse):
    """The cell's source, and the line of each path and check."""
    ports = ', '.join(f'a{c}' for c in COUNTS)
    outputs = ', '.join(f'q{c}' for c in COUNTS)
    lines = [f'`timescale {TEXT[scale[0]]}/{TEXT[scale[1]]}',
             f'module leaf(input {ports}, e0, e1, ck, d, rs, c2, output {outputs}, r);',
             '  reg n;']
    lines += [f'  assign q{c} = a{c};' for c in COUNTS]
    lines.append('  assign r = e0 ^ e1;')
    lines.append('  specify')
    if pulse == 'pathpulse':
        # A module's limits, and the limits of one path, in the cell's unit.
        lines.append(f'    specparam PATHPULSE$ = ({steps_text(5, scale)}, {steps_text(9, scale)});')
        lines.append(f'    specparam PATHPULSE$a2$q2 = ({steps_text(3, scale)}, '
                     f'{steps_text(11, scale)});')
    path_lines = {}
    for c in DECLARED:
        values = ', '.join(steps_text(s, scale) for s in path_steps(c))
        lines.append(f'    (a{c} => q{c}) = ({values});')
        path_lines[c] = len(lines)
    for source, steps in SHARED:
        values = ', '.join(steps_text(s, scale) for s in steps)
        lines.append(f'    ({source} => r) = ({values});')
        path_lines[source] = len(lines)
    check_lines = []
    for k, (text, count) in enumerate(CHECKS):
        limits = [steps_text(20 + 3 * k + j, scale) for j in range(count)]
        lines.append('    ' + text.format(*limits, *limits))
        check_lines.append(len(lines))
    lines += ['  endspecify', 'endmodule']
    return lines, path_lines, check_lines


def limits_of(pulse, scale, c, delay):
    """The reject and error limits of one transition, in ticks."""
    if pulse == 'default':
        return delay, delay
    if pulse == 'percent':
        return math.ceil(30 * delay / 100), math.ceil(70 * delay / 100)
    if c == 2:
        return ticks(3, scale), ticks(11, scale)
    return ticks(5, scale), ticks(9, scale)


def path_lines_expected(scale, pulse, c, line):
    out = []
    steps = dict(SHARED)[c] if c in dict(SHARED) else path_steps(c)
    declared = [ticks(s, scale) for s in steps]
    delays = reference.table(declared)
    for n in COUNTS:
        for kind in ('sim', 'scaled'):
            for with_limits in (0, 1):
                values = []
                for t in reference.ORDER[:n]:
                    values.append(delays[t])
                    if with_limits:
                        values += list(limits_of(pulse, scale, c, delays[t]))
                shown = [str(v) if kind == 'sim' else scaled(v, scale) for v in values]
                out.append(f'path {line} n={n} {kind} pulse={with_limits}: ' + ' '.join(shown))
    return out


def check_lines_expected(scale, k, line, negative=None):
    count = CHECKS[k][1]
    limits = negative if negative else [ticks(20 + 3 * k + j, scale) for j in range(count)]
    out = []
    for kind in ('sim', 'scaled'):
        if kind == 'sim' and any(v < 0 for v in limits):
            out.append(f'check {line} n={count} {kind}: refused untouched=1')
        else:
            shown = [str(v) if kind == 'sim' else scaled(v, scale) for v in limits]
            out.append(f'check {line} n={count} {kind}: ' + ' '.join(shown))
    out.append(f'check {line} n={3 - count} sim: refused untouched=1')
    out.append(f'check {line} n={count} sim pulse=1: refused untouched=1')
    return out


def compiled(path_line=None, check=None):
    """The lines at the end of compilation: the first path's delays are not
    given before the start of simulation; the first check's limits are,
    scaled. check: (line, limits in ticks, scale)."""
    out = []
    if path_line is not None:
        out.append(f'compile path {path_line}: refused before the start untouched=1')
    if check is not None:
        line, limits, scale = check
        shown = ' '.join(scaled(v, scale) for v in limits)
        out.append(f'compile check {line} n={len(limits)} scaled: {shown}')
    return out


ERRORS = ('errors: no descriptor refused', 'errors: no array refused',
          'errors: instance refused untouched=1', 'errors: term refused untouched=1', 'errors: suppress refused untouched=1',
          'errors: time type 7 refused untouched=1', 'errors: mtm refused untouched=1',
          'errors: append refused untouched=1', 'errors: count 0 refused untouched=1',
          'errors: count 4 refused untouched=1', 'errors: count 13 refused untouched=1')


def top(scale):
    names = [f'a{c}' for c in COUNTS] + ['e0', 'e1', 'ck', 'd', 'rs', 'c2']
    outputs = [f'q{c}' for c in COUNTS] + ['r']
    return ['`timescale 1ns/1ps', 'module top;', f'  reg {", ".join(names)};',
            f'  wire {", ".join(outputs)};', '  leaf u(.*);', 'endmodule']


def cases():
    """(name, source, expected lines, options)."""
    for name, scale in TIMESCALES.items():
        for pulse in ('default', 'percent', 'pathpulse'):
            head = top(scale)
            lines, path_line, check_line = cell(scale, pulse)
            offset = len(head)
            first = [ticks(20 + j, scale) for j in range(CHECKS[0][1])]
            expected = compiled(path_line[DECLARED[0]] + offset,
                                (check_line[0] + offset, first, scale))
            expected.append('instance top.u')
            for c in DECLARED + tuple(source for source, _ in SHARED):
                expected += path_lines_expected(scale, pulse, c, path_line[c] + offset)
            for k in range(len(CHECKS)):
                expected += check_lines_expected(scale, k, check_line[k] + offset)
            expected += ERRORS
            options = ['--pulse-reject=30', '--pulse-error=70'] if pulse == 'percent' else []
            yield f'{name}_{pulse}', '\n'.join(head + lines) + '\n', expected, options
    # Negative limits as written, under --negative-timing-checks=on.
    scale = TIMESCALES['ns_10ps']
    cell_lines = [f'`timescale {TEXT[scale[0]]}/{TEXT[scale[1]]}',
                  'module leaf(input ck, d, rs, output q);', '  reg n;', '  assign q = d;',
                  '  specify', f'    $setuphold(posedge ck, d, -{steps_text(100, scale)}, '
                  f'{steps_text(300, scale)}, n);',
                  f'    $recrem(posedge rs, posedge ck, {steps_text(200, scale)}, '
                  f'-{steps_text(100, scale)}, n);',
                  f'    $nochange(posedge ck, d, -{steps_text(100, scale)}, '
                  f'{steps_text(200, scale)});', '  endspecify', 'endmodule']
    head = ['`timescale 1ns/1ps', 'module top;', '  reg ck, d, rs;', '  wire q;', '  leaf u(.*);',
            'endmodule']
    offset = len(head)
    expected = compiled(None, (6 + offset, [-ticks(100, scale), ticks(300, scale)], scale))
    expected.append('instance top.u')
    negative = {1: [-ticks(100, scale), ticks(300, scale)], 2: [ticks(200, scale), -ticks(100, scale)],
                3: [-ticks(100, scale), ticks(200, scale)]}
    kinds = {1: 2, 2: 5, 3: 11}  # indices into CHECKS: setuphold, recrem, nochange
    for k, line in ((1, 6), (2, 7), (3, 8)):
        expected += check_lines_expected(scale, kinds[k], line + offset, negative[k])
    expected += ERRORS
    yield 'negative', '\n'.join(head + cell_lines) + '\n', expected, ['--negative-timing-checks=on']
    # Paths whose delays have no value: a delay of 2^64 ticks or more (1e5 s
    # is 1e20 steps of 1 fs), and a path to an output that nothing in the
    # cell drives, which has nothing to delay (O12) and so no rows in the run.
    source = ['`timescale 1s/1fs', 'module top;', '  reg a;', '  wire q, w;', '  leaf u(.*);',
              'endmodule', 'module leaf(input a, output q, w);', '  assign q = a;', '  specify',
              '    (a => q) = (1e5, 1);', '    (a => w) = (2, 3);', '  endspecify', 'endmodule']
    expected = compiled(10) + ['instance top.u']
    for line in (10, 11):
        for n in COUNTS:
            for kind in ('sim', 'scaled'):
                for with_limits in (0, 1):
                    expected.append(f'path {line} n={n} {kind} pulse={with_limits}: '
                                    'refused untouched=1')
    expected += ERRORS
    yield 'no_value', '\n'.join(source) + '\n', expected, []


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', type=Path)
    args = parser.parse_args()
    rows = [{'name': n, 'source': s, 'expected': e, 'options': o} for n, s, e, o in cases()]
    if args.out:
        args.out.mkdir(parents=True, exist_ok=True)
        for row in rows:
            (args.out / (row['name'] + '.sv')).write_text(row['source'])
            (args.out / (row['name'] + '.expected')).write_text('\n'.join(row['expected']) + '\n')
            (args.out / (row['name'] + '.options')).write_text(' '.join(row['options']) + '\n')
    else:
        print(json.dumps(rows, indent=1))


if __name__ == '__main__':
    main()
