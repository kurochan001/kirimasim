#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Matrix of timing checks under --timing-checks (P6 M3a, M3).

Approved 2026-12-05: docs/notes/p6-checks-off-proposal.md sections 2 to 4,
CLI.md 2.2 (--timing-checks) and UNSPECIFIED_BEHAVIOR O7; for the checks
on, docs/notes/p6-timing-checks-proposal.md and O8 to O11. The matrix is
check (all twelve of 31.3 and 31.4, with their optional forms) x delayed
arguments (none, reference, data, both, with selects) x option (on, off).
The runner runs each case on each tier.

The expected results come from the clauses, never from simulator output:
with the checks off no check is evaluated and no notifier is written
(31.9.4), so a notifier keeps its initial x; the delayed signals are
copies of their originals (31.9.4), updated in the same time slot as a
continuous assignment (O7), with the checks on as well until P6 M4. With
the checks on, each check runs, and its notifier toggles once for each
violation that tools/timing_check_reference.py finds (31.6, O10).
"""

import argparse
import json
from pathlib import Path

import timing_check_reference as ref

# Each check in one well-formed call, with a stimulus that violates it:
# the notifier would be written if the check ran (31.6).
CHECKS = {
    'setup': '$setup(d, posedge clk, 4, notifier);',
    'hold': '$hold(posedge clk, d, 4, notifier);',
    'setuphold': '$setuphold(posedge clk, d, 4, 4, notifier);',
    'recovery': '$recovery(posedge d, posedge clk, 4, notifier);',
    'removal': '$removal(posedge d, posedge clk, 4, notifier);',
    'recrem': '$recrem(posedge d, posedge clk, 4, 4, notifier);',
    'skew': '$skew(posedge clk, posedge d, 0, notifier);',
    'timeskew': '$timeskew(posedge clk, posedge d, 0, notifier);',
    'fullskew': '$fullskew(posedge clk, posedge d, 0, 0, notifier);',
    'period': '$period(posedge clk, 50, notifier);',
    'width': '$width(posedge clk, 50, 0, notifier);',
    'nochange': '$nochange(posedge clk, d, 0, 0, notifier);',
}
# The optional forms of 31.7, 31.8 and 31.3: conditions, edge-control
# specifiers, specparams and min:typ:max limits.
FORMS = {
    'condition': '$setuphold(posedge clk &&& en, d &&& (en === 1\'b1), 4, 4, notifier);',
    'edge_control': '$width(edge[01, x1] clk, 50, 0, notifier);',
    'specparam': 'specparam LIMIT = 4; $setup(d, posedge clk, LIMIT, notifier);',
    'mintypmax': '$hold(posedge clk, d, 2:4:6, notifier);',
    'no_notifier': '$setup(d, posedge clk, 4);',
}


# What each check of CHECKS and FORMS is to the reference: the kind, the
# limits, and the signal and edges of each event (posedge, or None for any
# change). The condition of 'condition' is true throughout.
REFERENCE = {
    'setup': ('setup', (4, 0), ('clk', ref.POSEDGE), ('d', None)),
    'hold': ('hold', (4, 0), ('clk', ref.POSEDGE), ('d', None)),
    'setuphold': ('setuphold', (4, 4), ('clk', ref.POSEDGE), ('d', None)),
    'recovery': ('recovery', (4, 0), ('d', ref.POSEDGE), ('clk', ref.POSEDGE)),
    'removal': ('removal', (4, 0), ('d', ref.POSEDGE), ('clk', ref.POSEDGE)),
    'recrem': ('recrem', (4, 4), ('d', ref.POSEDGE), ('clk', ref.POSEDGE)),
    'skew': ('skew', (0, 0), ('clk', ref.POSEDGE), ('d', ref.POSEDGE)),
    'timeskew': ('timeskew', (0, 0), ('clk', ref.POSEDGE), ('d', ref.POSEDGE)),
    'fullskew': ('fullskew', (0, 0), ('clk', ref.POSEDGE), ('d', ref.POSEDGE)),
    'period': ('period', (50, 0), ('clk', ref.POSEDGE), None),
    'width': ('width', (50, 0), ('clk', ref.POSEDGE), None),
    'nochange': ('nochange', (0, 0), ('clk', ref.POSEDGE), ('d', None)),
    'condition': ('setuphold', (4, 4), ('clk', ref.POSEDGE), ('d', None)),
    'edge_control': ('width', (50, 0), ('clk', frozenset({'01', 'x1'})), None),
    'specparam': ('setup', (4, 0), ('clk', ref.POSEDGE), ('d', None)),
    'mintypmax': ('hold', (4, 0), ('clk', ref.POSEDGE), ('d', None)),
    'no_notifier': ('setup', (4, 0), ('clk', ref.POSEDGE), ('d', None)),
}
# The stimulus of check_cell: each signal from x at time 0 (9.4.2).
WAVES = {'clk': [(0, 'x', '0'), (21, '0', '1'), (23, '1', '0')],
         'd': [(0, 'x', '0'), (20, '0', '1'), (22, '1', '0')]}


def on_notifier(name):
    """The notifier check_cell prints with the checks on."""
    kind, limits, (ref_signal, ref_edges), data = REFERENCE[name]
    check = {'kind': kind, 'limits': limits, 'ref_edges': ref_edges,
             'data_edges': data[1] if data else None}
    events = [(t, 'ref', a, b, True, '1') for t, a, b in WAVES[ref_signal]]
    if data:
        events += [(t, 'data', a, b, True, '1') for t, a, b in WAVES[data[0]]]
    events.sort(key=lambda e: e[0])
    found = ref.violations(check, events, end_time=53)
    return 'x' if name == 'no_notifier' else ref.notifier_after('x', len(found))


def check_cell(body):
    return ('`timescale 1ns/1ns\n'
            'module checked(input wire clk, d, en, output wire q);\n'
            '  reg notifier;\n  assign q = d;\n'
            f'  specify\n    {body}\n  endspecify\nendmodule\n'
            'module top; reg clk = 0, d = 0; wire q; checked u(clk, d, 1\'b1, q);\n'
            '  initial begin #20 d = 1; #1 clk = 1; #1 d = 0; #1 clk = 0;\n'
            '    #30 $display("q %b notifier %b", q, u.notifier); end\nendmodule\n')


# Delayed arguments of $setuphold and $recrem (31.3.3, 31.4.3): the 8th
# and 9th, after the notifier and the two timestamp conditions.
DELAYED = {
    'none': ('', '', False, False),
    'reference': (', , , dclk', '', True, False),
    'data': (', , , , dd', '', False, True),
    'both': (', , , dclk, dd', '', True, True),
    'select': (', , , dclk, dv[1]', 'wire [1:0] dv; assign dv[0] = 1\'b0;', True, True),
}


def delayed_cell(check, delayed):
    tail, extra, reference, data = DELAYED[delayed]
    data_signal = 'dv[1]' if delayed == 'select' else 'dd'
    show = []
    if reference:
        show.append('" dclk=%b", u.dclk')
    if data:
        show.append(f'" dd=%b", u.{data_signal}')
    shown = ', '.join(show) if show else '""'
    return ('`timescale 1ns/1ns\n'
            'module checked(input wire clk, d, output wire q);\n'
            f'  reg notifier; wire dclk, dd; {extra}\n  assign q = dclk;\n'
            f'  specify\n    ${check}(posedge clk, d, 4, 4, notifier'
            f'{tail});\n  endspecify\nendmodule\n'
            'module top; reg clk = 0, d = 0; wire q; checked u(clk, d, q);\n'
            '  task show; $display("%0t", $time, ' + shown + '); endtask\n'
            '  initial begin #10 clk = 1; d = 1; #0 show();\n'
            "    #10 clk = 1'bx; d = 1'bz; #0 show();\n"
            "    #10 clk = 0; d = 0; #0 show(); end\nendmodule\n"), reference, data


def delayed_expected(reference, data):
    lines = []
    for time, clk, d in ((10, '1', '1'), (20, 'x', 'z'), (30, '0', '0')):
        line = str(time)
        if reference:
            line += ' dclk=' + clk
        if data:
            line += ' dd=' + d
        lines.append(line)
    return '\n'.join(lines) + '\n'


def shared_and_isolated():
    """One copy per pair across checks (31.9.1), in two instances."""
    source = ('`timescale 1ns/1ns\n'
              'module checked(input wire clk, d, r, output wire q);\n'
              '  reg notifier; wire dclk, dd, dr;\n  assign q = dclk & dd & dr;\n'
              '  specify\n'
              '    $setuphold(posedge clk, d, 4, 4, notifier, , , dclk, dd);\n'
              '    $recrem(posedge r, posedge clk, 4, 4, notifier, , , dr, dclk);\n'
              '    $width(posedge clk, 50, 0, notifier);\n'
              '  endspecify\nendmodule\n'
              'module top; reg c0 = 0, c1 = 0; wire q0, q1;\n'
              "  checked u0(c0, 1'b1, 1'b1, q0), u1(c1, 1'b1, 1'b1, q1);\n"
              '  initial begin #10 c0 = 1; #0 $display("%0t %b %b", $time, q0, q1);\n'
              '    #10 c1 = 1; #0 $display("%0t %b %b", $time, q0, q1); end\nendmodule\n')
    return source, '10 1 0\n20 1 1\n'


def unsupported():
    """(name, source, message): forms reported as not supported."""
    two = ('module checked(input wire clk, d, e);\n  reg notifier; wire dd;\n'
           '  specify\n'
           '    $setuphold(posedge clk, d, 4, 4, notifier, , , , dd);\n'
           '    $setuphold(posedge clk, e, 4, 4, notifier, , , , dd);\n'
           '  endspecify\nendmodule\n'
           'module top; reg clk = 0, d = 0, e = 0; checked u(clk, d, e); endmodule\n')
    yield 'two_originals', two, 'delayed timing-check signal named for two signals'
    variable = ('module checked(input wire clk, d);\n  reg notifier; logic dd;\n'
                '  specify\n    $setuphold(posedge clk, d, 4, 4, notifier, , , , dd);\n'
                '  endspecify\nendmodule\n'
                'module top; reg clk = 0, d = 0; checked u(clk, d); endmodule\n')
    yield 'variable', variable, 'delayed timing-check signal that is not a net'


def cases():
    for name, body in {**CHECKS, **FORMS}.items():
        source = check_cell(body)
        yield {'name': f'check_{name}_off', 'source': source, 'flags': ['--timing-checks=off'],
               'expected_stdout': 'q 0 notifier x\n'}
        yield {'name': f'check_{name}_on', 'source': source, 'flags': [],
               'expected_stdout': f'q 0 notifier {on_notifier(name)}\n'}
    for check in ('setuphold', 'recrem'):
        for delayed in DELAYED:
            source, reference, data = delayed_cell(check, delayed)
            yield {'name': f'delayed_{check}_{delayed}_off', 'source': source,
                   'flags': ['--timing-checks=off'],
                   'expected_stdout': delayed_expected(reference, data)}
            yield {'name': f'delayed_{check}_{delayed}_on', 'source': source, 'flags': [],
                   'expected_stdout': delayed_expected(reference, data)}
    source, expected = shared_and_isolated()
    yield {'name': 'delayed_shared_off', 'source': source, 'flags': ['--timing-checks=off'],
           'expected_stdout': expected}
    for name, source, message in unsupported():
        yield {'name': 'delayed_unsupported_' + name, 'source': source,
               'flags': ['--timing-checks=off'], 'expected_stdout': '', 'expected_exit': 2,
               'diagnostic': message}
    # --dump-sir lowers as a run does (CLI.md 2.2).
    source = check_cell(CHECKS['setuphold'])
    yield {'name': 'dump_sir_on', 'source': source, 'flags': ['--dump-sir'],
           'expected_stdout': None}
    yield {'name': 'dump_sir_off', 'source': source, 'flags': ['--dump-sir', '--timing-checks=off'],
           'expected_stdout': None}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    manifest = list(cases())
    for case in manifest:
        (args.output / (case['name'] + '.sv')).write_text(case['source'])
    (args.output / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    print(f'timing checks: exported {len(manifest)} cases')


if __name__ == '__main__':
    main()
