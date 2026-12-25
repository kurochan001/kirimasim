#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Matrices of delays declared on nets (P6 M1, step 6).

Approved 2026-12-05: docs/notes/p6-module-paths-proposal.md section 6,
UNSPECIFIED_BEHAVIOR.md O13. A delay declared on a net applies to each bit
of the net's value after its drivers are resolved (28.16). It is selected
by Table 28-9 from the bit's transition, filtered as a continuous
assignment's delayed update is (10.3.3), and added to the drivers' own
delays; a change of strength alone takes none.

The matrix is kind of driver (the kinds of tools/gen_module_path_matrix.py)
x number of delays (1, 2, 3) x pull on the net (none, pullup, pulldown).
Then come the place of the net (PLACES), the ports it is reached through
(PORTS), the net types (NET_TYPES), the delays it adds to (CHAINS), cases
written by hand and the forms that stay unsupported. The expected changes
come from tools/module_path_reference.py (net_table() and run()), never
from simulator output. Icarus Verilog 13.0 and 14.0 (devel) do not run net
delays ("sorry: net delays not supported"), so no other simulator was
compared.

P6 M5 step 5 (approved 2026-12-06: docs/notes/p6-charge-storage-proposal.md
section 8, UNSPECIFIED_BEHAVIOR.md O16) adds nets with a delay in a
network: the way two nets are joined (JOINS) x the net that has the delay
(the first, the second or both) x the net the driver is on x a pull on the
other net x the kind of driver (a gate or a MOS switch) x the container
(the top module or a generate block). The network is solved from
undelayed values by tools/charge_reference.py, and a net with a delay
shows its value after its delay, as published() delays a driver's value;
the other net shows it at once.

