#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Matrices of module paths of every form (P6 M1).

Approved 2026-12-05: docs/notes/p6-module-paths-proposal.md sections 2, 3
and 9, UNSPECIFIED_BEHAVIOR.md O12. Step 1 of section 12: the drivers of a
destination inside its cell are resolved together and delayed as one driver;
drivers outside the cell are not delayed. Step 2: vector and select
terminals (vectors() below). Step 3: inout destinations and sources, and
terminals named through an interface port, with or without a modport
(ACCESSES below); the interface's own drivers are outside the cell. Step 4:
output variables, delayed where their value leaves the cell through the
port (VARIABLE_KINDS below); inside the cell the variable is undelayed.
Step 5: paths declared twice, and ifnone beside an unconditional
edge-sensitive path (TWICE below). Nets of one interface instance that the
paths of several modules name through their ports (#201; shared() below):
each module has its own declaration of the net.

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
import re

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


# How the cell reaches its terminals (section 4 of the proposal): ports as
# 30.4.2 names them, an inout destination, and the nets of an interface
# instance through an interface port (an inout) or a modport. With an
# interface port, the outside pull is the interface's own driver; with a
# modport, a pull primitive in the top.
ACCESSES = ('ports', 'inout', 'interface', 'modport')
INTERFACE = ('interface bus #(parameter int PULL = 0);\n  wire a, en, b, q;\n'
             "  if (PULL == 1) begin : up assign (pull0, pull1) q = 1'b1; end\n"
             "  else if (PULL == 2) begin : down assign (pull0, pull1) q = 1'b0; end\n"
             '  modport leaf(input a, en, b, output q);\nendinterface')


def through_port(text):
    """The cell's text with its terminals named through the port p."""
    return re.sub(r'\b(a|en|b|q)\b', r'p.\1', text)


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


def design(kind, access='ports'):
    driver, extra, _, unknown, pulls = KINDS[kind]
    modules = ['`timescale 1ns/1ns', extra.rstrip('\n')] if extra else ['`timescale 1ns/1ns']
    counts = DELAYS if access == 'ports' else (1, 6)
    via = access in ('interface', 'modport')
    if via:
        modules.append(INTERFACE)
    header = {'ports': 'input a, en, b, output q', 'inout': 'input a, en, b, inout q',
              'interface': 'bus p', 'modport': 'bus.leaf p'}[access]
    for count in counts:
        delays = DELAYS[count]
        paths = ''.join(f'    ({s} => q) = ({", ".join(map(str, delays[s]))});\n'
                        for s in ('a', 'en', 'b'))
        text = f'  {driver}\n  specify\n{paths}  endspecify\n'
        modules.append(f'module cell_{count}({header});\n' + (through_port(text) if via else text) +
                       'endmodule')
    body = ['module top;', "  reg a = 1'b0, en = 1'b1, b = 1'b0;"]
    lines = []
    k = 0
    for count in counts:
        for outside, primitive in OUTSIDE.items():
            if outside != 'none' and not pulls:
                continue
            name = f'{kind}_{count}_{outside}'
            q = f'bi{k}.q' if via else f'q{k}'
            if via:
                pull = list(OUTSIDE).index(outside) if access == 'interface' else 0
                body.append(f'  bus #({pull}) bi{k}(); assign bi{k}.a = a; assign bi{k}.en = en; '
                            f'assign bi{k}.b = b; cell_{count} u{k}(bi{k});')
            else:
                body.append(f'  wire q{k}; cell_{count} u{k}(a, en, b, q{k});')
            if primitive and access != 'interface':
                body.append(f'  {primitive} p{k}({q});')
            body.append(f'  always @({q}) $display("{name} %0t %b", $time, {q});')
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
    # An inout source: its events are its net's changes, whichever side
    # drives them (O12). Driven outside, then inside the cell; the inside
    # driver of a net that is no path's destination is not delayed.
    yield ('inout_source_outside',
           '`timescale 1ns/1ns\nmodule io_cell(inout io, output q); assign q = io;\n'
           '  specify (io => q) = 3; endspecify endmodule\n'
           "module top; reg d = 1'b0; wire io, q; assign io = d; io_cell u(io, q);\n"
           '  always @(q) $display("%0t %b", $time, q);\n'
           "  initial begin #10 d = 1'b1; #10 $display(\"done\"); end\nendmodule\n",
           '3 0\n13 1\ndone\n')
    yield ('inout_source_inside',
           '`timescale 1ns/1ns\nmodule io_cell(input a, inout io, output q);\n'
           '  assign io = a; assign q = io;\n  specify (io => q) = 3; endspecify endmodule\n'
           "module top; reg a = 1'b0; wire io, q; assign (weak0, weak1) io = 1'b1;\n"
           '  io_cell u(a, io, q);\n  always @(q) $display("%0t %b", $time, q);\n'
           "  initial begin #10 a = 1'b1; #10 $display(\"done\"); end\nendmodule\n",
           '3 0\n13 1\ndone\n')
    # An inout that is the destination of one path and the source of
    # another: the second path sees the first one's publication.
    yield ('inout_both',
           '`timescale 1ns/1ns\nmodule io_cell(input a, inout io, output q);\n'
           '  assign io = a; assign q = ~io;\n'
           '  specify (a => io) = 3; (io => q) = 4; endspecify endmodule\n'
           "module top; reg a = 1'b0; wire io, q; io_cell u(a, io, q);\n"
           '  always @(io) $display("%0t io %b", $time, io);\n'
           '  always @(q) $display("%0t q %b", $time, q);\n'
           "  initial begin #10 a = 1'b1; #10 $display(\"done\"); end\nendmodule\n",
           '3 io 0\n7 q 1\n13 io 1\n17 q 0\ndone\n')
    # Bits of interface nets through a port: `=>` from the right ends, `*>`
    # from d[3] to both bits of q[3:2].
    yield ('interface_vector',
           '`timescale 1ns/1ns\ninterface vbus; wire [3:0] d, q; endinterface\n'
           'module v_cell(vbus p); assign p.q = ~p.d;\n'
           '  specify (p.d[1:0] => p.q[1:0]) = 3; (p.d[3] *> p.q[3:2]) = 5; endspecify\n'
           'endmodule\n'
           "module top; reg [3:0] d = 4'b0000; vbus bi(); assign bi.d = d; v_cell u(bi);\n"
           '  always @(bi.q) if ($time > 5) $display("%0t %b", $time, bi.q);\n'
           "  initial begin #10 d = 4'b0001; #10 d = 4'b1001; #10 $display(\"done\"); end\n"
           'endmodule\n', '13 1110\n25 0110\ndone\n')


# Step 2: one path per cell between 4-bit terminals, as physical bit ranges
# (lsb, width): connection, source, destination, edge. The cell's
# functional value is q = a ^ rotl(a, 1), so that every destination bit
# changes with two source bits and the bit pairing shows in the deadlines.
VECTOR_PATHS = [
    ('=>', (0, 4), (0, 4), 'any'),
    ('=>', (1, 2), (0, 2), 'any'),
    ('=>', (3, 1), (2, 1), 'any'),
    ('=>', (0, 2), (2, 2), 'any'),
    ('*>', (0, 4), (0, 4), 'any'),
    ('*>', (1, 2), (3, 1), 'any'),
    ('*>', (2, 1), (0, 3), 'any'),
    ('*>', (0, 4), (1, 2), 'any'),
    ('*>', (0, 4), (0, 4), 'posedge'),
    ('*>', (1, 2), (2, 2), 'posedge'),
    ('=>', (2, 1), (0, 1), 'posedge'),
    ('*>', (1, 3), (0, 2), 'negedge'),
]
# Changes in pairs one tick apart, twenty ticks between pairs; the delays
# stay between 3 and 8, so no change meets a deadline.
VECTOR_CHANGES = [(20, 0, '1'), (21, 2, '1'), (40, 1, '1'), (41, 0, '0'), (60, 3, '1'),
                  (61, 1, '0'), (80, 2, '0'), (81, 3, '0'), (100, 0, 'x'), (101, 1, '1'),
                  (120, 0, '1'), (121, 2, '1'), (140, 1, '0'), (141, 3, '1'), (160, 2, 'x'),
                  (161, 0, '0'), (180, 2, '0'), (181, 1, '1')]
VECTOR_END = 200


def xor(a, b):
    return 'x' if 'x' in (a, b) else str(int(a) ^ int(b))


def spell(name, lsb, width, kind, ascending):
    """A terminal over bits lsb..lsb+width-1 of a 4-bit net declared [3:0],
    or [0:3] when ascending, in one of the spellings of 30.4.2."""
    def index(bit):
        return 3 - bit if ascending else bit
    if kind == 'whole':
        return name
    if kind == 'bit':
        return f'{name}[{index(lsb)}]'
    left, right = index(lsb + width - 1), index(lsb)
    if kind == 'part':
        return f'{name}[{left}:{right}]'
    if kind == 'up':
        return f'{name}[{min(left, right)}+:{width}]'
    return f'{name}[{max(left, right)}-:{width}]'


def spellings(width):
    if width == 4:
        return ['whole', 'part', 'up', 'down']
    return ['bit', 'part', 'up'] if width == 1 else ['part', 'up', 'down']


def vectors():
    for ascending in (False, True):
        modules, body, lines = ['`timescale 1ns/1ns'], ['module top;', "  reg [3:0] a = 4'b0000;"], []
        k = 0
        for n, (connection, source, destination, edge) in enumerate(VECTOR_PATHS):
            rise, fall = 3 + n % 4, 5 + (3 * n) % 4
            for s in range(3):
                src = spellings(source[1])[s % len(spellings(source[1]))]
                dst = spellings(destination[1])[(s + 1) % len(spellings(destination[1]))]
                declared = '[0:3]' if ascending else '[3:0]'
                qualifier = '' if edge == 'any' else edge + ' '
                modules.append(
                    f'module vcell_{k}(input wire {declared} a, output wire {declared} q);\n'
                    '  assign q = a ^ ((a << 1) | (a >> 3));\n'
                    f'  specify ({qualifier}{spell("a", *source, src, ascending)} {connection} '
                    f'{spell("q", *destination, dst, ascending)}) = ({rise}, {fall}); endspecify\n'
                    'endmodule')
                name = f'v{k}'
                body.append(f'  wire [3:0] q{k}; vcell_{k} u{k}(a, q{k});')
                for bit in range(4):
                    body.append(f'  always @(q{k}[{bit}]) if ($time > 0) '
                                f'$display("{name} {bit} %0t %b", $time, q{k}[{bit}]);')
                    paths = []
                    if destination[0] <= bit < destination[0] + destination[1]:
                        offset = bit - destination[0]
                        bits = [f'a{source[0] + i}' for i in range(source[1])]
                        if edge == 'any' and connection == '=>':
                            bits = [bits[offset]]
                        paths.append({'source': bits, 'edge': edge,
                                      'delays': reference.table((rise, fall))})
                    # The cell's input net starts at x and takes the top's
                    # 0 at time 0: a negedge of every bit (9.4.2).
                    out = reference.run({f'a{i}': 'x' for i in range(4)},
                                        [(0, f'a{i}', '0') for i in range(4)] +
                                        [(t, f'a{b}', v) for t, b, v in VECTOR_CHANGES],
                                        lambda v, b=bit: xor(v[f'a{b}'], v[f'a{(b - 1) % 4}']),
                                        paths)
                    now = 'x'
                    for time, value in out:
                        value = reference.logic(value)
                        if time > 0 and value != now:
                            lines.append(f'{name} {bit} {time} {value}')
                        now = value
                k += 1
        script, now = [], 0
        for time, bit, value in VECTOR_CHANGES:
            script.append(f"    #{time - now} a[{bit}] = 1'b{value};")
            now = time
        body += ['  initial begin', *script, f'    #{VECTOR_END - now} $display("done");', '  end',
                 'endmodule']
        lines.append('done')
        yield ('vectors_' + ('ascending' if ascending else 'descending'),
               '\n'.join(modules + body) + '\n', lines)


# Step 4 (section 4 of the proposal, O12): the cell's output is a variable
# that a procedure or a continuous assignment writes. The value leaves the
# cell through its port with strong strength, as a port connection from a
# variable drives (23.3.3), to a net beside an outside pull, or to a
# four-state or a two-state variable. The delayed value has four states,
# whatever the variable's type: it is unknown until its first publication
# (specify contract 2); a two-state variable outside converts it (6.11.2).
def choose(condition, a, b):
    """11.4.11, Table 11-20: an unknown condition merges the operands."""
    if condition == '1':
        return a
    if condition == '0':
        return b
    return a if a == b and a in '01' else 'x'


def either(a, b):
    """11.4.2: the logical or of two four-state bits."""
    if '1' in (a, b):
        return '1'
    return '0' if a == b == '0' else 'x'


def enabled():
    """always_latch with `if (en) q = a;`: an unknown condition is false (12.4)."""
    state = {'q': 'x'}

    def function(values):
        if values['en'] == '1':
            state['q'] = values['a']
        return state['q']
    return function


def flip_flop():
    """always @(posedge en) q <= a; posedge as 9.4.2 lists it."""
    state = {'q': 'x', 'en': '0'}

    def function(values):
        before, state['en'] = state['en'], values['en']
        if before + values['en'] in reference.POSEDGE:
            state['q'] = values['a']
        return state['q']
    return function


# name: (type of q, its writer, function factory)
VARIABLE_KINDS = {
    'comb': ('logic', 'always_comb q = a;', lambda: lambda v: v['a']),
    'comb_nand': ('logic', 'always_comb q = ~(a & en);',
                  lambda: lambda v: nand(v['a'], v['en'])),
    'comb_mux': ('logic', 'always_comb q = en ? a : b;',
                 lambda: lambda v: choose(v['en'], v['a'], v['b'])),
    'comb_three_state': ('logic', "always_comb q = en ? a : 1'bz;",
                         lambda: lambda v: choose(v['en'], v['a'], 'z')),
    'latch': ('logic', 'always_latch if (en) q = a;', enabled),
    'assign': ('logic', 'assign q = a | b;', lambda: lambda v: either(v['a'], v['b'])),
    'two_state': ('bit', 'always_comb q = a & en;',
                  lambda: lambda v: '1' if v['a'] == v['en'] == '1' else '0'),
    'flip_flop': ('logic', 'always @(posedge en) q <= a;', flip_flop),
}
# The flip-flop's clock starts at 0, and rises from 0, x and to x.
FLIP_FLOP_CHANGES = [(20, 'a', '1'), (40, 'en', '1'), (60, 'en', '0'), (80, 'a', '0'),
                     (81, 'a', '1'), (100, 'en', '1'), (120, 'en', '0'), (140, 'a', '0'),
                     (160, 'en', '1'), (180, 'en', '0'), (200, 'en', 'x'), (220, 'en', '0'),
                     (240, 'a', 'x'), (260, 'en', '1'), (280, 'en', '0'), (300, 'a', '1'),
                     (320, 'en', 'x'), (340, 'en', '1')]
VARIABLE_DESTINATIONS = ('none', 'pullup', 'pulldown', 'variable', 'bit')


def variable_design(kind):
    declaration, writer, factory = VARIABLE_KINDS[kind]
    edge = kind == 'flip_flop'
    initial = {'a': '0', 'en': '0' if edge else '1', 'b': '0'}
    changes = FLIP_FLOP_CHANGES if edge else BASIC + UNKNOWN
    modules = ['`timescale 1ns/1ns']
    for count, delays in DELAYS.items():
        if edge:
            paths = f'    (posedge en => (q +: a)) = ({", ".join(map(str, delays["en"]))});\n'
        else:
            paths = ''.join(f'    ({s} => q) = ({", ".join(map(str, delays[s]))});\n'
                            for s in ('a', 'en', 'b'))
        modules.append(f'module cell_{count}(input a, en, b, output {declaration} q);\n'
                       f'  {writer}\n  specify\n{paths}  endspecify\nendmodule')
    body = ['module top;', f"  reg a = 1'b0, en = 1'b{initial['en']}, b = 1'b0;"]
    lines = []
    k = 0
    for count, delays in DELAYS.items():
        if edge:
            paths = [{'source': 'en', 'edge': 'posedge', 'delays': reference.table(delays['en'])}]
        else:
            paths = [{'source': s, 'edge': 'any', 'delays': reference.table(delays[s])}
                     for s in ('a', 'en', 'b')]
        out = reference.run(dict(initial), changes, factory(), paths)
        for outside in VARIABLE_DESTINATIONS:
            name = f'{kind}_{count}_{outside}'
            if outside in ('variable', 'bit'):
                body.append(f'  {"logic" if outside == "variable" else "bit"} q{k}; '
                            f'cell_{count} u{k}(a, en, b, q{k});')
            else:
                body.append(f'  wire q{k}; cell_{count} u{k}(a, en, b, q{k});')
                if OUTSIDE[outside]:
                    body.append(f'  {OUTSIDE[outside]} p{k}(q{k});')
            body.append(f'  always @(q{k}) if ($time > 0) '
                        f'$display("{name} %0t %b", $time, q{k});')

            def see(value):
                if outside == 'bit':
                    return value if value in '01' else '0'
                return seen(value, 'none' if outside == 'variable' else outside)
            now = see('x')
            for time, value in out:
                value = see(value)
                if value != now:
                    lines.append(f'{name} {time} {value}')
                    now = value
            k += 1
    script, now = [], 0
    for time, source, value in changes:
        script.append(f"    #{time - now} {source} = 1'b{value};")
        now = time
    body += ['  initial begin', *script, f'    #{END - now} $display("done");', '  end',
             'endmodule']
    lines.append('done')
    return '\n'.join(modules + body) + '\n', lines


def variable_separate():
    """Step 4 cases with expectations written from the clauses by hand."""
    # Inside the cell the variable keeps its procedural meaning (10.4.1):
    # the net r that it drives and a hierarchical reference see it at
    # once; the port publishes it 3 later. With nothing connected to the
    # port there is nothing to delay.
    cell = ('`timescale 1ns/1ns\n'
            'module var_cell(input a, output logic q, output r); always_comb q = ~a;\n'
            '  assign r = q;\n  specify (a => q) = 3; endspecify endmodule\n')
    show = '$display("%0t q=%b r=%b u.q=%b", $time, q, r, u.q)'
    yield ('variable_inside',
           cell + "module top; reg a = 1'b0; wire q, r; var_cell u(a, q, r);\n"
           f"  initial begin #1 {show}; #3 {show}; #6 a = 1'b1; #1 {show}; #3 {show}; end\n"
           'endmodule\n',
           '1 q=x r=1 u.q=1\n4 q=1 r=1 u.q=1\n11 q=1 r=0 u.q=0\n14 q=0 r=0 u.q=0\n')
    show = '$display("%0t r=%b u.q=%b", $time, r, u.q)'
    yield ('variable_unconnected',
           cell + "module top; reg a = 1'b0; wire r; var_cell u(a, , r);\n"
           f"  initial begin #1 {show}; #9 a = 1'b1; #1 {show}; end\nendmodule\n",
           '1 r=1 u.q=1\n11 r=0 u.q=0\n')
    # A variable cell in a cell whose destination is a net or a variable:
    # the outer cell publishes the inner one's value no earlier than its
    # arrival and no earlier than its own path's deadline (contract 3).
    for outer_type in ('wire', 'logic'):
        for inner, outer, times in ((5, 3, (5, 15)), (2, 6, (6, 16))):
            yield (f'variable_nested_{outer_type}_{inner}_{outer}',
                   '`timescale 1ns/1ns\n'
                   'module inner_cell(input a, output logic q); always_comb q = ~a;\n'
                   f'  specify (a => q) = {inner}; endspecify endmodule\n'
                   f'module outer_cell(input a, output {outer_type} q); inner_cell i(a, q);\n'
                   f'  specify (a => q) = {outer}; endspecify endmodule\n'
                   "module top; reg a = 1'b0; wire q; outer_cell u(a, q);\n"
                   '  always @(q) $display("%0t %b", $time, q);\n'
                   "  initial begin #10 a = 1'b1; #20 $display(\"done\"); end\nendmodule\n",
                   f'{times[0]} 1\n{times[1]} 0\ndone\n')
    # Bits of a vector variable: bit 1 has no path and leaves at once.
    yield ('variable_vector',
           '`timescale 1ns/1ns\n'
           'module vec_cell(input a, output logic [2:0] q); always_comb q = {a, ~a, a};\n'
           '  specify (a => q[0]) = 3; (a => q[2]) = 5; endspecify endmodule\n'
           "module top; reg a = 1'b0; wire [2:0] v; vec_cell u(a, v);\n"
           '  always @(v) if ($time > 0) $display("%0t %b", $time, v);\n'
           "  initial begin #10 a = 1'b1; #10 a = 1'b0; #10 $display(\"done\"); end\n"
           'endmodule\n',
           '3 x10\n5 010\n10 000\n13 001\n15 101\n20 111\n23 110\n25 010\ndone\n')
    # The port drives the net with strong strength (28.12): a weak driver
    # outside loses to it, a strong one of the other value makes x.
    show = '$display("%0t %v %v", $time, q1, q2)'
    yield ('variable_strength',
           '`timescale 1ns/1ns\n'
           'module var_cell(input a, output logic q); always_comb q = a;\n'
           '  specify (a => q) = 3; endspecify endmodule\n'
           "module top; reg a = 1'b0; wire q1, q2; var_cell u1(a, q1); var_cell u2(a, q2);\n"
           "  assign (weak0, weak1) q1 = 1'b1; assign q2 = 1'b1;\n"
           f"  initial begin #1 {show}; #3 {show}; #6 a = 1'b1; #4 {show}; end\nendmodule\n",
           '1 StX StX\n4 St0 StX\n14 St1 St1\n')


# Step 5 (section 5 of the proposal, O12): a path declared twice is two
# paths, and of the paths that apply the smallest delay wins (30.5.3). The
# declarations of one edge-sensitive path differ in their edge (30.4.4.3),
# so a rising source has a posedge and an edge path that both apply. An
# ifnone path ignores an unconditional edge-sensitive path for the same
# terminals; with no conditional path it acts as a simple path (30.4.4.4),
# so the reference takes it as one. The source starts unknown and becomes 0
# at time 0, the cell's input going from x to 0: a negedge (9.4.2).
# form: [(edge, delays key)], the paths as declared, in order.
TWICE = {
    'simple': [('', 'a'), ('', 'b')],
    'simple_same': [('', 'a'), ('', 'a')],
    'edge': [('posedge ', 'a'), ('edge ', 'b'), ('negedge ', 'en')],
    'ifnone_edge': [('posedge ', 'a'), ('ifnone', 'b')],
    'ifnone_edge_twice': [('posedge ', 'a'), ('ifnone', 'b'), ('edge ', 'en'),
                          ('ifnone', 'a')],
}
TWICE_CHANGES = [(0, 'a', '0')] + [c for c in BASIC + UNKNOWN if c[1] == 'a']
EDGE_NAMES = {'': 'any', 'ifnone': 'any', 'posedge ': 'posedge', 'negedge ': 'negedge',
              'edge ': 'edge'}


def twice_design(form):
    modules = ['`timescale 1ns/1ns']
    body = ['module top;', "  reg a = 1'b0;"]
    lines = []
    for k, (count, delays) in enumerate(DELAYS.items()):
        text = ''
        for edge, key in TWICE[form]:
            written = ', '.join(map(str, delays[key]))
            text += (f'    ifnone (a => q) = ({written});\n' if edge == 'ifnone'
                     else f'    ({edge}a => q) = ({written});\n')
        modules.append(f'module cell_{count}(input a, output q);\n  assign q = a;\n'
                       f'  specify\n{text}  endspecify\nendmodule')
        name = f'{form}_{count}'
        body.append(f'  wire q{k}; cell_{count} u{k}(a, q{k});')
        body.append(f'  always @(q{k}) $display("{name} %0t %b", $time, q{k});')
        paths = [{'source': 'a', 'edge': EDGE_NAMES[edge],
                  'delays': reference.table(delays[key])} for edge, key in TWICE[form]]
        out = reference.run({'a': 'x'}, TWICE_CHANGES, lambda v: buffer(v['a']), paths)
        now = 'x'
        for time, value in out:
            if value != now:
                lines.append(f'{name} {time} {value}')
                now = value
    script, now = [], 0
    for time, source, value in TWICE_CHANGES[1:]:
        script.append(f"    #{time - now} {source} = 1'b{value};")
        now = time
    body += ['  initial begin', *script, f'    #{END - now} $display("done");', '  end',
             'endmodule']
    lines.append('done')
    return '\n'.join(modules + body) + '\n', lines


def twice_separate():
    """An ifnone path beside an unconditional edge-sensitive path and a
    conditional one: the condition, not the edge-sensitive path, turns the
    ifnone path off (30.4.4.4). en is 0 until 50."""
    yield ('ifnone_edge_conditional',
           '`timescale 1ns/1ns\n'
           'module path_cell(input a, en, output q); assign q = a;\n'
           '  specify (posedge a => q) = 3; if (en) (a => q) = 7; ifnone (a => q) = 5;\n'
           '  endspecify\nendmodule\n'
           "module top; reg a = 1'b0, en = 1'b0; wire q; path_cell u(a, en, q);\n"
           '  always @(q) $display("%0t %b", $time, q);\n'
           "  initial begin #20 a = 1'b1; #20 a = 1'b0; #10 en = 1'b1; #10 a = 1'b1;\n"
           "    #20 a = 1'b0; #20 $display(\"done\"); end\nendmodule\n",
           '5 0\n23 1\n45 0\n63 1\n87 0\ndone\n')


# Section 7: forms that the standard does not allow. slang reports a select
# that is not constant itself (slang ee345d42), before kirimasim's check.
SELECT_ERROR = "reference to non-constant variable 'i' is not allowed in a constant expression"
EDGE_ERROR = 'parallel edge-sensitive module path to more than one bit (IEEE 1800-2023 30.4.3)'
IFNONE_ERROR = 'ifnone module path with an edge (IEEE 1800-2023 30.4.4.4)'
IFNONE_SOURCE_ERROR = 'ifnone specify path cannot be an edge-sensitive path'
ERRORS = {
    # A.7.3: the select of a terminal is a constant range expression.
    'select_source': ('(a[i] *> q) = 3;', SELECT_ERROR),
    'select_destination': ('(a *> q[i]) = 3;', SELECT_ERROR),
    'select_indexed_base': ('(a[i -: 1] *> q) = 3;', SELECT_ERROR),
    # 30.4.3: a parallel edge-sensitive path ends at a scalar or a bit-select.
    'parallel_edge_vector': ('(posedge a => q) = 3;', EDGE_ERROR),
    'parallel_edge_part': ('(negedge a[1:0] => q[1:0]) = 3;', EDGE_ERROR),
    # 30.4.4.4, A.7.4: an ifnone path is a simple path, and an edge makes a
    # path edge-sensitive, with a data source or without one (Syntax 30-4).
    # slang reports the paths with a data source, kirimasim the others.
    'ifnone_edge_full': ('ifnone (posedge a *> q) = 3;', IFNONE_ERROR),
    'ifnone_edge_parallel': ('ifnone (negedge a[0] => q[0]) = 3;', IFNONE_ERROR),
    'ifnone_edge_any_polarity': ('ifnone (edge a[1] -=> q[1]) = 3;', IFNONE_ERROR),
    'ifnone_edge_source': ('ifnone (posedge a[1] => (q[1] : a[1])) = 3;', IFNONE_SOURCE_ERROR),
    'ifnone_edge_full_source': ('ifnone (negedge a *> (q +: a)) = 3;', IFNONE_SOURCE_ERROR),
}


# A variable of an interface is no port (A.7.3), so it is no terminal; slang
# reports it (slang ee345d42), where kirimasim reported it unsupported
# (section 1 of the proposal).
UNSUPPORTED = {}
SOURCE_ERRORS = {
    'interface_variable': ('`timescale 1ns/1ns\ninterface vbus; wire a; logic q; endinterface\n'
                           'module v_cell(vbus p); assign p.q = p.a;\n'
                           '  specify (p.a => p.q) = 3; endspecify endmodule\n'
                           'module top; vbus bi(); v_cell u(bi); endmodule\n',
                           "'q' has ref access and cannot be used as a terminal in a specify block"),
}


def errors():
    for name, (path, diagnostic) in ERRORS.items():
        yield name, ('`timescale 1ns/1ns\n'
                     'module path_cell(input wire [1:0] a, input wire [0:0] i, output wire [1:0] q);\n'
                     f'  assign q = a;\n  specify {path} endspecify\nendmodule\n'
                     "module top; reg [1:0] a = 0; reg [0:0] i = 0; wire [1:0] q;\n"
                     '  path_cell u(a, i, q);\nendmodule\n'), diagnostic


# #201: an interface net named by the paths of several modules, each through
# its own port. d changes at 0, 10 and 20; a net that a path publishes is x
# until its first deadline and then follows d after the sum of the delays
# on its way. Sampled at k + 0.5 ns, away from every change.
SHARED_ACCESSES = ('port', 'modport', 'mixed')


def shared_value(at, delay):
    if delay is None:
        delay = 0
    if at < delay:
        return 'x'
    return '1' if 10 <= at - delay < 20 else '0'


def shared_design(cells, instances, observed, top_drives_y=False):
    """cells: module texts; instances: instance lines in order; observed:
    (label, expression, delay) for each sampled net."""
    shows = ', '.join(expr for _, expr, _ in observed)
    fmt = ' '.join(f'{label}=%b' for label, _, _ in observed)
    source = ('`timescale 1ns/100ps\n'
              'interface bus;\n  wire a, y, z;\n'
              '  modport wm(input a, output y);\n  modport mm(input y, output z);\n'
              '  modport rm(input y);\n  modport zm(input z);\nendinterface\n' +
              ''.join(cells) +
              "module top;\n  bus b();\n  reg d = 1'b0;\n  wire o, o1, o2;\n" +
              ('  assign b.y = d;\n' if top_drives_y else '  assign b.a = d;\n') +
              ''.join(f'  {line}\n' for line in instances) +
              '  initial begin\n    #0.5;\n    repeat (30) begin\n'
              f'      $display("%0.1f {fmt}", $realtime, {shows});\n      #1;\n'
              '    end\n  end\n'
              "  initial begin #10 d = 1'b1; #10 d = 1'b0; end\nendmodule\n")
    lines = []
    for k in range(30):
        at = k + 0.5
        values = ' '.join(f'{label}={shared_value(at, delay)}' for label, _, delay in observed)
        lines.append(f'{at:.1f} {values}')
    return source, '\n'.join(lines) + '\n'


def shared():
    def port(access, plain, modport):
        return {'port': plain, 'modport': modport, 'mixed': None}[access]
    writer = {'port': 'module w(bus b);', 'modport': 'module w(bus.wm b);'}
    reader = {'port': 'module r(bus b, output wire o);',
              'modport': 'module r(bus.rm b, output wire o);'}
    for access in SHARED_ACCESSES:
        # The mixed access names the net through a modport in the writer and
        # through a plain interface port in the reader.
        w_head = writer['modport' if access in ('modport', 'mixed') else 'port']
        r_head = reader['port' if access in ('port', 'mixed') else 'modport']
        cells = [f'{w_head} assign b.y = b.a;\n  specify (b.a => b.y) = 2; endspecify\nendmodule\n',
                 f'{r_head} assign o = b.y;\n  specify (b.y => o) = 3; endspecify\nendmodule\n']
        for order in ('writer_first', 'reader_first'):
            instances = ['w u(b);', 'r v(b, o);']
            if order == 'reader_first':
                instances.reverse()
            source, stdout = shared_design(cells, instances, [('y', 'b.y', 2), ('o', 'o', 5)])
            yield f'destination_and_source_{access}_{order}', source, stdout
    # The same net the source of two paths: of two instances of one module,
    # or of two modules.
    for access in ('port', 'modport'):
        head = reader[access]
        for modules in ('same', 'different'):
            cells = [f'{head} assign o = b.y;\n  specify (b.y => o) = 3; endspecify\nendmodule\n']
            second, delay = 'r', 3
            if modules == 'different':
                cells.append(head.replace('module r(', 'module r4(') +
                             ' assign o = b.y;\n  specify (b.y => o) = 4; endspecify\nendmodule\n')
                second, delay = 'r4', 4
            source, stdout = shared_design(
                cells, ['r v1(b, o1);', f'{second} v2(b, o2);'],
                [('y', 'b.y', 0), ('o1', 'o1', 3), ('o2', 'o2', delay)], top_drives_y=True)
            yield f'source_twice_{access}_{modules}', source, stdout
    # A chain through three modules: y and z are each the destination of
    # one path and the source of the next.
    for access in ('port', 'modport'):
        modport = access == 'modport'
        cells = [f'{writer[access]} assign b.y = b.a;\n'
                 '  specify (b.a => b.y) = 2; endspecify\nendmodule\n',
                 f'module m({"bus.mm" if modport else "bus"} b); assign b.z = b.y;\n'
                 '  specify (b.y => b.z) = 3; endspecify\nendmodule\n',
                 f'module rz({"bus.zm" if modport else "bus"} b, output wire o); assign o = b.z;\n'
                 '  specify (b.z => o) = 4; endspecify\nendmodule\n']
        for order in ('forward', 'backward'):
            instances = ['w u(b);', 'm n(b);', 'rz v(b, o);']
            if order == 'backward':
                instances.reverse()
            source, stdout = shared_design(cells, instances,
                                           [('y', 'b.y', 2), ('z', 'b.z', 5), ('o', 'o', 9)])
            yield f'chain_{access}_{order}', source, stdout


def cases():
    for name, source, lines in vectors():
        yield {'name': name, 'source': source, 'expected_lines': lines}
    for name, source, diagnostic in errors():
        yield {'name': 'error_' + name, 'source': source, 'expected_exit': 2,
               'diagnostic': diagnostic}
    for name, (source, diagnostic) in UNSUPPORTED.items():
        yield {'name': 'unsupported_' + name, 'source': source, 'expected_exit': 2,
               'diagnostic': diagnostic}
    for name, (source, diagnostic) in SOURCE_ERRORS.items():
        yield {'name': 'error_' + name, 'source': source, 'expected_exit': 2,
               'diagnostic': diagnostic}
    for access in ACCESSES:
        for kind in KINDS:
            source, lines = design(kind, access)
            prefix = 'drivers_' if access == 'ports' else f'drivers_{access}_'
            yield {'name': prefix + kind, 'source': source, 'expected_lines': lines}
    for name, source, stdout in separate():
        yield {'name': 'drivers_' + name, 'source': source, 'expected_stdout': stdout}
    for kind in VARIABLE_KINDS:
        source, lines = variable_design(kind)
        yield {'name': 'variable_' + kind, 'source': source, 'expected_lines': lines}
    for name, source, stdout in variable_separate():
        yield {'name': name, 'source': source, 'expected_stdout': stdout}
    for form in TWICE:
        source, lines = twice_design(form)
        yield {'name': 'twice_' + form, 'source': source, 'expected_lines': lines}
    for name, source, stdout in twice_separate():
        yield {'name': 'twice_' + name, 'source': source, 'expected_stdout': stdout}
    for name, source, stdout in shared():
        yield {'name': 'shared_' + name, 'source': source, 'expected_stdout': stdout}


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
