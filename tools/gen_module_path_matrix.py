#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Matrix of module-path destinations and their drivers (P6 M1).

Approved 2026-12-05: docs/notes/p6-module-paths-proposal.md sections 2 and 9,
UNSPECIFIED_BEHAVIOR.md O12. Step 1 of section 12: the drivers of a
destination inside its cell are resolved together and delayed as one driver;
drivers outside the cell are not delayed.

The matrix is kind of driver inside the cell x number of delays (1, 2, 3, 6,
12) x driver outside the cell (none, pullup, pulldown). Each kind is one
design that the runner runs on each tier. The expected changes come from
tools/module_path_reference.py, never from simulator output: the functional
value of each kind below is written from the clauses of its construct (28.4
gates, 28.5 three-state gates, 28.7 MOS switches, 29 UDPs, 10.3 continuous
assignments, 28.12 strength resolution), and the outside pull from 28.10 and
28.12.
"""

import argparse
import json
from pathlib import Path

import module_path_reference as reference

# Every source changes at these times, with pulses one tick wide at 41 and
# 161. The delays below stay between 3 and 16, so no change meets a deadline.
BASIC = [(20, 'a', '1'), (40, 'a', '0'), (41, 'a', '1'), (60, 'en', '0'), (80, 'a', '0'),
         (100, 'en', '1'), (120, 'b', '1'), (140, 'a', '1'), (160, 'b', '0'), (161, 'b', '1'),
         (180, 'en', '0'), (200, 'a', '0'), (220, 'en', '1')]
UNKNOWN = [(240, 'a', 'x'), (260, 'a', '1'), (280, 'en', 'x'), (300, 'a', '0'), (320, 'en', '1')]
END = 360
DELAYS = {
    1: {'a': (5,), 'en': (7,), 'b': (4,)},
    2: {'a': (5, 9), 'en': (7, 3), 'b': (4, 6)},
    3: {'a': (5, 9, 11), 'en': (7, 3, 13), 'b': (4, 6, 8)},
    6: {'a': (5, 9, 11, 4, 13, 6), 'en': (7, 3, 13, 9, 5, 12), 'b': (4, 6, 8, 10, 12, 14)},
    12: {'a': (5, 9, 11, 4, 13, 6, 3, 15, 8, 16, 14, 7),
         'en': (7, 3, 13, 9, 5, 12, 4, 14, 6, 15, 11, 10),
         'b': (4, 6, 8, 10, 12, 14, 3, 5, 7, 9, 11, 13)},
}
OUTSIDE = {'none': '', 'pullup': 'pullup', 'pulldown': 'pulldown'}


def inverse(v):
    return {'0': '1', '1': '0'}.get(v, 'x')


def buffer(v):
    return v if v in '01' else 'x'


def nand(a, b):
    if a == '0' or b == '0':
        return '1'
    return '0' if a == '1' and b == '1' else 'x'


def three_state(data, control, active):
    """28.5: a driven value, z, or with an unknown control L or H."""
    if control in '01':
        return buffer(data) if control == active else 'z'
    return {'0': 'L', '1': 'H'}.get(data, 'x')


def strong_weak(a, b):
    """28.12: (strong1, weak0) a beside (weak1, strong0) b, from 0 and 1."""
    return a if a == b else 'x'


def latch():
    """29.6: a level-sensitive latch, data `a` and enable `en`."""
    state = {'q': 'x'}

    def function(values):
        g, d = values['en'], values['a']
        if g == '1':
            state['q'] = d if d in '01' else 'x'
        elif g != '0':
            state['q'] = 'x'
        return state['q']
    return function


# name: (driver text inside the cell, extra modules, function factory,
# whether the sources take x, whether outside pulls apply)
KINDS = {
    'assign': ('assign q = a;', '', lambda: lambda v: buffer(v['a']), True, True),
    'gate': ('not g(q, a);', '', lambda: lambda v: inverse(v['a']), True, True),
    'nand': ('nand g(q, a, en);', '', lambda: lambda v: nand(v['a'], v['en']), True, True),
    'bufif1': ('bufif1 g(q, a, en);', '', lambda: lambda v: three_state(v['a'], v['en'], '1'),
               True, True),
    'two_three_state': ('bufif1 g1(q, a, en); bufif0 g0(q, b, en);', '',
                        lambda: lambda v: three_state(v['a'], v['en'], '1')
                        if v['en'] == '1' else three_state(v['b'], v['en'], '0'), False, True),
    'nmos': ('nmos g(q, a, en);', '', lambda: lambda v: three_state(v['a'], v['en'], '1'),
             False, True),
    'udp': ('inverter_udp g(q, a);',
            'primitive inverter_udp(output o, input i);\n  table 0 : 1; 1 : 0; endtable\n'
            'endprimitive\n', lambda: lambda v: inverse(v['a']), True, True),
    'udp_latch': ('latch_udp g(q, a, en);',
                  'primitive latch_udp(output reg q, input d, g);\n'
                  '  table ? 0 : ? : - ; 0 1 : ? : 0 ; 1 1 : ? : 1 ; endtable\nendprimitive\n',
                  latch, True, True),
    'child': ('inverter_child c(a, q);',
              'module inverter_child(input a, output q); not g(q, a); endmodule\n',
              lambda: lambda v: inverse(v['a']), True, True),
    'grandchild': ('outer_child c(a, q);',
                   'module inner_child(input a, output q); assign q = ~a; endmodule\n'
                   'module outer_child(input a, output q); inner_child i(a, q); endmodule\n',
                   lambda: lambda v: inverse(v['a']), True, True),
    'strengths': ('assign (strong1, weak0) q = a; assign (weak1, strong0) q = b;', '',
                  lambda: lambda v: strong_weak(v['a'], v['b']), False, False),
}


def seen(published, outside):
    """The four-state value of the net: the cell's strong driver and a pull."""
    if outside == 'none' or published in '01x':
        return reference.logic(published)
    pull = '1' if outside == 'pullup' else '0'
    if published == 'z':
        return pull
    # L or H: the pull agrees with one end of the range or widens it.
    return pull if (published, pull) in (('L', '0'), ('H', '1')) else 'x'