An inout port between whole nets collapses them into one net, which takes
the delay of the dominating net of Table 23-1 (23.3.3.7; SIR_SPEC.md 3.5,
amended 2026-12-15, #207): in the inout_port join both nets are wires, so
the external one dominates and both show its delay. An inout port to a
select (inout_part) stays a join.

The kinds of the two nets (KIND_JOINS, #281): an inout port to a select
gives the joined bit one kind by Table 23-1 (23.3.3.7), an alias joins nets
of one kind (10.11), and a switch leaves each net its own (28.8). Every
pair of kinds x the net that has the delay x the driver (none, a weak one
on the first net, a three-state gate on the second). The undelayed value
comes from the rules of tools/gen_resolution_matrix.py and, through a
switch, of tools/charge_reference.py; a net with a delay shows it after the
delay, its pull or supply included, and x before. Each case also prints the
strengths at the end and the other bit of the select, which nothing joins.
"""

import argparse
import json
from pathlib import Path
import re

import charge_reference as charge
import gen_module_path_matrix as paths
import gen_port_kind_matrix as port_kinds
import gen_resolution_matrix as resolution
import module_path_reference as reference

NET_DELAYS = {1: (5,), 2: (5, 9), 3: (5, 9, 11)}
SOURCES = ('a', 'en', 'b')
INITIAL = {'a': '0', 'en': '1', 'b': '0'}
PULLS = {'none': '', 'pullup': 'pullup', 'pulldown': 'pulldown'}


def delay_text(delays):
    return '#(' + ', '.join(map(str, delays)) + ')'


def changes_for(unknown):
    return paths.BASIC + (paths.UNKNOWN if unknown else [])


def published(function, changes, delays, stages=()):
    """The changes of the net: `function` of the sources, through the
    delays before the net (`stages`, tables of the reference), then the
    net's own (Table 28-9). The delay counts from the change of a source,
    so every source has a path of its own with the same table."""
    tables = [*stages, reference.net_table(delays)]
    out = reference.run(INITIAL, changes, function,
                        [{'source': s, 'edge': 'any', 'delays': tables[0]} for s in SOURCES])
    for table in tables[1:]:
        out = reference.run({'s': 'x'}, [(t, 's', v) for t, v in out], lambda v: v['s'],
                            [{'source': 's', 'edge': 'any', 'delays': table}])
    return out


def lines(name, out):
    """The lines that `always @(net) $display` prints: changes of the
    four-state value, from x."""
    result, now = [], 'x'
    for time, value in out:
        value = reference.logic(value)
        if value != now:
            result.append(f'{name} {time} {value}')
            now = value
    return result


def script(changes):
    body, now = ['  initial begin'], 0
    for time, source, value in changes:
        body.append(f"    #{time - now} {source} = 1'b{value};")
        now = time
    return body + [f'    #{paths.END - now} $display("done");', '  end', 'endmodule']


def driver_design(kind):
    """One kind of driver of a net with each number of delays and pull."""
    driver, extra, factory, unknown, pulls = paths.KINDS[kind]
    modules = ['`timescale 1ns/1ns'] + ([extra.rstrip('\n')] if extra else [])
    body = ['module top;', "  reg a = 1'b0, en = 1'b1, b = 1'b0;"]
    expected = []
    k = 0
    for count, delays in NET_DELAYS.items():
        for pull, primitive in PULLS.items():
            # A child's output port is a continuous assignment to the net,
            # and a pull beside it meets it through the port (unsupported()).
            if pull != 'none' and (not pulls or kind in ('child', 'grandchild')):
                continue
            name = f'{kind}_{count}_{pull}'
            text = re.sub(r'\bq\b', f'q{k}', re.sub(r'\b(g|g0|g1|c)\(', rf'\1_{k}(', driver))
            body.append(f'  wire {delay_text(delays)} q{k}; {text}')
            if primitive:
                body.append(f'  {primitive} p{k}(q{k});')
            body.append(f'  always @(q{k}) $display("{name} %0t %b", $time, q{k});')
            # The pull is one more driver, resolved before the delay.
            function = factory()
            expected += lines(name, published(
                lambda v, f=function, p=pull: paths.seen(f(v), p), changes_for(unknown), delays))
            k += 1
    body += script(changes_for(unknown))
    return '\n'.join(modules + body) + '\n', expected + ['done']


DELAY3 = NET_DELAYS[3]
D3 = delay_text(DELAY3)
# Where the net is declared and how the top reaches it: (extra modules, the
# top's items, the expression the top prints). The net is driven by a, as
# `assign q = a;` drives it, from where it is declared.
PLACES = {
    'top': ('', f'wire {D3} q; assign q = a;', 'q'),
    'generate': ('', f'if (1) begin : gen wire {D3} q; assign q = a; end', 'gen.q'),
    'instance': (f'module holder(input a); wire {D3} q; assign q = a; endmodule',
                 'holder h(a);', 'h.q'),
    'interface': (f'interface box(input a); wire {D3} q; assign q = a; endinterface',
                  'box x(a);', 'x.q'),
    # A driver elsewhere in the hierarchy is a driver of the net all the same.
    'upward_driver': ('module far; assign top.q = top.a; endmodule', f'wire {D3} q; far f();',
                      'q'),
}
# The net as a port: (extra modules, the top's items, who prints). Inside
# a child the child prints its own port; a port is a continuous assignment
# to the net or from it (23.3.3), never a delay of its own. A port with a
# delay is declared apart from the port list, as an ANSI port declaration
# takes no delay (A.2.1.2).
PORTS = {
    'output_inner': (f'module src(a, q); input a; output q; wire {D3} q; assign q = a; endmodule',
                     'wire y; src s(a, y);', 'y'),
    'output_outer': ('module plain(input a, output q); assign q = a; endmodule',
                     f'wire {D3} y; plain s(a, y);', 'y'),
    'input_inner': (f'module sink(i); input i; wire {D3} i;\n'
                    '  always @(i) $display("input_inner %0t %b", $time, i);\nendmodule',
                    'sink k(a);', None),
    'input_outer': ('module reader(input i);\n'
                    '  always @(i) $display("input_outer %0t %b", $time, i);\nendmodule',
                    f'wire {D3} y; assign y = a; reader k(y);', None),
}


def place_design(name, extra, items, shown):
    modules = ['`timescale 1ns/1ns'] + ([extra] if extra else [])
    body = ['module top;', "  reg a = 1'b0, en = 1'b1, b = 1'b0;", f'  {items}']
    if shown is not None:
        body.append(f'  always @({shown}) $display("{name} %0t %b", $time, {shown});')
    body += script(paths.BASIC)
    expected = lines(name, published(lambda v: paths.buffer(v['a']), paths.BASIC, DELAY3))
    return '\n'.join(modules + body) + '\n', expected + ['done']


# 6.6: the resolution of two drivers, before the delay.
WAND = {('0', '0'): '0', ('0', '1'): '0', ('1', '1'): '1', ('1', 'z'): '1', ('0', 'z'): '0',
        ('z', 'z'): 'z'}
WOR = {('0', '0'): '0', ('0', '1'): '1', ('1', '1'): '1', ('1', 'z'): '1', ('0', 'z'): '0',
       ('z', 'z'): 'z'}


def wired(table, dominant):
    def resolve(x, y):
        if dominant in (x, y):
            return dominant
        found = table.get((x, y), table.get((y, x)))
        return found if found is not None else 'x'
    return resolve


def plain(x, y):
    if x == y or y == 'z':
        return x
    return y if x == 'z' else 'x'


TWO = 'assign q = a; assign q = b;'
THREE_STATE = 'bufif1 g(q, a, en);'
# type: (drivers, resolved value of the sources)
NET_TYPES = {
    'wire': (TWO, lambda v: plain(paths.buffer(v['a']), paths.buffer(v['b']))),
    'tri': (TWO, lambda v: plain(paths.buffer(v['a']), paths.buffer(v['b']))),
    'wand': (TWO, lambda v: wired(WAND, '0')(paths.buffer(v['a']), paths.buffer(v['b']))),
    'triand': (TWO, lambda v: wired(WAND, '0')(paths.buffer(v['a']), paths.buffer(v['b']))),
    'wor': (TWO, lambda v: wired(WOR, '1')(paths.buffer(v['a']), paths.buffer(v['b']))),
    'trior': (TWO, lambda v: wired(WOR, '1')(paths.buffer(v['a']), paths.buffer(v['b']))),
    'tri0': (THREE_STATE, lambda v: paths.seen(paths.three_state(v['a'], v['en'], '1'),
                                               'pulldown')),
    'tri1': (THREE_STATE, lambda v: paths.seen(paths.three_state(v['a'], v['en'], '1'),
                                               'pullup')),
    'uwire': ('assign q = a;', lambda v: paths.buffer(v['a'])),
}


def net_type_design(kind):
    drivers, function = NET_TYPES[kind]
    name = 'type_' + kind
    body = ['`timescale 1ns/1ns', 'module top;', "  reg a = 1'b0, en = 1'b1, b = 1'b0;",
            f'  {kind} {D3} q; {drivers}',
            f'  always @(q) $display("{name} %0t %b", $time, q);', *script(changes_for(True))]
    expected = lines(name, published(function, changes_for(True), DELAY3))
    return '\n'.join(body) + '\n', expected + ['done']


# The delays a net delay adds to (10.3.3): (extra modules, the top's items,
# the net printed, the tables before the net's delay).
CHAINS = {
    'assign_delay': ('', f'wire {D3} q; assign #(3, 4) q = a;', 'q',
                     [reference.net_table((3, 4))]),
    'gate_delay': ('', f'wire {D3} q; buf #(2, 3) g(q, a);', 'q',
                   [reference.net_table((2, 3))]),
    'three_state_delay': ('', f"wire {D3} q; bufif1 #(2, 3, 4) g(q, a, 1'b1);", 'q',
                          [reference.net_table((2, 3, 4))]),
    'two_nets': ('module stage(a, q); input a; output q; wire #(2, 3) q; assign q = a;\n'
                 'endmodule',
                 f'wire {D3} y; stage s(a, y);', 'y', [reference.net_table((2, 3))]),
    # A path's published value is one of the net's drivers (O13).
    'path_outer': ('module path_cell(input a, output q); assign q = a;\n'
                   '  specify (a => q) = (3, 4); endspecify\nendmodule',
                   f'wire {D3} y; path_cell c(a, y);', 'y', [reference.table((3, 4))]),
    'path_inner': (f'module path_cell(a, q); input a; output q; wire {D3} q; assign q = a;\n'
                   '  specify (a => q) = (3, 4); endspecify\nendmodule',
                   'wire y; path_cell c(a, y);', 'y', [reference.table((3, 4))]),
    # The delay of a net declaration assignment is the assignment's, not
    # the net's (10.3.3): it counts once.
    'declaration_assignment': ('', f'wire {D3} q = a;', 'q', []),
}


def chain_design(kind):
    extra, items, shown, stages = CHAINS[kind]
    name = 'chain_' + kind
    modules = ['`timescale 1ns/1ns'] + ([extra] if extra else [])
    body = ['module top;', "  reg a = 1'b0, en = 1'b1, b = 1'b0;", f'  {items}',
            f'  always @({shown}) $display("{name} %0t %b", $time, {shown});',
            *script(paths.BASIC)]
    expected = lines(name, published(lambda v: paths.buffer(v['a']), paths.BASIC, DELAY3,
                                     stages))
    return '\n'.join(modules + body) + '\n', expected + ['done']


# How the two nets of a network are joined: (the join in charge_reference,
# the control of a switch). An inout connection and an alias join bits as
# one physical net (10.11, 23.3.3, N7).
JOINS = {'tran': ('tran', None), 'rtran': ('rtran', None), 'tranif1': ('tranif1', 'b'),
         'alias': ('alias', None), 'inout_port': ('alias', None), 'inout_part': ('alias', None)}
DELAY2 = (3, 7)
# The delays of (the first net, the second net).
SIDES = {'first': (DELAY3, None), 'second': (None, DELAY3), 'both': (DELAY3, DELAY2)}
DRIVERS = {'gate': 'bufif1', 'mos': 'nmos'}
CONTAINERS = ('top', 'generate')


def char(r):
    """A range of charge_reference as a published value of
    module_path_reference: 0, 1, x, z, L or H."""
    lo, hi = r
    if r == charge.Z:
        return 'z'
    if lo > 0 or hi < 0:
        return '1' if lo > 0 else '0'
    if lo == 0 or hi == 0:
        return 'H' if lo == 0 else 'L'
    return 'x'


def network_value(join, driven, pull, regs):
    """The undelayed values of the two nets (0 the first, 1 the second)
    from the sources' values. The driver gives its data when its control
    is 1 (bufif1 and nmos agree, as the data is never z); the pull is on
    the other net."""
    kind, control = JOINS[join]
    network = charge.Network()
    nodes = (network.node('wire'), network.node('wire'))
    network.switch(nodes[0], nodes[1], kind, control)
    network.device(nodes[driven], lambda r, v: charge.bufif1(r['a'], r['en']))
    if pull:
        network.device(nodes[1 - driven], lambda r, v: charge.signal('1', 5, 5))
    network.start(regs)
    return [char(network.values[n]) for n in nodes]


def at_once(function, changes):
    """The changes of a net with no delay of its own, from x; those at time
    0 are not printed (the readers start then too)."""
    values, out = dict(INITIAL), [(0, function(INITIAL))]
    for time, source, value in changes:
        values[source] = value
        out.append((time, function(values)))
    return out


def network_design(join, container):
    """Every side, driver net, pull and kind of driver of one join."""
    modules = ['`timescale 1ns/1ns']
    items, shows, expected = [], [], []
    k = 0
    for side, delays in SIDES.items():
        for driven in (0, 1):
            for pull in (False, True):
                for driver, primitive in DRIVERS.items():
                    name = f'{join}_{side}_{"first" if driven == 0 else "second"}' + \
                           f'_{"pull" if pull else "none"}_{driver}'
                    first, second = f'n{k}', f'm{k}'
                    decl = [f'wire {delay_text(d)} ' if d else 'wire ' for d in delays]
                    on = (first, second)[driven]
                    pulled = (first, second)[1 - driven]
                    if join in ('inout_port', 'inout_part'):
                        # The second net is the port net of a child.
                        width, bit = ('', '') if join == 'inout_port' else (' [1:0]', '[0]')
                        inner = [f'module io{k}(p, a, en);', '  inout p; input a, en;',
                                 f'  {decl[1].replace("wire ", "wire" + width + " ", 1)}p;']
                        if driven == 1:
                            inner.append(f'  {primitive} g(p{bit}, a, en);')
                        if pull and driven == 0:
                            inner.append(f'  pullup u(p{bit});')
                        modules += inner + ['endmodule']
                        items.append(f'{decl[0]}{first};')
                        outer = first if join == 'inout_port' else f'{{x{k}, {first}}}'
                        if join == 'inout_part':
                            items.append(f'wire x{k};')
                        items.append(f'io{k} u{k}({outer}, a, en);')
                        second = f'u{k}.p{bit}'
                        on, pulled = (first, second)[driven], (first, second)[1 - driven]
                        if driven == 0:
                            items.append(f'{primitive} g{k}({first}, a, en);')
                        if pull and driven == 1:
                            items.append(f'pullup p{k}({first});')
                    else:
                        items.append(f'{decl[0]}{first}; {decl[1]}{second};')
                        control = ', b' if JOINS[join][1] else ''
                        items.append(f'alias {first} = {second};' if join == 'alias' else
                                     f'{join} t{k}({first}, {second}{control});')
                        items.append(f'{primitive} g{k}({on}, a, en);')
                        if pull:
                            items.append(f'pullup p{k}({pulled});')
                    for index, (net, label) in enumerate(((first, 'first'), (second, 'second'))):
                        shows.append(f'always @({net}) if ($time > 0) '
                                     f'$display("{name} {label} %0t %b", $time, {net});')
                        function = (lambda v, j=join, d=driven, p=pull, i=index:
                                    network_value(j, d, p, v)[i])
                        changes = changes_for(True)
                        # A collapsed port is one net, with the external
                        # wire's delay (23.3.3.7).
                        delay = delays[0] if join == 'inout_port' else delays[index]
                        if delay:
                            out = published(function, changes, delay)
                            expected += lines(f'{name} {label}', out)
                        else:
                            expected += [line for line in lines(f'{name} {label}',
                                                                at_once(function, changes))
                                         if line.split()[2] != '0']
                    k += 1
    body = items + shows
    if container == 'generate':
        body = ['if (1) begin : gen'] + ['  ' + line for line in body] + ['end']
    top = ['module top;', "  reg a = 1'b0, en = 1'b1, b = 1'b0;", *['  ' + line for line in body],
           *script(changes_for(True))]
    return '\n'.join(modules + top) + '\n', expected + ['done']


KIND_JOINS = ('port', 'alias', 'tran')
# The kinds that charge_reference's network models, by the net's own driver.
TRAN_KINDS = ('wire', 'tri0', 'tri1', 'supply0', 'supply1')
KIND_DRIVERS = {
    'none': None,
    'weak_first': (0, 'assign (weak0, weak1) {} = a;', lambda v: (v['a'], 3, 3)),
    'gate_second': (1, 'bufif1 ({}, a, en);',
                    lambda v: (v['a'] if v['en'] == '1' else 'z', 6, 6)),
}


def kind_ranges(join, kinds, driver, values):
    """The undelayed ranges of the two nets of one pair of kinds."""
    found = KIND_DRIVERS[driver]
    if join != 'tran':
        # One physical bit, with one kind and one implicit driver.
        kind = port_kinds.effective(*kinds) if join == 'port' else kinds[0]
        return [resolution.resolve(kind, [found[2](values)] if found else [])] * 2
    network = charge.Network()
    nodes = (network.node('wire'), network.node('wire'))
    network.switch(nodes[0], nodes[1], 'tran')
    for node, kind in zip(nodes, kinds):
        if kind in resolution.OWN:
            network.device(node, lambda r, v, own=resolution.OWN[kind]: own)
    if found:
        network.device(nodes[found[0]],
                       lambda r, v: resolution.driver_range(*found[2](r)))
    network.start(values)
    return [network.values[n] for n in nodes]


def kinds_design(join, side):
    """Every pair of kinds and every driver of one join, with the delay on
    one side; every second case is in a generate block."""
    if join == 'port':
        pairs = [(a, b) for a in resolution.KINDS for b in resolution.KINDS]
    elif join == 'alias':
        pairs = [(a, a) for a in resolution.KINDS]
    else:
        pairs = [(a, b) for a in TRAN_KINDS for b in TRAN_KINDS]
    delays = SIDES[side]
    texts = [delay_text(d) + ' ' if d else '' for d in delays]
    modules, items, ends, expected, last = ['`timescale 1ns/1ns'], [], [], [], []
    final = dict(INITIAL)
    for _, source, value in paths.BASIC:
        final[source] = value
    k = 0
    for kinds in pairs:
        for driver, found in KIND_DRIVERS.items():
            name = f'{kinds[0]}_{kinds[1]}_{driver}'
            scope = f'g{k}.' if k % 2 else ''
            first, second = f'n{k}', f'm{k}'
            text = []
            if join == 'port':
                inside = found[1].format('p') if found and found[0] == 0 else ''
                modules.append(f'module io{k}(p, a); inout p; input a; '
                               f'{kinds[0]} {texts[0]}p; {inside} endmodule')
                text += [f'{kinds[1]} [1:0] {texts[1]}m{k};', f'io{k} u{k}(m{k}[0], a);']
                first, second = f'u{k}.p', f'm{k}[0]'
            else:
                text += [f'{kinds[0]} {texts[0]}{first}; {kinds[1]} {texts[1]}{second};',
                         f'alias {first} = {second};' if join == 'alias' else
                         f'tran t{k}({first}, {second});']
            if found and not (join == 'port' and found[0] == 0):
                text.append(found[1].format((first, second)[found[0]]))
            for index, (net, label) in enumerate(((first, 'first'), (second, 'second'))):
                text.append(f'always @({net}) if ($time > 0) '
                            f'$display("{name} {label} %0t %b", $time, {net});')
                function = (lambda v, j=join, ks=kinds, d=driver, i=index:
                            char(kind_ranges(j, ks, d, v)[i]))
                out = (published(function, paths.BASIC, delays[index]) if delays[index]
                       else at_once(function, paths.BASIC))
                expected += [line for line in lines(f'{name} {label}', out)
                             if line.split()[2] != '0']
            shown = [charge.show(r) for r in kind_ranges(join, kinds, driver, final)]
            if join == 'port':
                shown.append(charge.show(resolution.resolve(kinds[1], [])))
            nets = [first, second] + ([f'm{k}[1]'] if join == 'port' else [])
            ends.append(f'$display("{name} end{" %v" * len(nets)}", '
                        + ', '.join(scope + net for net in nets) + ');')
            last.append(f'{name} end ' + ' '.join(shown))
            items += [f'if (1) begin : g{k}', *text, 'end'] if scope else text
            k += 1
    body = script(paths.BASIC)
    at = next(i for i, line in enumerate(body) if '$display("done")' in line)
    body[at + 1:at + 1] = ['    ' + line for line in ends]
    top = ['module top;', "  reg a = 1'b0, en = 1'b1, b = 1'b0;",
           *['  ' + line for line in items], *body]
    return '\n'.join(modules + top) + '\n', expected + ['done'] + last


def hand():
    """(name, source, stdout, flags), the expectations written by hand."""
    # A MOS switch is a driver like another: the net with a pull of its own
    # is x until its first delayed value (O16), here the switch's 0 after
    # the fall delay; with the switch off, the pull after the rise delay.
    yield ('device_pull',
           '`timescale 1ns/1ns\nmodule top;\n  reg a = 0, on = 1, off = 0;\n'
           '  tri1 #(5, 9, 11) n, m; nmos g(n, a, on); nmos h(m, a, off);\n'
           '  initial begin #1 $display("%0t %b %b", $time, n, m); #5 $display("%0t %b %b", '
           '$time, n, m);\n    #4 $display("%0t %v %v", $time, n, m); end\nendmodule\n',
           '1 x x\n6 x 1\n10 St0 Pu1\n', [])
    # A force takes effect at once and the delayed update continues; a
    # release reads the current delayed value (O13, the net-force model).
    # n: x to 0 at 5, 1 at 25; forced 0 at 30; a falls at 32 (0 due at 37);
    # released at 34 to the delayed value 1, which becomes 0 at 37.
    yield ('force_release',
           '`timescale 1ns/1ns\nmodule top;\n  reg a = 0;\n  wire #5 n; assign n = a;\n'
           '  always @(n) $display("%0t %b", $time, n);\n'
           '  initial begin #20 a = 1; #10 force n = 0; #2 a = 0; #2 release n;\n'
           '    #20 $display("done"); end\nendmodule\n',
           '5 0\n25 1\n30 0\n34 1\n37 0\ndone\n', [])
    # A change of strength alone takes no delay: with en falling, the
    # bufif1 lets go and the pullup holds the net at 1, at once; a change
    # of value waits for its delay. Sampled one tick after each change.
    yield ('strength_only',
           '`timescale 1ns/1ns\nmodule top;\n  reg a = 1, en = 1;\n'
           '  wire #(5, 9, 11) n; bufif1 g(n, a, en); pullup p(n);\n'
           '  initial begin #20 $display("%0t %v", $time, n); en = 0; #1 $display("%0t %v", $time, n);\n'
           '    #19 en = 1; #1 $display("%0t %v", $time, n); #19 a = 0; #1 $display("%0t %v", $time, n);\n'
           '    #9 $display("%0t %v", $time, n); end\nendmodule\n',
           '20 St1\n21 Pu1\n41 St1\n61 St1\n70 St0\n', [])
    # The delayed value keeps its strength.
    yield ('weak',
           '`timescale 1ns/1ns\nmodule top;\n  reg a = 0;\n  wire #5 w; assign (weak1, weak0) w = a;\n'
           '  initial begin #6 $display("%0t %v", $time, w); #14 a = 1; #1 $display("%0t %v", $time, w);\n'
           '    #5 $display("%0t %v", $time, w); end\nendmodule\n',
           '6 We0\n21 We0\n26 We1\n', [])
    # Bit by bit: each bit selects its own delay (2, 4, 6).
    yield ('vector',
           '`timescale 1ns/1ns\nmodule top;\n  reg a = 0, b = 0;\n'
           '  wire [1:0] #(2, 4, 6) v; assign v = {b, a};\n'
           '  always @(v) $display("%0t %b", $time, v);\n'
           "  initial begin #20 a = 1; #20 b = 1'bz; #20 b = 1; a = 0; #20 $display(\"done\"); end\n"
           'endmodule\n',
           '4 00\n22 01\n46 z1\n62 11\n64 10\ndone\n', [])
    # A port to or from a net with a delay is a continuous assignment, not a
    # merge (O13): the child's own net keeps its undelayed value.
    yield ('port_inside',
           '`timescale 1ns/1ns\nmodule drive(input a, output q); assign q = a;\n'
           '  always @(q) if ($time > 0) $display("inside %0t %b", $time, q);\nendmodule\n'
           'module top;\n  reg a = 0;\n  wire #5 y; drive d(a, y);\n'
           '  always @(y) $display("outside %0t %b", $time, y);\n'
           '  initial begin #20 a = 1; #20 a = 0; #20 $display("done"); end\nendmodule\n',
           'outside 5 0\ninside 20 1\noutside 25 1\ninside 40 0\noutside 45 0\ndone\n', [])
    # #0 publishes in the same time slot.
    yield ('zero',
           '`timescale 1ns/1ns\nmodule top;\n  reg a = 0;\n  wire #0 n; assign n = a;\n'
           '  always @(n) $display("%0t %b", $time, n);\n'
           '  initial begin #20 a = 1; #20 $display("done"); end\nendmodule\n',
           '0 0\n20 1\ndone\n', [])
    # The values follow the rules of the other delays: a parameter, a real
    # rounded at the precision, x as 0, min:typ:max by --mintypmax. Times
    # are in steps of the precision.
    values = ('`timescale 1ns/100ps\nmodule top;\n  parameter P = 3;\n  reg a = 0;\n'
              '  wire #P p; assign p = a;\n  wire #2.56 r; assign r = a;\n'
              "  wire #(1'bx) x; assign x = a;\n  wire #(1:2:3) m; assign m = a;\n"
              '  always @(p) $display("%0t p %b", $realtime, p);\n'
              '  always @(r) $display("%0t r %b", $realtime, r);\n'
              '  always @(x) $display("%0t x %b", $realtime, x);\n'
              '  always @(m) $display("%0t m %b", $realtime, m);\n'
              '  initial begin #20 a = 1; #20 $display("done"); end\nendmodule\n')
    yield ('values', values, '0 x 0\n20 m 0\n26 r 0\n30 p 0\n200 x 1\n220 m 1\n226 r 1\n'
           '230 p 1\ndone\n', [])
    yield ('values_min', values, '0 x 0\n10 m 0\n26 r 0\n30 p 0\n200 x 1\n210 m 1\n226 r 1\n'
           '230 p 1\ndone\n', ['--mintypmax=min'])
    yield ('values_max', values, '0 x 0\n26 r 0\n30 m 0\n30 p 0\n200 x 1\n226 r 1\n230 m 1\n'
           '230 p 1\ndone\n', ['--mintypmax=max'])
    # P6 M5 step 5 (O16): a force on a net with a delay in a network stays
    # on the net; the network, solved from undelayed values, does not see
    # it. n: 0 at 9, 1 at 25, forced 0 at 30; m lets go at 40, so the
    # undelayed n is z then (due at 51, under the force); the release at 60
    # reads the delayed z. m shows only its drivers.
    yield ('network_force',
           '`timescale 1ns/1ns\nmodule top;\n  reg a = 0, en = 1;\n'
           '  wire #(5, 9, 11) n; wire m; tran t(n, m); bufif1 g(m, a, en);\n'
           '  always @(n) if ($time > 0) $display("n %0t %v", $time, n);\n'
           '  always @(m) if ($time > 0) $display("m %0t %v", $time, m);\n'
           '  initial begin #20 a = 1; #10 force n = 0; #10 en = 0; #20 release n;\n'
           '    #20 $display("done"); end\nendmodule\n',
           'n 9 St0\nm 20 St1\nn 25 St1\nn 30 St0\nm 40 HiZ\nn 60 HiZ\ndone\n', [])
    # A trireg with delays keeps its charge on the undelayed side: when m's
    # driver turns off at 40, t's charge holds both nets at 1 (a change of
    # strength alone, at once), and its decay, from 40, publishes x at 90
    # without the delays; m, cut off at 70, has no driver.
    yield ('network_trireg',
           '`timescale 1ns/1ns\nmodule top;\n  reg a = 0, en = 1, b = 1;\n'
           '  trireg (medium) #(5, 9, 50) t; wire m; tranif1 s(t, m, b); bufif1 g(m, a, en);\n'
           '  always @(t) if ($time > 0) $display("t %0t %v", $time, t);\n'
           '  always @(m) if ($time > 0) $display("m %0t %v", $time, m);\n'
           '  initial begin #20 a = 1; #20 en = 0; #25 $display("65 %v %v", t, m); #5 b = 0;\n'
           '    #50 $display("done"); end\nendmodule\n',
           't 9 St0\nm 20 St1\nt 25 St1\n65 Me1 Me1\nm 70 HiZ\nt 90 MeX\ndone\n', [])
    # Charge shared through a network reaches a net with a delay and a
    # trireg with delays at once, as a change of strength alone.
    yield ('network_charge',
           '`timescale 1ns/1ns\nmodule top;\n  reg a = 0, en = 1;\n'
           '  wire m; trireg (small) #(4, 6) t; wire #(3, 7) w;\n'
           '  tran s(t, m); tran r(w, m); bufif1 g(w, a, en);\n'
           '  always @(t) if ($time > 0) $display("t %0t %v", $time, t);\n'
           '  always @(w) if ($time > 0) $display("w %0t %v", $time, w);\n'
           '  always @(m) if ($time > 0) $display("m %0t %v", $time, m);\n'
           '  initial begin #20 a = 1; #20 en = 0; #1 $display("41 %v %v %v", t, w, m);\n'
           '    #19 $display("done"); end\nendmodule\n',
           't 6 St0\nw 7 St0\nm 20 St1\nw 23 St1\nt 24 St1\n41 Sm1 Sm1 Sm1\ndone\n', [])
    # An alias of a net with a delay: the force on n does not reach m, and
    # the release reads n's delayed value.
    yield ('network_alias_force',
           '`timescale 1ns/1ns\nmodule top;\n  reg a = 0;\n'
           '  wire #(5, 9, 11) n; wire m; alias n = m; assign m = a;\n'
           '  always @(n) if ($time > 0) $display("n %0t %v", $time, n);\n'
           '  always @(m) if ($time > 0) $display("m %0t %v", $time, m);\n'
           '  initial begin #20 a = 1; #10 force n = 0; #20 release n; #10 a = 0;\n'
           '    #20 $display("done"); end\nendmodule\n',
           'n 9 St0\nm 20 St1\nn 25 St1\nn 30 St0\nn 50 St1\nm 60 St0\nn 69 St0\ndone\n', [])
    # The inout port collapses n into the tri0 port's net, which dominates
    # (Table 23-1) and has no delay, so n shows its pull at once (23.3.3.7;
    # amended 2026-12-15, #207).
    yield ('network_kinds',
           '`timescale 1ns/1ns\nmodule io(inout tri0 p);\nendmodule\nmodule top;\n'
           '  wire #(5, 9, 11) n; io u(n);\n'
           '  initial begin #1 $display("%0t %v %v", $time, n, u.p);\n'
           '    #9 $display("%0t %v %v", $time, n, u.p); end\nendmodule\n',
           '1 Pu0 Pu0\n10 Pu0 Pu0\n', [])
    # Bit by bit: v[1] is joined, v[0] driven; each takes its own delay.
    yield ('network_vector',
           '`timescale 1ns/1ns\nmodule top;\n  reg a = 0, en = 1;\n'
           '  wire [1:0] #(5, 9, 11) v; wire m; tran t(v[1], m); bufif1 g(m, a, en);\n'
           '  assign v[0] = ~a;\n'
           '  always @(v) if ($time > 0) $display("%0t %b", $time, v);\n'
           '  initial begin #20 a = 1; #20 en = 0; #20 $display("done"); end\nendmodule\n',
           '5 x1\n9 01\n25 11\n29 10\n51 z0\ndone\n', [])
    # Element by element and member by member, each a net with the delay.
    yield ('unpacked',
           '`timescale 1ns/1ns\nmodule top;\n'
           '  typedef struct { logic [1:0] a; logic b; } pair_t;\n'
           '  reg [1:0] v = 1; wire [1:0] #(5, 9, 11) n [0:1]; wire pair_t #(3) s;\n'
           "  assign n[0] = v, n[1] = ~v; assign s = '{~v, v[1]};\n"
           '  always @(n[0]) if ($time > 0) $display("n[0] %0t %b", $time, n[0]);\n'
           '  always @(n[1]) if ($time > 0) $display("n[1] %0t %b", $time, n[1]);\n'
           '  always @(s.a) if ($time > 0) $display("s.a %0t %b", $time, s.a);\n'
           '  always @(s.b) if ($time > 0) $display("s.b %0t %b", $time, s.b);\n'
           '  initial begin #20 v = 3; #12 v = 2; #20 $display("done"); end\nendmodule\n',
           's.a 3 10\ns.b 3 0\nn[0] 5 x1\nn[1] 5 1x\nn[0] 9 01\nn[1] 9 10\n'
           's.a 23 00\ns.b 23 1\nn[0] 25 11\nn[1] 29 00\ns.a 35 01\nn[1] 37 01\nn[0] 41 10\n'
           'done\n', [])


def unsupported():
    """(name, source, message): drivers that meet a net with a delay through
    a directed port are not supported. Nets with a delay joined by a switch,
    an alias or an inout connection run since P6 M5 step 5
    (network_design()), and arrays of nets with one since 2026-12-25."""
    # Drivers that meet through a port resolve on one net with their own
    # strengths; that needs the nets merged, and a net with a delay is not.
    yield ('port_meets_driver', 'module drive(input a, output q); assign q = a; endmodule\n'
           "module top; reg a = 0; wire #5 n; drive d(a, n); pullup p(n); endmodule\n",
           "drivers of the net 'top.n' that meet through a port")


def cases():
    for kind in paths.KINDS:
        source, expected = driver_design(kind)
        yield {'name': 'net_delay_' + kind, 'source': source, 'expected_lines': expected}
    for name, (extra, items, shown) in PLACES.items():
        source, expected = place_design('place_' + name, extra, items, shown)
        yield {'name': 'net_delay_place_' + name, 'source': source, 'expected_lines': expected}
    for name, (extra, items, shown) in PORTS.items():
        source, expected = place_design(name if shown is None else 'port_' + name,
                                        extra, items, shown)
        yield {'name': 'net_delay_port_' + name, 'source': source, 'expected_lines': expected}
    for kind in NET_TYPES:
        source, expected = net_type_design(kind)
        yield {'name': 'net_delay_type_' + kind, 'source': source, 'expected_lines': expected}
    for kind in CHAINS:
        source, expected = chain_design(kind)
        yield {'name': 'net_delay_chain_' + kind, 'source': source, 'expected_lines': expected}
    for join in JOINS:
        for container in CONTAINERS:
            source, expected = network_design(join, container)
            yield {'name': f'net_delay_network_{join}_{container}', 'source': source,
                   'expected_lines': expected}
    for join in KIND_JOINS:
        for side in SIDES:
            source, expected = kinds_design(join, side)
            yield {'name': f'net_delay_kinds_{join}_{side}', 'source': source,
                   'expected_lines': expected}
    for name, source, stdout, flags in hand():
        case = {'name': 'net_delay_' + name, 'source': source, 'flags': flags}
        # Nets that change in one time slot print in no set order.
        if name.startswith('values'):
            case['expected_lines'] = stdout.splitlines()
        else:
            case['expected_stdout'] = stdout
        yield case
    for name, source, message in unsupported():
        yield {'name': 'net_delay_unsupported_' + name, 'source': source, 'expected_stdout': '',
               'expected_exit': 2, 'diagnostic': message}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    manifest = []
    for case in cases():
        (args.output / (case['name'] + '.sv')).write_text(case['source'])
        manifest.append({k: v for k, v in case.items() if k != 'source'})
    (args.output / 'manifest.json').write_text(json.dumps(manifest, indent=1) + '\n')


if __name__ == '__main__':
    main()
