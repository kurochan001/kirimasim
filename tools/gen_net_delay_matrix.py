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
"""

import argparse
import json
from pathlib import Path
import re

import gen_module_path_matrix as paths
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


def hand():
    """(name, source, stdout, flags), the expectations written by hand."""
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


def unsupported():
    """(name, source, message): nets joined both ways stay for P6 M5, and
    a net of an unpacked type with a delay is not supported."""
    yield ('switch', 'module top; wire #5 n; wire m; tran t(n, m); endmodule\n',
           'net with a delay joined by a switch')
    yield ('alias', 'module top; wire #5 n; wire m; alias n = m; endmodule\n',
           'an alias of a net with a delay')
    yield ('inout_port', 'module io(inout wire p); endmodule\n'
           'module top; wire #5 n; io u(n); endmodule\n', 'inout port of a net with a delay')
    yield ('unpacked', "module top; wire #5 n [0:1]; assign n[0] = 1'b1; endmodule\n",
           'net of an unpacked type with a delay')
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
