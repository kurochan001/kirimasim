#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Matrices of nets joined bit by bit (P6 M5): alias statements (step 3)
and inout connections that are not collapsed (step 4).

Approved 2026-12-06: docs/notes/p6-charge-storage-proposal.md sections 6
and 7. The members of an alias are the same physical bits (10.11): whole
nets of one type share one net, and parts, concatenations, arrays of nets
of one shape and nets already apart are joined bit by bit, so that every
name of a bit reads the resolution of all the drivers of all its names.

The matrix is the spelling of the members (SPELLINGS) x the drivers
(DRIVERS) x the container (CONTAINERS): the module itself, a generate
block, or a module that the top instantiates. Each design prints the %v of
every bit of every net before and after its drivers change. Then come
cases with trireg nets of different sizes, the forms that stay
unsupported and the errors of switch terminals (section 7).

Section 5 and N7, for inout connections: each bit of the port is joined
to its bit of the connection from the least significant end, whatever the
widths and signedness, and the wider side's other bits stay unjoined; a
port expression joins the bits it names; a forced bit publishes its force
and passes it on as a strong root (MOS/port contract 5). That matrix is
the shapes of the port and its connection (INOUTS) x the drivers
(INOUT_DRIVERS: inside only, outside only, every net at its own strength,
values with z, and a bit forced outside to x or inside to z, then released) x the same
containers, which hold the instance. The expected lines come from
tools/charge_reference.py, never from simulator output.
"""

import argparse
import json
import random
from pathlib import Path

import charge_reference as ref

# Nets: (declaration, width, ascending, elements).
NETS = {
    'a': ('wire [3:0] a;', 4, False, None),
    'b': ('wire [3:0] b;', 4, False, None),
    'c': ('wire [1:0] c;', 2, False, None),
    'd': ('wire [1:0] d;', 2, False, None),
    'f': ('wire [3:0] f;', 4, False, None),
    'g': ('wire [3:0] g;', 4, False, None),
    's': ('wire signed [3:0] s;', 4, False, None),
    'e': ('wire [0:3] e;', 4, True, None),
    'u': ('wire [1:0] u[2];', 2, False, 2),
    'v': ('wire [1:0] v[0:1];', 2, False, 2),
    'w': ('wire [1:0] w[4];', 2, False, 4),
    # The nets of the module `leaf`, whose port is inout.
    'p2': ('wire [1:0] p2;', 2, False, None),
    'p4': ('wire [3:0] p4;', 4, False, None),
    'ps': ('wire signed [3:0] ps;', 4, False, None),
    'pe': ('wire [0:3] pe;', 4, True, None),
    'x': ('wire [1:0] x;', 2, False, None),
    'y': ('wire [1:0] y;', 2, False, None),
    'x4': ('wire [3:0] x4;', 4, False, None),
}


def pos(net, index):
    """The place of bit `index` of a net from its least significant bit."""
    _, width, ascending, _ = NETS[net]
    return width - 1 - index if ascending else index


def whole(net):
    _, width, _, elements = NETS[net]
    return net, [(net, e, b) for e in range(elements or 1) for b in range(width)]


def part(net, msb, lsb):
    low, high = sorted((pos(net, msb), pos(net, lsb)))
    return f'{net}[{msb}:{lsb}]', [(net, 0, b) for b in range(low, high + 1)]


def bit(net, index):
    return f'{net}[{index}]', [(net, 0, pos(net, index))]


def element(net, index):
    _, width, _, _ = NETS[net]
    return f'{net}[{index}]', [(net, index, b) for b in range(width)]


def concat(*members):
    bits = []
    for _, member in reversed(members):
        bits += member
    return '{' + ', '.join(text for text, _ in members) + '}', bits


# Each spelling: the alias statements, each a list of members.
SPELLINGS = {
    'part': [[part('a', 1, 0), part('b', 3, 2)]],
    'indexed': [[('a[1 +: 2]', part('a', 2, 1)[1]), ('b[3 -: 2]', part('b', 3, 2)[1])]],
    'bits': [[bit('a', 0), bit('b', 3)], [bit('a', 3), bit('b', 0)]],
    'concat_whole': [[concat(whole('c'), whole('d')), whole('a')]],
    'concat_both': [[concat(bit('a', 0), bit('a', 1)), concat(bit('b', 1), bit('b', 0))]],
    'three': [[part('a', 1, 0), part('b', 1, 0), whole('c')]],
    'cumulative': [[part('a', 3, 2), whole('c')], [whole('c'), whole('d')]],
    'overlap': [[whole('a'), concat(whole('c'), whole('d'))], [bit('c', 0), bit('b', 2)]],
    'signed': [[whole('a'), whole('s')]],
    'apart': [[whole('a'), whole('b')], [whole('f'), whole('g')], [whole('a'), whole('f')]],
    'ascending': [[part('e', 0, 1), part('a', 3, 2)]],
    'same_net': [[bit('a', 0), bit('a', 3)]],
    'arrays': [[whole('u'), whole('v')]],
    'array_element': [[element('u', 0), element('v', 1)]],
    'array_slice': [[('w[1:2]', element('w', 1)[1] + element('w', 2)[1]), whole('u')]],
}
# Each inout connection: (the port of `leaf`, its connection). A port that
# is one whole net is declared by that net; any other is a port expression,
# `.p(...)` (23.2.2.1).
INOUTS = {
    'narrow_port': (whole('p2'), whole('a')),
    'wide_port': (whole('p4'), whole('c')),
    'signed_port': (whole('ps'), whole('a')),
    'signed_outer': (whole('p4'), whole('s')),
    'part': (whole('p2'), part('a', 3, 1)),
    'concat': (whole('p4'), concat(whole('c'), bit('d', 0))),
    # A whole net of one type on both sides is collapsed (SIR_SPEC.md 3.5).
    'ascending': (whole('pe'), concat(whole('c'), whole('d'))),
    'array_element': (whole('p2'), element('u', 1)),
    'port_concat': (concat(whole('x'), whole('y')), whole('a')),
    'port_concat_select': (concat(bit('x4', 3), whole('y')), part('a', 2, 0)),
    'port_select': (part('x4', 2, 1), whole('c')),
    'port_select_wide': (part('x4', 3, 1), whole('c')),
}
INOUT_DRIVERS = ('inside', 'outside', 'strengths', 'z_bits', 'force_outside', 'force_inside')
STRENGTHS = (('strong0', 'strong1', 6, 6), ('weak0', 'weak1', 3, 3), ('pull0', 'pull1', 5, 5),
             ('supply0', 'supply1', 7, 7), ('strong0', 'weak1', 6, 3))
DRIVERS = ('one', 'all', 'strengths', 'z_bits')
CONTAINERS = ('top', 'generate', 'child')


def nets_of(statements):
    names = []
    for statement in statements:
        for _, bits in statement:
            for net, _, _ in bits:
                if net not in names:
                    names.append(net)
    return names


def drivers(kind, names, seed):
    """(net, element, strength, first value, later value) of each driver:
    one continuous assignment for each net or element."""
    rng = random.Random(seed)
    result = []
    for index, net in enumerate(names):
        _, width, _, elements = NETS[net]
        for e in range(elements or 1):
            if kind == 'one' and (index > 0 or e > 0):
                continue
            alphabet = '01z' if kind == 'z_bits' else '01'
            first = ''.join(rng.choice(alphabet) for _ in range(width))
            later = ''.join(rng.choice(alphabet) for _ in range(width))
            strength = STRENGTHS[(index + e) % len(STRENGTHS)] if kind in (
                'strengths', 'z_bits') else STRENGTHS[0]
            result.append((net, e, strength, first, later))
    return result


def leaf_nets(port):
    """The nets of `leaf` that its port names, in order."""
    return list(dict.fromkeys(net for net, _, _ in port[1]))


def target(net, e):
    return f'{net}[{e}]' if NETS[net][3] else net


def labels(net):
    """(label, bit expression, element, place) of every bit of a net."""
    _, width, ascending, elements = NETS[net]
    result = []
    for e in range(elements or 1):
        for index in range(width):
            text = f'{net}[{e}][{index}]' if elements else f'{net}[{index}]'
            result.append((text, text, e, width - 1 - index if ascending else index))
    return result


def design(spelling, kind, container):
    statements = SPELLINGS[spelling]
    names = nets_of(statements)
    driven = drivers(kind, names, f'{spelling}/{kind}')
    network = ref.Network()
    node = {}
    for net in names:
        _, width, _, elements = NETS[net]
        for e in range(elements or 1):
            for b in range(width):
                node[(net, e, b)] = network.node('wire')
    for statement in statements:
        first = statement[0][1]
        for _, bits in statement[1:]:
            for x, y in zip(first, bits):
                network.switch(node[x], node[y], 'alias')
    regs = {}
    for number, (net, e, (_, _, s0, s1), first, _) in enumerate(driven):
        width = NETS[net][1]
        for b in range(width):
            key = f'r{number}_{b}'
            regs[key] = first[width - 1 - b]
            network.device(node[(net, e, b)],
                           lambda r, v, key=key, s0=s0, s1=s1: ref.signal(r[key], s0, s1))
    network.start(regs)
    for number, (net, e, _, _, later) in enumerate(driven):
        width = NETS[net][1]
        for b in range(width):
            network.set(2, f'r{number}_{b}', later[width - 1 - b])
    expected = []
    for net in names:
        for text, _, e, b in labels(net):
            changes = network.changes[node[(net, e, b)]]
            for when in (1, 3):
                value = network.first[node[(net, e, b)]]
                for at, range_ in changes:
                    if at <= when:
                        value = range_
                expected.append(f'{text} {when} {ref.show(value)}')
    body = ''.join(f'  {NETS[net][0]}\n' for net in names)
    for number, (net, e, (s0, s1, _, _), first, _) in enumerate(driven):
        width = NETS[net][1]
        body += f"  reg [{width - 1}:0] r{number} = {width}'b{first};\n"
        body += f'  assign ({s0}, {s1}) {target(net, e)} = r{number};\n'
    for statement in statements:
        body += '  alias ' + ' = '.join(text for text, _ in statement) + ';\n'
    body += '  initial begin\n'
    for when in (1, 3):
        body += '    #1;\n' if when == 1 else '    #2;\n'
        for net in names:
            for text, expr, _, _ in labels(net):
                body += f'    $display("{text} %0d %v", $time, {expr});\n'
    body += '  end\n'
    later = ''.join(f"    r{number} = {NETS[net][1]}'b{value};\n"
                    for number, (net, _, _, _, value) in enumerate(driven))
    body += f'  initial begin\n    #2;\n{later}  end\n'
    return wrap(body, container), expected


def wrap(body, container):
    """The source with `body` in the top module, in a generate block of it,
    or in a module that the top instantiates."""
    if container == 'top':
        return 'module top;\n' + body + 'endmodule\n'
    if container == 'generate':
        inner = ''.join('  ' + line + '\n' for line in body.splitlines())
        return 'module top;\n  if (1) begin : g\n' + inner + '  end\nendmodule\n'
    return 'module part;\n' + body + 'endmodule\n\nmodule top;\n  part p();\nendmodule\n'


def bit_text(net, e, place):
    """The bit-select of the bit at `place` of element `e` of a net."""
    _, width, ascending, elements = NETS[net]
    index = width - 1 - place if ascending else place
    return f'{net}[{e}][{index}]' if elements else f'{net}[{index}]'


def inout_drivers(kind, inner, outer, seed):
    """(net, element, strength, first value, later value, inside) of each
    driver: one continuous assignment for each net or element, each net at
    its own strength."""
    rng = random.Random(seed)
    result = []
    count = 0
    for inside, names in ((True, inner), (False, outer)):
        for net in names:
            _, width, _, elements = NETS[net]
            for e in range(elements or 1):
                alphabet = '01z' if kind == 'z_bits' else '01'
                first = ''.join(rng.choice(alphabet) for _ in range(width))
                later = ''.join(rng.choice(alphabet) for _ in range(width))
                strength = STRENGTHS[count % len(STRENGTHS)]
                count += 1
                if (kind, inside) not in (('inside', False), ('outside', True)):
                    result.append((net, e, strength, first, later, inside))
    return result


def inout_design(shape, kind, container):
    """`leaf` has an inout port, `shape` of INOUTS, and the container
    instantiates it as `m`. Every bit of every net on both sides is printed
    at 1 and 3, and at 5 when a bit is forced at 2 and released at 4."""
    port, outer = INOUTS[shape]
    inner_names = leaf_nets(port)
    outer_names = nets_of([[outer]])
    driven = inout_drivers(kind, inner_names, outer_names, f'inout/{shape}/{kind}')
    network = ref.Network()
    node = {}
    for net in inner_names + outer_names:
        _, width, _, elements = NETS[net]
        for e in range(elements or 1):
            for b in range(width):
                node[(net, e, b)] = network.node('wire')
    # An identity edge for each pair of bits, from the least significant
    # end; zip stops at the narrower side.
    pairs = list(zip(port[1], outer[1]))
    for x, y in pairs:
        network.switch(node[x], node[y], 'alias')
    regs = {}
    for number, (net, e, (_, _, s0, s1), first, _, _) in enumerate(driven):
        width = NETS[net][1]
        for b in range(width):
            key = f'r{number}_{b}'
            regs[key] = first[width - 1 - b]
            network.device(node[(net, e, b)],
                           lambda r, v, key=key, s0=s0, s1=s1: ref.signal(r[key], s0, s1))
    network.start(regs)
    for number, (net, e, _, _, later, _) in enumerate(driven):
        width = NETS[net][1]
        for b in range(width):
            network.set(2, f'r{number}_{b}', later[width - 1 - b])
    forced = None
    if kind == 'force_outside':
        forced = (pairs[0][1], bit_text(*pairs[0][1]), 'x')
    elif kind == 'force_inside':
        forced = (pairs[-1][0], 'm.' + bit_text(*pairs[-1][0]), 'z')
    times = (1, 3) if forced is None else (1, 3, 5)
    if forced is not None:
        network.force(2, node[forced[0]], forced[2])
        network.release(4, node[forced[0]])
    expected = []
    shown = [(net, '') for net in outer_names] + [(net, 'm.') for net in inner_names]
    for net, prefix in shown:
        for text, _, e, b in labels(net):
            changes = network.changes[node[(net, e, b)]]
            for when in times:
                value = network.first[node[(net, e, b)]]
                for at, range_ in changes:
                    if at <= when:
                        value = range_
                expected.append(f'{prefix}{text} {when} {ref.show(value)}')
    # The module with the inout port, and its drivers.
    name, _ = port
    whole_port = name in NETS and len(port[1]) == NETS[name][1]
    leaf = f'module leaf({name if whole_port else ".p(" + name + ")"});\n'
    leaf += ''.join(f'  inout {NETS[net][0]}\n' for net in inner_names)
    later = ''
    for number, (net, e, (s0, s1, _, _), first, value, inside) in enumerate(driven):
        if inside:
            width = NETS[net][1]
            leaf += f"  reg [{width - 1}:0] r{number} = {width}'b{first};\n"
            leaf += f'  assign ({s0}, {s1}) {target(net, e)} = r{number};\n'
            later += f"    r{number} = {width}'b{value};\n"
    if later:
        leaf += f'  initial begin\n    #2;\n{later}  end\n'
    leaf += 'endmodule\n'
    body = ''.join(f'  {NETS[net][0]}\n' for net in outer_names)
    later = ''
    for number, (net, e, (s0, s1, _, _), first, value, inside) in enumerate(driven):
        if not inside:
            width = NETS[net][1]
            body += f"  reg [{width - 1}:0] r{number} = {width}'b{first};\n"
            body += f'  assign ({s0}, {s1}) {target(net, e)} = r{number};\n'
            later += f"    r{number} = {width}'b{value};\n"
    body += f'  leaf m({outer[0]});\n'
    body += '  initial begin\n'
    for when in times:
        body += '    #1;\n' if when == 1 else '    #2;\n'
        for net, prefix in shown:
            for text, expr, _, _ in labels(net):
                body += f'    $display("{prefix}{text} %0d %v", $time, {prefix}{expr});\n'
    body += '  end\n'
    if later:
        body += f'  initial begin\n    #2;\n{later}  end\n'
    if forced is not None:
        body += (f"  initial begin\n    #2 force {forced[1]} = 1'b{forced[2]};\n"
                 f'    #2 release {forced[1]};\n  end\n')
    return wrap(body, container) + '\n' + leaf, expected


def charged():
    """trireg nets of different sizes joined by alias: the bits are one
    node, which holds the larger charge (6.6.4.1)."""
    network = ref.Network()
    small = [network.node('trireg', 1) for _ in range(2)]
    large = [network.node('trireg', 4) for _ in range(4)]
    whole_a = network.node('trireg', 1)
    whole_b = network.node('trireg', 4)
    # Joined and never driven, they start as x at their sizes (6.7.1).
    idle_x = network.node('trireg', 4)
    idle_y = [network.node('trireg', 2) for _ in range(2)]
    network.switch(idle_x, idle_y[0], 'alias')
    for x, y in zip(small, large[1:3]):
        network.switch(x, y, 'alias')
    network.switch(whole_a, whole_b, 'alias')
    for n in small + [whole_a]:
        network.device(n, lambda r, v: ref.bufif1('1', r['en']))
    network.device(large[3], lambda r, v: ref.bufif1('0', r['en']))
    network.start({'en': '1'})
    network.set(10, 'en', '0')
    source = ('module top;\n  reg en = 1;\n  trireg (small) [1:0] t;\n  trireg (large) [3:0] r;\n'
              '  trireg (small) p;\n  trireg (large) q;\n'
              '  trireg (large) x;\n  trireg [1:0] y;\n'
              '  alias t = r[2:1];\n  alias p = q;\n  alias x = y[0];\n'
              "  bufif1 g0(t[0], 1'b1, en), g1(t[1], 1'b1, en), g2(p, 1'b1, en);\n"
              "  bufif1 g3(r[3], 1'b0, en);\n"
              '  initial #10 en = 0;\n  initial begin\n')
    names = [('t[0]', small[0]), ('t[1]', small[1])] + [
        (f'r[{i}]', large[i]) for i in range(4)] + [('p', whole_a), ('q', whole_b), ('x', idle_x),
                                                    ('y[0]', idle_y[0]), ('y[1]', idle_y[1])]
    expected = []
    for when in (5, 15):
        source += f'    #{5 if when == 5 else 10};\n'
        for text, n in names:
            source += f'    $display("{text} %0d %v", $time, {text});\n'
            value = network.first[n]
            for at, range_ in network.changes[n]:
                if at <= when:
                    value = range_
            expected.append(f'{text} {when} {ref.show(value)}')
    return source + '  end\nendmodule\n', expected


def charged_inout():
    """trireg nets joined through parts of inout ports: a trireg bit keeps
    its own node (proposal section 2), whose charge reaches the port's wire
    when both are open, and a pull of the port's tri0 is still a root."""
    network = ref.Network()
    a = network.node('trireg', 1)
    b = network.node('wire')
    t = [network.node('trireg', 4) for _ in range(2)]
    z = network.node('wire')
    tc = [network.node('trireg', 2) for _ in range(2)]
    q = {name: [network.node('wire') for _ in range(2)] for name in ('u', 'v', 'w')}
    kq = network.node('wire')
    # A trireg port: its bits are the inner side of the joins.
    nq = [network.node('trireg', 2) for _ in range(2)]
    e = [network.node('wire') for _ in range(3)]
    for (x, y) in ((q['u'][0], b), (q['u'][1], a), (q['v'][0], z), (q['v'][1], t[1]),
                   (q['w'][0], t[0]), (kq, tc[0]), (nq[0], e[0]), (nq[1], e[1])):
        network.switch(x, y, 'alias')
    network.device(e[0], lambda r, v: ref.bufif1('1', r['en']))
    network.device(e[1], lambda r, v: ref.bufif1('0', r['en']))
    for name in q:
        network.device(q[name][0], lambda r, v: ref.bufif1('1', r['en']))
        network.device(q[name][1], lambda r, v: ref.bufif1('0', r['en']))
    # tri0 nets: an implicit pull0 (VALUE_SEMANTICS.md 5.5).
    network.device(z, lambda r, v: ref.signal('0', 5, 5))
    network.device(kq, lambda r, v: ref.signal('0', 5, 5))
    network.start({'en': '1'})
    network.set(10, 'en', '0')
    source = ('module p(inout [1:0] q, input en);\n'
              "  bufif1 g0(q[0], 1'b1, en), g1(q[1], 1'b0, en);\nendmodule\n\n"
              'module pt(inout tri0 q);\nendmodule\n\n'
              'module pc(inout trireg [1:0] q);\nendmodule\n\n'
              'module top;\n  reg en = 1;\n  trireg (small) a;\n  wire b;\n'
              '  trireg (large) [1:0] t;\n  tri0 z;\n  trireg [1:0] tc;\n  wire [2:0] e;\n'
              '  p u({a, b}, en), v({t[1], z}, en), w(t[0], en);\n  pt k(tc[0]);\n'
              '  pc n(e[1:0]);\n'
              "  bufif1 g4(e[0], 1'b1, en), g5(e[1], 1'b0, en);\n"
              '  initial #10 en = 0;\n  initial begin\n')
    names = [('a', a), ('b', b), ('t[0]', t[0]), ('t[1]', t[1]), ('z', z), ('tc[0]', tc[0]),
             ('tc[1]', tc[1])] + [(f'{name}.q[{i}]', q[name][i]) for name in q
                                  for i in range(2)] + [('k.q', kq)] + [
                                      (f'n.q[{i}]', nq[i]) for i in range(2)] + [
                                      (f'e[{i}]', e[i]) for i in range(3)]
    expected = []
    for when in (5, 15):
        source += f'    #{5 if when == 5 else 10};\n'
        for text, n in names:
            source += f'    $display("{text} %0d %v", $time, {text});\n'
            value = network.first[n]
            for at, range_ in network.changes[n]:
                if at <= when:
                    value = range_
            expected.append(f'{text} {when} {ref.show(value)}')
    return source + '  end\nendmodule\n', expected


