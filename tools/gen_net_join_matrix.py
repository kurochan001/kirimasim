#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Matrices of nets joined bit by bit (P6 M5, step 3): alias statements.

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
unsupported and the errors of switch terminals (section 7). The expected
lines come from tools/charge_reference.py, never from simulator output.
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
    if container == 'top':
        source = 'module top;\n' + body + 'endmodule\n'
    elif container == 'generate':
        inner = ''.join('  ' + line + '\n' for line in body.splitlines())
        source = 'module top;\n  if (1) begin : g\n' + inner + '  end\nendmodule\n'
    else:
        source = 'module part;\n' + body + 'endmodule\n\nmodule top;\n  part p();\nendmodule\n'
    return source, expected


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


def unsupported():
    """(name, source, message): forms that stay unsupported."""
    yield ('forced_part', "module top;\n  wire [1:0] a, b;\n  alias a[0] = b[1];\n"
           "  initial force b[1] = 1'b1;\nendmodule\n", 'an alias of parts of a forced net')
    yield ('uwire_part', 'module top;\n  uwire [1:0] a, b;\n  alias a[0] = b[1];\nendmodule\n',
           'an alias of parts of uwire nets')
    yield ('shapes', 'module top;\n  wire [1:0] u[2];\n  wire [3:0] w;\n  alias u = w;\nendmodule\n',
           'an alias of arrays of nets of different shapes')


def errors():
    """(name, source, message): switch terminals that 28.8 and 28.3.6 do
    not allow."""
    yield ('vector_terminal', 'module top;\n  wire [1:0] a;\n  wire b;\n  tran t(a, b);\nendmodule\n',
           'a terminal of a bidirectional switch is one bit unless the switch is an array of '
           'instances (28.8, 28.3.6)')
    # slang reports rtran, rtranif0 and rtranif1 itself (cannot connect).
    for kind in ('tran', 'tranif0', 'tranif1'):
        control = ", 1'b1" if 'if' in kind else ''
        yield (f'array_terminal_{kind}',
               f'module top;\n  wire [2:0] a;\n  wire [1:0] b;\n  {kind} t[1:0](a, b{control});\n'
               'endmodule\n',
               'a terminal of an array of switch instances has one bit, or one bit for each '
               'instance (28.3.6)')


def cases():
    for spelling in SPELLINGS:
        for kind in DRIVERS:
            for container in CONTAINERS:
                source, expected = design(spelling, kind, container)
                yield {'name': f'join_alias_{spelling}_{kind}_{container}', 'source': source,
                       'expected_lines': expected}
    source, expected = charged()
    yield {'name': 'join_alias_trireg', 'source': source, 'expected_lines': expected}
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