def expected(kind, count, outside):
    _, _, factory, unknown, _ = KINDS[kind]
    changes = BASIC + (UNKNOWN if unknown else [])
    paths = [{'source': s, 'edge': 'any', 'delays': reference.table(DELAYS[count][s])}
             for s in ('a', 'en', 'b')]
    out = reference.run({'a': '0', 'en': '1', 'b': '0'}, changes, factory(), paths)
    lines, now = [], 'x'
    for time, value in out:
        value = seen(value, outside)
        if value != now:
            lines.append((time, value))
            now = value
    return lines


def design(kind):
    driver, extra, _, unknown, pulls = KINDS[kind]
    modules = ['`timescale 1ns/1ns', extra.rstrip('\n')] if extra else ['`timescale 1ns/1ns']
    for count, delays in DELAYS.items():
        paths = ''.join(f'    ({s} => q) = ({", ".join(map(str, delays[s]))});\n'
                        for s in ('a', 'en', 'b'))
        modules.append(f'module cell_{count}(input a, en, b, output q);\n  {driver}\n'
                       f'  specify\n{paths}  endspecify\nendmodule')
    body = ['module top;', "  reg a = 1'b0, en = 1'b1, b = 1'b0;"]
    lines = []
    k = 0
    for count in DELAYS:
        for outside, primitive in OUTSIDE.items():
            if outside != 'none' and not pulls:
                continue
            name = f'{kind}_{count}_{outside}'
            body.append(f'  wire q{k}; cell_{count} u{k}(a, en, b, q{k});')
            if primitive:
                body.append(f'  {primitive} p{k}(q{k});')
            body.append(f'  always @(q{k}) $display("{name} %0t %b", $time, q{k});')
            lines += [f'{name} {time} {value}' for time, value in expected(kind, count, outside)]
            k += 1
    script, now = [], 0
    for time, source, value in BASIC + (UNKNOWN if unknown else []):
        script.append(f"    #{time - now} {source} = 1'b{value};")
        now = time
    body += ['  initial begin', *script, f'    #{END - now} $display("done");', '  end',
             'endmodule']
    lines.append('done')
    return '\n'.join(modules + body) + '\n', lines


def separate():
    """Cases with expectations written from the clauses by hand."""
    # A cell nested in a cell (O12): the inner cell's published value is a
    # driver inside the outer one, which publishes it no earlier than its
    # arrival and no earlier than its own path's deadline (specify contract 3).
    for inner, outer, times in ((5, 3, (5, 15)), (2, 6, (6, 16))):
        yield (f'nested_{inner}_{outer}',
               '`timescale 1ns/1ns\n'
               'module inner_cell(input a, output q); not g(q, a);\n'
               f'  specify (a => q) = {inner}; endspecify endmodule\n'
               'module outer_cell(input a, output q); inner_cell i(a, q);\n'
               f'  specify (a => q) = {outer}; endspecify endmodule\n'
               "module top; reg a = 1'b0; wire q; outer_cell u(a, q);\n"
               '  always @(q) $display("%0t %b", $time, q);\n'
               "  initial begin #10 a = 1'b1; #20 $display(\"done\"); end\nendmodule\n",
               f'{times[0]} 1\n{times[1]} 0\ndone\n')
    # No driver inside the cell: the path has nothing to delay, and the net
    # takes its driver outside at once.
    yield ('outside_only',
           '`timescale 1ns/1ns\nmodule empty_cell(input a, output q);\n'
           '  specify (a => q) = 3; endspecify\nendmodule\n'
           "module top; reg a = 1'b0, d = 1'b0; wire q; empty_cell u(a, q); assign q = d;\n"
           '  always @(q) $display("%0t %b", $time, q);\n'
           "  initial begin #10 a = 1'b1; #10 d = 1'b1; #10 $display(\"done\"); end\n"
           'endmodule\n', '0 0\n20 1\ndone\n')


def cases():
    for kind in KINDS:
        source, lines = design(kind)
        yield {'name': 'drivers_' + kind, 'source': source, 'expected_lines': lines}
    for name, source, stdout in separate():
        yield {'name': 'drivers_' + name, 'source': source, 'expected_stdout': stdout}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    manifest = list(cases())
    for case in manifest:
        (args.output / (case['name'] + '.sv')).write_text(case['source'])
    (args.output / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    print(f'module-path drivers: exported {len(manifest)} cases')


if __name__ == '__main__':
    main()