def array_slice():
    """An inout port that is an array of nets, connected to a slice of a
    larger one: element by element from the left bounds (7.6, 23.3.3)."""
    source = '''module leaf(inout wire [1:0] p [0:1], input bit on);
  assign p[0] = on ? 2'b1z : 'z;
  assign (weak1, weak0) p[1] = on ? 2'b01 : 'z;
endmodule

module top;
  wire [1:0] w [3:0];
  bit on, out;
  leaf m(w[2:1], on);
  assign w[2] = out ? 2'bz0 : 'z;
  assign w[1] = out ? 2'b1z : 'z;
  assign w[3] = 2'b11;
  initial begin
    #1 $display("%b %b %b %b | %b %b", w[3], w[2], w[1], w[0], m.p[0], m.p[1]);
    on = 1;
    #1 $display("%b %b %b %b | %b %b", w[3], w[2], w[1], w[0], m.p[0], m.p[1]);
    out = 1;
    #1 $display("%b %b %b %b | %b %b", w[3], w[2], w[1], w[0], m.p[0], m.p[1]);
    on = 0;
    #1 $display("%b %b %b %b | %b %b", w[3], w[2], w[1], w[0], m.p[0], m.p[1]);
  end
endmodule
'''
    return source, ['11 zz zz zz | zz zz', '11 1z 01 zz | 1z 01', '11 10 11 zz | 10 11',
                    '11 z0 1z zz | z0 1z']


