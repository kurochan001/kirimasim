#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Matrices of capacitive networks (P6 M5, step 2).

Approved 2026-12-06: docs/notes/p6-charge-storage-proposal.md section 3,
UNSPECIFIED_BEHAVIOR.md O16. In each world of a network, the charge of
each trireg bit that nothing may drive is a source, carried through the
switches that conduct and reduced by Table 28-8 through resistive ones;
only nodes that nothing may drive take or pass it. A MOS switch carries it
one way only. Each change is one resolution, with the stored values from
before it.

The matrix is the joining device (JOINS) x the shape (SHAPES): two trireg
nets, each with its own bufif1, joined directly, through a wire, or
through a third trireg of medium size that nothing drives. Each
case holds a network for each pair of sizes, through one stimulus (STEPS)
that changes one register at a time: it stores different values on the
two sides, joins and separates them with controls of 0, 1 and x, drives
one side through the join, and drives x. Then come cases written anew
after Figures 6-1, 6-2, 6-3 and 28-26 of IEEE 1800-2023. The expected
lines come from tools/charge_reference.py, never from simulator output.
Icarus Verilog 13.0 and 14.0 (devel) report trireg nets as not supported.

Each net is sampled half a nanosecond after every whole nanosecond, so no
sample races a change; a line names the net, the nanosecond and the %v
text whenever that text changes.
"""

import argparse
import json
from pathlib import Path

import charge_reference as ref
import gen_charge_matrix as base

TICK = base.TICK
STEP = 20
SIZES = ('small', 'medium', 'large')
JOINS = ('tran', 'rtran', 'tranif1', 'tranif0', 'rtranif1', 'rtranif0',
         'nmos', 'pmos', 'rnmos', 'rpmos')
SHAPES = ('pair', 'via_wire', 'chain')
# The registers at the start, then one change of one register per step.
START = {'da': '1', 'ea': '1', 'db': '0', 'eb': '1', 'c': '0'}
STEPS = [
    ('eb', '0'),  # b holds 0, or what reaches it
    ('ea', '0'),  # a holds 1
    ('c', '1'),  # join: the larger charge wins, equal ones give x
    ('c', '0'),  # separate: each keeps what it stored
    ('ea', '1'),
    ('ea', '0'),
    ('eb', '1'),
    ('eb', '0'),
    ('c', 'x'),  # a join that may or may not conduct
    ('c', '1'),
    ('ea', '1'),  # a drives b through the join
    ('c', '0'),
    ('ea', '0'),
    ('c', '1'),
    ('db', '1'),  # no change while b's driver is off
    ('eb', '1'),
    ('eb', '0'),
    ('c', 'x'),
    ('da', 'x'),
    ('ea', '1'),  # x driven, while the join may conduct
    ('ea', '0'),
    ('c', '0'),
    ('c', '1'),
]
END = (len(STEPS) + 2) * STEP


def stimulus():
    body = ''.join(f"  reg {name} = 1'b{value};\n" for name, value in START.items())
    body += '  initial begin\n'
    for name, value in STEPS:
        body += f"    #{STEP} {name} = 1'b{value};\n"
    return body + '  end\n'


def run_steps(network):
    network.start(START)
    for index, (name, value) in enumerate(STEPS, start=1):
        network.set(index * STEP * TICK, name, value)


def join(kind, a, b, name):
    """Source text and reference of one join from a to b; a MOS switch
    drives b from a."""
    if kind.endswith('mos'):
        return f'  {kind} {name}({b}, {a}, c);\n'
    if kind in ('tran', 'rtran'):
        return f'  {kind} {name}({a}, {b});\n'
    return f'  {kind} {name}({a}, {b}, c);\n'


def connect(network, kind, a, b):
    if kind.endswith('mos'):
        network.device(b, lambda regs, values: ref.mos(kind, values[a], regs['c']))
    else:
        network.switch(a, b, kind, None if kind in ('tran', 'rtran') else 'c')


def matrix_design(kind, shape):
    source = '`timescale 1ns/100ps\nmodule top;\n' + stimulus()
    network = ref.Network()
    names = []
    index = 0
    for size_a in SIZES:
        for size_b in SIZES:
            a, b, w = (f't_a{index}', f't_b{index}', f't_w{index}')
            source += f'  trireg ({size_a}) {a};\n  trireg ({size_b}) {b};\n'
            source += f'  bufif1 ga{index}({a}, da, ea);\n  bufif1 gb{index}({b}, db, eb);\n'
            node_a = network.node('trireg', ref.SIZES[size_a])
            node_b = network.node('trireg', ref.SIZES[size_b])
            network.device(node_a, lambda regs, values: ref.bufif1(regs['da'], regs['ea']))
            network.device(node_b, lambda regs, values: ref.bufif1(regs['db'], regs['eb']))
            nodes = [(f'a{index}', node_a), (f'b{index}', node_b)]
            if shape == 'pair':
                source += join(kind, a, b, f'j{index}')
                connect(network, kind, node_a, node_b)
            else:
                middle = shape == 'chain'
                source += f'  trireg {w};\n' if middle else f'  wire {w};\n'
                source += join(kind, a, w, f'j{index}') + join(kind, w, b, f'k{index}')
                node_w = network.node('trireg', 2) if middle else network.node('wire')
                connect(network, kind, node_a, node_w)
                connect(network, kind, node_w, node_b)
                nodes.append((f'w{index}', node_w))
            names += nodes
            index += 1
    run_steps(network)
    expected = []
    for name, node in names:
        expected += base.sample_lines(name, network.view(node), END)
    source += base.sampler([name for name, _ in names], END) + 'endmodule\n'
    return source, expected


def figures():
    """Designs written anew after the figures of 6.6.4 and 28.16.2.2: the
    same kinds of connection and events, with other names, times and
    observation."""
    # Figure 6-1: a gate's output reaches a trireg through two nmos
    # switches with a wire between; when the first turns off the wire is z
    # and the trireg holds its 1 at medium.
    network = ref.Network()
    mid = network.node('wire')
    d = network.node('trireg', 2)
    out = network.node('wire')
    network.device(out, lambda r, v: ref.signal('1' if r['p'] == '1' and r['q'] == '1'
                                                else '0'))
    network.device(mid, lambda r, v: ref.mos('nmos', v[out], r['p']))
    network.device(d, lambda r, v: ref.mos('nmos', v[mid], r['q']))
    network.start({'p': '1', 'q': '1'})
    network.set(15 * TICK, 'p', '0')
    network.set(35 * TICK, 'q', '0')
    network.set(55 * TICK, 'p', '1')
    network.set(75 * TICK, 'q', '1')
    source = ('`timescale 1ns/100ps\nmodule top;\n'
              "  reg p = 1'b1, q = 1'b1;\n  wire t_out, t_mid;\n  trireg t_d;\n"
              '  and g(t_out, p, q);\n  nmos m1(t_mid, t_out, p);\n  nmos m2(t_d, t_mid, q);\n'
              "  initial begin\n    #15 p = 1'b0;\n    #20 q = 1'b0;\n    #20 p = 1'b1;\n"
              "    #20 q = 1'b1;\n  end\n")
    names = (('out', out), ('mid', mid), ('d', d))
    expected = [line for name, node in names
                for line in base.sample_lines(name, network.view(node), 100)]
    yield 'figure_6_1', source + base.sampler([n for n, _ in names], 100) + 'endmodule\n', expected

    # Figure 6-2: two networks, each a driver through an nmos into a trireg
    # joined by a tranif1 to another; joined again after both store, the
    # larger charge wins and equal charges give x.
    network = ref.Network()
    big = network.node('trireg', 4)
    little = network.node('trireg', 1)
    one = network.node('trireg', 2)
    two = network.node('trireg', 2)
    network.device(big, lambda r, v: ref.mos('nmos', ref.signal(r['x']), r['g']))
    network.device(one, lambda r, v: ref.mos('nmos', ref.signal(r['y']), r['g']))
    network.switch(big, little, 'tranif1', 'h')
    network.switch(one, two, 'tranif1', 'h')
    regs = {'g': '1', 'h': '1', 'x': '1', 'y': '1'}
    events = [(12, 'h', '0'), (24, 'x', '0'), (36, 'y', '0'), (48, 'g', '0'), (60, 'h', '1'),
              (72, 'h', '0'), (84, 'g', '1'), (96, 'h', '1')]
    network.start(regs)
    for at, name, value in events:
        network.set(at * TICK, name, value)
    source = ('`timescale 1ns/100ps\nmodule top;\n'
              "  reg g = 1'b1, h = 1'b1, x = 1'b1, y = 1'b1;\n"
              '  trireg (large) t_big;\n  trireg (small) t_little;\n'
              '  trireg t_one, t_two;\n'
              '  nmos n1(t_big, x, g);\n  nmos n2(t_one, y, g);\n'
              '  tranif1 s1(t_big, t_little, h);\n  tranif1 s2(t_one, t_two, h);\n'
              '  initial begin\n')
    last = 0
    for at, name, value in events:
        source += f"    #{at - last} {name} = 1'b{value};\n"
        last = at
    source += '  end\n'
    names = (('big', big), ('little', little), ('one', one), ('two', two))
    expected = [line for name, node in names
                for line in base.sample_lines(name, network.view(node), 110)]
    yield 'figure_6_2', source + base.sampler([n for n, _ in names], 110) + 'endmodule\n', expected

    # Figure 6-3: a strong driver through a tranif1 into a large trireg,
    # joined by another tranif1 to a small one; the small one shows the
    # large charge while joined and its own when not.
    network = ref.Network()
    src = network.node('wire')
    big = network.node('trireg', 4)
    little = network.node('trireg', 1)
    network.device(src, lambda r, v: ref.signal(r['v']))
    network.switch(src, big, 'tranif1', 'f')
    network.switch(big, little, 'tranif1', 'k')
    events = [(7, 'f', '0'), (19, 'k', '0'), (31, 'k', '1'), (43, 'k', '0'), (55, 'v', '0'),
              (67, 'f', '1'), (79, 'f', '0'), (91, 'k', '1')]
    network.start({'v': '1', 'f': '1', 'k': '1'})
    for at, name, value in events:
        network.set(at * TICK, name, value)
    source = ('`timescale 1ns/100ps\nmodule top;\n'
              "  reg v = 1'b1, f = 1'b1, k = 1'b1;\n  wire t_src;\n"
              '  trireg (large) t_big;\n  trireg (small) t_little;\n'
              '  assign t_src = v;\n'
              '  tranif1 s1(t_src, t_big, f);\n  tranif1 s2(t_big, t_little, k);\n'
              '  initial begin\n')
    last = 0
    for at, name, value in events:
        source += f"    #{at - last} {name} = 1'b{value};\n"
        last = at
    source += '  end\n'
    names = (('big', big), ('little', little))
    expected = [line for name, node in names
                for line in base.sample_lines(name, network.view(node), 100)]
    yield 'figure_6_3', source + base.sampler([n for n, _ in names], 100) + 'endmodule\n', expected

    # Figure 28-26: an nmos drives a large trireg with a decay time; turned
    # off for less than the decay time it holds, for more it ends at x. A
    # second nmos passes the held charge on to a small trireg, which is
    # driven by it and so shows the large strength.
    network = ref.Network()
    cap = network.node('trireg', 4, 50 * TICK)
    copy = network.node('trireg', 1)
    network.device(cap, lambda r, v: ref.mos('nmos', ref.signal(r['data']), r['gate']))
    network.device(copy, lambda r, v: ref.mos('nmos', v[cap], r['pass']))
    events = [(8, 'gate', '0'), (40, 'gate', '1'), (46, 'gate', '0'), (70, 'data', '0'),
              (130, 'pass', '0'), (140, 'gate', '1'), (150, 'gate', '0'), (160, 'pass', '1')]
    network.start({'data': '1', 'gate': '1', 'pass': '1'})
    for at, name, value in events:
        network.set(at * TICK, name, value)
    source = ('`timescale 1ns/100ps\nmodule top;\n'
              "  reg data = 1'b1, gate = 1'b1, pass = 1'b1;\n"
              '  trireg (large) #(0, 0, 50) t_cap;\n  trireg (small) t_copy;\n'
              '  nmos n1(t_cap, data, gate);\n  nmos n2(t_copy, t_cap, pass);\n'
              '  initial begin\n')
    last = 0
    for at, name, value in events:
        source += f"    #{at - last} {name} = 1'b{value};\n"
        last = at
    source += '  end\n'
    names = (('cap', cap), ('copy', copy))
    expected = [line for name, node in names
                for line in base.sample_lines(name, network.view(node), 240)]
    yield ('figure_28_26', source + base.sampler([n for n, _ in names], 240) + 'endmodule\n',
           expected)


def cases():
    for kind in JOINS:
        for shape in SHAPES:
            source, expected = matrix_design(kind, shape)
            yield {'name': f'charge_net_{kind}_{shape}', 'source': source,
                   'expected_lines': expected}
    for name, source, expected in figures():
        yield {'name': 'charge_net_' + name, 'source': source, 'expected_lines': expected}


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
