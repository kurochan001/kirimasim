#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Matrix of conditional edge-sensitive module paths and ifnone (P6 M1a).

Approved 2026-12-05: docs/notes/p6-checks-off-proposal.md section 5,
SIR_SPEC (module paths, P6 M1a) and UNSPECIFIED_BEHAVIOR O6. The matrix is
edge (posedge, negedge, edge, none) x condition value (0, 1, x, z, 2'bx0)
x every change of the source between 0, 1, x and z x ifnone or not x
number of delays, all in one design that the runner runs on each tier.

The expected times come from the clauses, never from simulator output:
9.4.2 (Table 9-2) for which changes are edges, 30.4.4.1 for the enable
(the least significant bit; x and z enable), 30.4.4.4 for ifnone, 30.5
(Table 30-2, through specify_feature_probe.expanded) for the delay of each
change, and O6 for a change that does not match the edge of an enabled
path: no path applies and the output changes at functional arrival.
"""

import argparse
import json
from pathlib import Path

from specify_feature_probe import TRANSITIONS, expanded

EDGES = {'pos': 'posedge ', 'neg': 'negedge ', 'both': 'edge ', 'none': ''}
CONDITIONS = {'0': "2'b00", '1': "2'b01", 'x': "2'b0x", 'z': "2'b0z", 'x0': "2'bx0"}
DELAYS = {1: (3,), 2: (3, 5), 6: (3, 5, 7, 9, 11, 13)}
FALLBACK = {1: (41,), 2: (41, 43), 6: (41, 43, 45, 47, 49, 51)}
# Each of the 12 changes between 0, 1, x and z once, from the initial 0.
WALK = '010x0z1x1zxz0'
SPACING = 100
POSEDGE = {'01', '0x', '0z', 'x1', 'z1'}
NEGEDGE = {'10', '1x', '1z', 'x0', 'z0'}

assert {WALK[i:i + 2] for i in range(12)} == set(TRANSITIONS)


def matches(edge, change):
    return {'pos': change in POSEDGE, 'neg': change in NEGEDGE,
            'both': change in POSEDGE | NEGEDGE, 'none': True}[edge]


def enabled(condition):
    return condition not in ('0', 'x0')  # 30.4.4.1: the LSB; x and z enable


def delay_of(delays, change):
    return expanded(delays)[TRANSITIONS.index(change)]


def expected_delay(edge, condition, ifnone, count, change):
    if enabled(condition):
        # O6: an enabled path whose edge does not match leaves no path.
        return delay_of(DELAYS[count], change) if matches(edge, change) else 0
    return delay_of(FALLBACK[count], change) if ifnone else 0


def module_name(edge, ifnone, count):
    return f'path_{edge}_{"ifnone" if ifnone else "alone"}_{count}'


def module(edge, ifnone, count):
    text = ','.join(map(str, DELAYS[count]))
    # An edge-sensitive path names a data source (Syntax 30-4, A.7.4).
    dest = 'q' if edge == 'none' else '(q : a)'
    paths = f'if (en) ({EDGES[edge]}a => {dest}) = ({text});'
    if ifnone:
        paths += '\n  ifnone (a => q) = (' + ','.join(map(str, FALLBACK[count])) + ');'
    return (f'module {module_name(edge, ifnone, count)}'
            '(input wire a, input wire [1:0] en, output wire q);\n'
            f'  assign q = a;\n  specify\n  {paths}\n  endspecify\nendmodule\n')


def instances():
    for edge in EDGES:
        for ifnone in (False, True):
            for count in DELAYS:
                for condition in CONDITIONS:
                    yield edge, ifnone, count, condition


def design():
    """One design with every instance, and its expected lines."""
    lines = ['`timescale 1ns/1ns']
    for edge in EDGES:
        for ifnone in (False, True):
            for count in DELAYS:
                lines.append(module(edge, ifnone, count))
    body = ['module top;', '  bit armed = 0;']
    expected = []
    for k, (edge, ifnone, count, condition) in enumerate(instances()):
        name = f'{module_name(edge, ifnone, count)}_{condition}'
        instance = (f'{module_name(edge, ifnone, count)} u{k}'
                    f'(a{k}, {CONDITIONS[condition]}, q{k});')
        # Every other instance sits in a generate block: the container does
        # not change what the path does.
        if k % 2:
            instance = f'if (1) begin : g{k} {instance} end'
        body += [f'  reg a{k} = 0; wire q{k};', '  ' + instance,
                 f'  always @(q{k}) if (armed) $display("{name} %0t %b", $time, q{k});']
        for step in range(1, 13):
            change = WALK[step - 1:step + 1]
            when = SPACING * step + expected_delay(edge, ifnone=ifnone, condition=condition,
                                                   count=count, change=change)
            expected.append(f'{name} {when} {change[1]}')
    count = len(list(instances()))
    steps = []
    for step in range(1, 13):
        value = WALK[step]
        steps.append(f'    #{SPACING if step > 1 else SPACING - 60};' +
                     ''.join(f" a{k} = 1'b{value};" for k in range(count)))
    body += ['  initial begin', '    #60 armed = 1;', *steps,
             f'    #{SPACING} $display("done");', '  end', 'endmodule']
    expected.append('done')
    return '\n'.join(lines + body) + '\n', expected


def two_sources(condition):
    """A full connection: each source makes its own pair (30.4.4.4)."""
    source = ('`timescale 1ns/1ns\n'
              'module two(input wire a, b, en, output wire q);\n'
              '  assign q = a ^ b;\n  specify\n'
              '  if (en) (posedge a, b *> (q : a)) = 3;\n  ifnone (a, b *> q) = 7;\n'
              '  endspecify\nendmodule\n'
              f"module top; reg a = 0, b = 0; wire q; two u(a, b, 1'b{condition}, q);\n"
              '  bit armed = 0; always @(q) if (armed) $display("%0t %b", $time, q);\n'
              '  initial begin #60 armed = 1; #40 a = 1; #100 b = 1; #100 a = 0;\n'
              '    #100 $display("end %b", q); end\nendmodule\n')
    if condition == '1':
        return source, '103 1\n203 0\n300 1\nend 1\n'
    return source, '107 1\n207 0\n307 1\nend 1\n'


def errors():
    """(name, path, message): 30.4.4.4."""
    yield ('ifnone_with_unconditional', '(a => q) = 3;\n  ifnone (a => q) = 5;',
           'ifnone path with an unconditional simple path for the same input and output '
           '(IEEE 1800-2023 30.4.4.4)')


def unconditional_edge():
    """P6 M1 (O12): an unconditional edge-sensitive path does not turn the
    ifnone path off, and with no conditional path the ifnone path acts as an
    unconditional simple path (30.4.4.4). At time 0 the cell's input goes
    from x to 0, no posedge: only the ifnone path applies (x to 0, 5). A
    rising a makes both apply, and 3 is the smaller (30.5.3); a falling a
    only the ifnone path."""
    source = ('`timescale 1ns/1ns\nmodule one(input wire a, output wire q);\n'
              '  assign q = a;\n  specify\n  (posedge a => (q : a)) = 3;\n  ifnone (a => q) = 5;\n'
              '  endspecify\nendmodule\n'
              'module top; reg a = 0; wire q; one u(a, q);\n'
              '  always @(q) if ($time > 0) $display("%0t %b", $time, q);\n'
              '  initial begin #20 a = 1; #20 a = 0; #20 $display("done"); end\nendmodule\n')
    return source, '5 0\n23 1\n45 0\ndone\n'


def error_source(path):
    return ('`timescale 1ns/1ns\nmodule one(input wire a, output wire q);\n'
            f'  assign q = a;\n  specify\n  {path}\n  endspecify\nendmodule\n'
            'module top; reg a = 0; wire q; one u(a, q); endmodule\n')


def cases():
    source, expected = design()
    yield {'name': 'edge_matrix', 'source': source, 'expected_lines': expected}
    for condition in '01':
        source, stdout = two_sources(condition)
        yield {'name': 'edge_two_sources_' + condition, 'source': source,
               'expected_stdout': stdout}
    for name, path, message in errors():
        yield {'name': 'edge_error_' + name, 'source': error_source(path),
               'expected_stdout': '', 'expected_exit': 2, 'diagnostic': message}
    # Was a rejection before P6 M1; it keeps its name.
    source, stdout = unconditional_edge()
    yield {'name': 'edge_error_ifnone_with_unconditional_edge', 'source': source,
           'expected_stdout': stdout}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    manifest = list(cases())
    for case in manifest:
        (args.output / (case['name'] + '.sv')).write_text(case['source'])
    (args.output / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    print(f'conditional edge-sensitive paths: exported {len(manifest)} cases')


if __name__ == '__main__':
    main()