def unsupported():
    """(name, source, message): forms that stay unsupported."""
    yield ('forced_part', "module top;\n  wire [1:0] a, b;\n  alias a[0] = b[1];\n"
           "  initial force b[1] = 1'b1;\nendmodule\n", 'an alias of parts of a forced net')
    yield ('uwire_part', 'module top;\n  uwire [1:0] a, b;\n  alias a[0] = b[1];\nendmodule\n',
           'an alias of parts of uwire nets')
    yield ('shapes', 'module top;\n  wire [1:0] u[2];\n  wire [3:0] w;\n  alias u = w;\nendmodule\n',
           'an alias of arrays of nets of different shapes')
    # A call that changes something cannot give the bits of several signals:
    # it would run once for each (SIR_SPEC.md 3.5).
    yield ('multiport_call', 'module leaf(.p({x, y}));\n  input x;\n  input y;\n'
           'endmodule\n\nmodule top;\n  leaf m($random);\nendmodule\n',
           'a call that changes something in the connection of a port made of several signals')


def errors():
    """(name, source, message): switch terminals that 28.8 and 28.3.6 do
    not allow."""
    yield ('vector_terminal', 'module top;\n  wire [1:0] a;\n  wire b;\n  tran t(a, b);\nendmodule\n',
           'a terminal of a bidirectional switch is one bit unless the switch is an array of '
           'instances (28.8, 28.3.6)')
    # slang reports a terminal of an array of switches that is neither one
    # bit nor one bit for each instance itself (28.3.6), for rtran, rtranif0
    # and rtranif1 and, since slang ee345d42, for tran, tranif0 and tranif1.
    for kind in ('tran', 'tranif0', 'tranif1'):
        control = ", 1'b1" if 'if' in kind else ''
        yield (f'array_terminal_{kind}',
               f'module top;\n  wire [2:0] a;\n  wire [1:0] b;\n  {kind} t[1:0](a, b{control});\n'
               'endmodule\n',
               "cannot connect 'logic[2:0]' to each port of type 'logic' in 't'")


def cases():
    for spelling in SPELLINGS:
        for kind in DRIVERS:
            for container in CONTAINERS:
                source, expected = design(spelling, kind, container)
                yield {'name': f'join_alias_{spelling}_{kind}_{container}', 'source': source,
                       'expected_lines': expected}
    source, expected = charged()
    yield {'name': 'join_alias_trireg', 'source': source, 'expected_lines': expected}
    for shape in INOUTS:
        for kind in INOUT_DRIVERS:
            for container in CONTAINERS:
                source, expected = inout_design(shape, kind, container)
                yield {'name': f'join_inout_{shape}_{kind}_{container}', 'source': source,
                       'expected_lines': expected}
    source, expected = charged_inout()
    yield {'name': 'join_inout_trireg', 'source': source, 'expected_lines': expected}
    source, expected = array_slice()
    yield {'name': 'join_inout_array_slice', 'source': source, 'expected_lines': expected}
    for name, source, message in unsupported():
        yield {'name': 'join_unsupported_' + name, 'source': source, 'expected_stdout': '',
               'expected_exit': 2, 'diagnostic': 'unsupported: ' + message}
    for name, source, message in errors():
        yield {'name': 'join_error_' + name, 'source': source, 'expected_stdout': '',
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
