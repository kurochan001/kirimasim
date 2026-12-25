#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Nets declared interconnect (IEEE 1800-2023 6.6.8, 6.7.1, 10.11, 23.3.3.7,
28.3.6; SIR_SPEC.md 3.7).

An interconnect net is one net with the nets that its ports, gates and
aliases connect to it. So each generated design is written twice: with
interconnect nets, and with a net of the type that they take in their place.
Both must print the same values. The other designs have values of their own,
or are to be reported.

axes: type of the value x shape of the array x kind of the nets x how the net
reaches the ports (directly, through interconnect ports, by an alias, in a
generate block, through an interface) x drivers and readers (of a port
or an inout port, of the whole net or an element) x delay"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import random
import subprocess
import sys
import tempfile
from pathlib import Path

HEAD = '''`timescale 1ns/1ns
package types;
  typedef struct packed { logic [2:0] a; logic b; } rec_t;
  typedef struct { logic [3:0] a; logic b; } plain_t;
  typedef struct { real level; int count; } pair_t;
  function automatic real sum(input real drivers[]);
    sum = 0; foreach (drivers[i]) sum += drivers[i];
  endfunction
  nettype real sum_t with sum;
  nettype pair_t pair_net_t;
endpackage
import types::*;
'''

# The type, its width (0: not integral), the net kinds, and two values.
TYPES = {
    'logic': (1, ('wire', 'wand', 'wor', 'tri0', 'tri1'), ("1'b1", "1'b0")),
    'logic [6:0]': (7, ('wire', 'wand', 'wor', 'tri1'), ("7'h5a", "7'b01xz101")),
    'logic signed [3:0]': (4, ('wire', 'wor'), ("-4'sd3", "4'sd5")),
    'logic [1:0][2:0]': (6, ('wire', 'wand'), ("6'o52", "6'o17")),
    'rec_t': (4, ('wire', 'tri0'), ("4'b1011", "4'b0100")),
    'plain_t': (0, ('wire',), ("'{4'h9, 1'b1}", "'{4'h6, 1'b0}")),
    'sum_t': (0, ('',), ('1.5', '-4.25')),
    'pair_net_t': (0, ('',), ("'{0.5, 7}", "'{2.5, -1}")),
}
VALUES = {'sum_t': 'real', 'pair_net_t': 'pair_t'}


def design(name, seed):
    """The two designs of one choice."""
    rng = random.Random(f'{name}/{seed}')
    width, kinds, values = TYPES[name]
    shape = rng.choice(['', '', '[3]', '[2:0]', '[1:2]'])
    count = {'': 1, '[1:2]': 2}.get(shape, 3)
    first = {'[1:2]': 1}.get(shape, 0)
    indices = [f'[{first + k}]' for k in range(count)] if shape else ['']
    ranged = width > 0 and rng.random() < 0.6
    # slang reads the delay after the name of a type as its parameters.
    delay = rng.choice(['', '', '#2']) if name.startswith('logic') else ''
    way = rng.choice(['direct', 'child', 'child', 'grandchild', 'alias', 'generate', 'interface'])
    if name == 'pair_net_t':
        way = rng.choice(['direct', 'alias', 'generate', 'interface'])  # An inout port may drive.
    if delay:
        way = rng.choice(['direct', 'generate'])

    def net(kind):
        return f'{kind} {name}'.strip()

    typed = net('wire' if kinds != ('',) else '')
    dimension = f'[{width - 1}:0] ' if ranged else ''

    def link(typeless, names, late=delay):
        declared = f'interconnect {dimension}' if typeless else f'{typed} '
        return declared + (late + ' ' if late else '') + ', '.join(n + shape for n in names)

    # The modules at the ends. A source drives its value while its bit is on.
    modules, ends, readers = [], [], []
    kind = rng.choice(kinds)
    resolves = name != 'pair_net_t'
    released = {'plain_t': "'{'z, 'z}", 'sum_t': '0.0'}.get(name, "'z")

    def end(k, role):
        # The whole net, one of its elements, or, for a source, a part.
        element = shape != '' and rng.random() < 0.4 and role == 'reader'
        dims = '' if element else shape
        at = rng.choice(indices) if element else ''
        module = f'{role}{k}'
        if role == 'reader':
            # A net that an inout port joins to one with a delay has the value
            # before the delay (UNSPECIFIED_BEHAVIOR.md O13).
            port = rng.choice(['input', 'input', 'inout']) if resolves and not delay else 'input'
            modules.append(f'module {module}({port} {typed} p{dims});\nendmodule')
            ends.append((module, at, ''))
            readers.append((f'{module}_i.p', indices if dims else ['']))
            return
        port = rng.choice(['output', 'inout']) if resolves and not delay else 'output'
        port_kind = kind if port == 'inout' else 'wire'
        body = []
        for n, index in enumerate(indices):
            value = values[(n + k) % 2]
            body.append(f'  assign p{index} = on[{n}] ? {value} : '
                        + (released if resolves else values[(n + k + 1) % 2]) + ';')
        declared = net(port_kind if kinds != ('',) else '')
        modules.append(f'module {module}({port} {declared} p{shape}, input bit [2:0] on);\n'
                       + '\n'.join(body) + '\nendmodule')
        ends.append((module, '', f', on[{3 * k + 2}:{3 * k}]'))

    # The ports of several drivers do not meet on a typed net with a delay yet
    # ('delays' below has them on an interconnect net).
    for k in range(rng.randrange(1, 4) if resolves and not delay else 1):
        end(k, 'source')
    for k in range(rng.randrange(1, 4)):
        end(k, 'reader')
    rng.shuffle(ends)

    def built(typeless):
        def instances(chosen, target):
            return '\n'.join(f'  {module} {module}_i({target}{at}{rest});'
                             for module, at, rest in chosen)

        text, inside, prefix = list(modules), [], {}
        port = f'inout {link(typeless, ["p"], "")}, input bit [8:0] on'
        half = len(ends) // 2
        if way in ('child', 'grandchild'):
            text.append(f'module middle({port});\n{instances(ends[:half], "p")}\nendmodule')
            prefix = {module: 'm.' for module, _, _ in ends[:half]}
            if way == 'grandchild':
                text.append(f'module around({port});\n  middle m(p, on);\nendmodule')
                prefix = {module: 'n.m.' for module in prefix}
            holder = 'around n' if way == 'grandchild' else 'middle m'
            inside = [f'  {link(typeless, ["link", "spare"])};', f'  {holder}(link, on);',
                      instances(ends[half:], 'link')]
        elif way == 'alias':
            inside = [f'  {link(typeless, ["link"])};', f'  {link(typeless, ["other"])};',
                      '  alias link = other;' if not shape else
                      '\n'.join(f'  alias other{i} = link{i};' for i in indices),
                      instances(ends[:half], 'other'), instances(ends[half:], 'link')]
        elif way == 'generate':
            inside = ['  if (1) begin : g', f'  {link(typeless, ["link"])};',
                      instances(ends, 'link'), '  end']
            prefix = {module: 'g.' for module, _, _ in ends}
        elif way == 'interface':
            text.append(f'interface wires;\n  {link(typeless, ["link"])};\nendinterface')
            inside = ['  wires w();', instances(ends, 'w.link')]
        else:
            inside = [f'  {link(typeless, ["link"])};', instances(ends, 'link')]
        shown = []
        for reader, elements in readers:
            path = prefix.get(reader.split('_i')[0], '') + reader
            shown += [path + index for index in elements]
        steps = ''.join(f"    on = 9'o{value:03o}; #1 show(); #3 show();\n" for value in steps_)
        return (HEAD + '\n'.join(text) + '\nmodule top;\n  bit [8:0] on;\n' + '\n'.join(inside)
                + '\n  task show();\n    $display("%0t'
                + ' %p' * len(shown) + '", $time, ' + ', '.join(shown)
                + ');\n  endtask\n  initial begin\n    #1 show(); #3 show();\n' + steps
                + '  end\nendmodule\n')

    steps_ = [rng.randrange(512) for _ in range(6)]
    return built(True), built(False)


FIXED = {
    # 23.3.3.7.2, 28.3.6: at a terminal of a gate the net is a scalar wire, and
    # an array of gates takes a bit for each.
    'gates': ('''
module top;
  interconnect a, b, y, z, low, high, on; interconnect [1:0] pair; interconnect [2:0] many;
  logic p, q, c; wire w, v, o; wire [1:0] seen, back; wire [2:0] three;
  buf ga(a, p), gb(b, q), gc(on, c), bo(o, c);
  and g1(y, a, b); nand g2(z, a, b);
  buf show1(w, y), show2(v, z);
  buf g3[1:0](pair, {a, b}), g4[1:0](seen, pair);
  tranif1 t(low, a, on); buf show3(back[0], low); pullup u(low);
  bufif1 d1(high, p, c), d2(high, q, on); buf show4(back[1], high);
  nmos m[2:0](many, {a, b, a}, {o, o, c}); buf show5[2:0](three, many);
  initial for (int i = 0; i < 8; i++) begin
    {c, p, q} = 3'(i); #1 $display("%b%b%b %b %b %b %b %b", c, p, q, w, v, seen, back, three);
  end
endmodule
''', ['000 0 1 00 x1 xxx', '001 0 1 01 x1 xxx', '010 0 1 10 x1 xxx', '011 1 0 11 x1 xxx',
      '100 0 1 00 00 000', '101 0 1 01 x0 010', '110 0 1 10 x1 101', '111 1 0 11 11 111']),
    # 6.6.8: selects of the packed and unpacked dimensions, concatenations of
    # such nets, and an array of instances with a bit for each (28.3.6).
    'selects': ('''
module full(output wire logic s, co, input wire logic a, b, ci);
  assign {co, s} = 2'(a) + b + ci;
endmodule
module bits(output wire logic [3:0] p, input bit [3:0] v); assign p = v; endmodule
module sum(input wire logic [4:0] p); endmodule
module one(input wire logic p); endmodule
module two(input wire logic [1:0] p); endmodule
module swap(inout interconnect [3:0] p, inout interconnect q[4]);
  alias p = {q[0], q[1], q[2], q[3]};
endmodule
module top;
  localparam bit [7:0] steps[4] = '{8'h2f, 8'h54, 8'h8c, 8'h69};
  bit [3:0] x, y;
  interconnect [3:0] a, b, s, t; interconnect [4:0] c; interconnect [1:0][1:0] m;
  interconnect w[4];
  bits pa(a, x), pb(b, y), pm(m, x), pt(t, y);
  full f[3:0](s, c[4:1], a, b, c[3:0]); buf zero(c[0], 1'b0);
  sum all({c[4], s}); one low(m[1][0]), high(m[1][1]), last(w[3]); two pair(m[0]);
  swap sw(t, w);
  initial foreach (steps[i]) begin
    {x, y} = steps[i];
    #1 $display("%0d+%0d=%0d %b%b%b %b", x, y, all.p, high.p, low.p, pair.p, last.p);
  end
endmodule
''', ['2+15=17 0010 1', '5+4=9 0101 0', '8+12=20 1000 0', '6+9=15 0110 1']),
    # 23.3.3.2: an expression at an input port is a continuous assignment.
    'expressions': ('''
module leaf(input wire logic [3:0] p); endmodule
module src(output wire logic [3:0] p); assign p = 4'b1010; endmodule
module mid(input interconnect p); leaf l(p); endmodule
module out(output interconnect p); src s(p); endmodule
module low(input wire logic [1:0] p); endmodule
module cut(input interconnect [3:0] p); low h(p[3:2]), l(p[1:0]); endmodule
module none(input interconnect [3:0] p); endmodule
module pick(input interconnect [1:0] p);
  interconnect a, b; low l({b, p[0]}), h({p[1], a});
endmodule
module top;
  logic [3:0] x = 5, y = 3; wire [7:0] v;
  cut t(x - 4'd4); none n(x & y); pick k(x[1:0] | 2'b0);
  mid a(x & y), b(4'b1zx0), c(v[6:3]), d({v[1:0], v[3:2]}), e(x + 4'd1);
  out f(v[7:4]), g({v[1:0], v[3:2]});
  initial begin
    #1 $display("%b %b %b %b %b %b", v, a.l.p, b.l.p, c.l.p, d.l.p, e.l.p);
    $display("%b %b %b %b", t.h.p, t.l.p, k.h.p, k.l.p);
    x = 15; #1 $display("%b %b %b %b", a.l.p, e.l.p, t.h.p, t.l.p);
  end
endmodule
''', ['10101010 0001 1zx0 0101 1010 0110', '00 01 0z z1', '0011 0000 10 11']),
    # 6.6.8, 23.3.3.7.1: the type comes from the far end of several levels.
    'levels': ('''
package p; typedef struct { real level; int count; } pair_t; nettype pair_t net_t; endpackage
module source import p::*; (output net_t o, input real v); assign o = '{v, 7}; endmodule
module sink import p::*; (input net_t i); endmodule
module s1(output interconnect o, input real v); source s(o, v); endmodule
module s2(output interconnect o, input real v); s1 s(o, v); endmodule
module k1(input interconnect i); sink k(i); endmodule
module k2(input interconnect i); k1 k(i); endmodule
module r0(output wire logic [2:0] o[3], input int k);
  assign o = '{3'(k), 3'(k + 1), 3'(k + 2)};
endmodule
module r1(output interconnect o[2:0]); parameter K = 1; r0 r(o, K); endmodule
module r2(input interconnect i[3]); r3 r(i); endmodule
module r3(input wire logic [2:0] i[3]); endmodule
module r4(output wire logic [2:0] o); parameter K = 2; assign o = K; endmodule
module r5(input wire logic [2:0] i); endmodule
module top;
  real v = 1.5, u[2] = '{4.5, 5.5}; interconnect link, two[2];
  s2 a(link, v), b[2](two, u); k2 c(link), d[2](two); sink h[2](two);
  interconnect vectors[2]; r4 w1(vectors[0]), w2(vectors[1]); r5 w3[2](vectors);
  interconnect [0:2] rows[2][3]; r1 e[1:0](rows); r2 f[2:3](rows); r3 g[2](rows);
  defparam e[1].K = 4, w2.K = 6;
  initial begin
    #1 $display("%g %0d %g %g", c.k.k.i.level, c.k.k.i.count, d[1].k.k.i.level, h[0].i.level);
    v = 2.5; #1 $display("%g %0d %g", c.k.k.i.level, c.k.k.i.count, d[0].k.k.i.level);
    $display("%p %p %p %0d %0d", f[2].r.i, f[3].r.i, g[0].i, w3[0].i, w3[1].i);
  end
endmodule
''', ['1.5 7 5.5 4.5', '2.5 7 4.5', "'{4, 5, 6} '{1, 2, 3} '{4, 5, 6} 2 6"]),
    # 6.7.1: the one delay of a declaration, which each of its names has.
    'delays': ('''`timescale 1ns/100ps
module src(output wire logic [3:0] p, input bit [3:0] v); assign p = v; endmodule
module dst(input wire logic [3:0] p); endmodule
module many(output wire logic [3:0] p[2], input bit [3:0] v); assign p = '{v, ~v}; endmodule
module some(output wire logic [3:0] p, input bit on, input bit [3:0] v);
  assign p = on ? v : 'z;
endmodule
module top;
  bit [3:0] v; bit [1:0] on = 1; interconnect #2 bus; dst dm(bus);
  some s0(bus, on[0], 4'h3), s1(bus, on[1], 4'h5);
  interconnect #3 a, b; interconnect direct; interconnect #2 c[1:0];
  src sa(a, v), sb(b, ~v), sd(direct, v); many sc(c, v);
  dst da(a), db(b), dd(direct), d1(c[1]), d0(c[0]);
  initial begin
    #10 v = 5; on = 3;
    #0.5 repeat (4) begin $display("%h%h %h %h%h %b", da.p, db.p, dd.p, d1.p, d0.p, dm.p); #1; end
  end
endmodule
''', ['0f 5 0f 0011', '0f 5 0f 0011', '0f 5 5a 0xx1', '5a 5 5a 0xx1']),
    # 6.6.8, 23.3.3.7.1: a member of a net, at any depth, is a part of a net.
    'members': ('''
module leaf(input wire logic [1:0] p); endmodule
module bit1(input wire logic p); endmodule
module in(input interconnect p); leaf l(p); endmodule
module pair(input interconnect [1:0] p); leaf l(p); endmodule
module src(output wire logic [1:0] p, input bit [1:0] v); assign p = v; endmodule
module out(output interconnect p, input bit [1:0] v); src s(p, v); endmodule
module io(inout interconnect p, inout interconnect q); src s(p, 2'b10); bit1 b(q); endmodule
module top;
  typedef struct packed { logic [1:0] a; logic b; } inner;
  typedef struct { logic [1:0] a; inner n; logic c [0:1]; } outer;
  wire inner k; wire outer m [0:1]; bit [1:0] v = 1;
  out o1(k.a, v), o2(m[0].a, ~v), o3(m[1].n.a, 2'b11);
  assign k.b = v[0], m[1].c[1] = v[1], m[0].n = 3'b011;
  in i1(k.a), i2(m[0].a), i3(m[1].n.a), i4(m[0].n.a);
  pair p1({k.b, m[1].c[1]}), p2({m[0].n.b, k.a[0]});
  io x1(m[1].a, m[0].n.a[0]);
  initial begin
    #1 $display("%b %b %b %b %b %b %b", i1.l.p, i2.l.p, i3.l.p, i4.l.p, p1.l.p, p2.l.p, x1.b.p);
    v = 2; #1 $display("%b %b %b %b %b %b", i1.l.p, i2.l.p, m[1].a, k, p1.l.p, p2.l.p);
  end
endmodule
''', ['01 10 11 01 10 11 1', '10 01 10 100 01 10']),
}

# What a waveform has of the nets: a name for one that is a whole net, with its
# value, and none for one that is made of parts of others (21.7.2).
WAVES = '''
module bits(output wire logic [3:0] p); assign p = 4'b1010; endmodule
module high(input wire logic [1:0] p); endmodule
module many(output wire logic [2:0] p[2]); assign p = '{3'd5, 3'd6}; endmodule
module top;
  interconnect whole; interconnect [7:4] packed_net; interconnect each[1:0];
  interconnect [1:0] a, b; interconnect [3:0] x, y;
  bits t1({y[3:2], x[1:0]}), t2({x[3:2], y[1:0]});
  bits s1(whole), s2(packed_net), s3({a, b}); many s4(each); high r1(a), r2(b);
  initial #1 $finish;
endmodule
'''
# (A VCD file has no array of nets.)
WAVE_NAMES = {'whole [3:0]': '1010', 'packed_net [7:4]': '1010'}

SOURCE = 'module s(output wire logic [3:0] p); endmodule '
SINK = 'module d(input wire logic p); endmodule '
REPORTED = [
    # 23.3.3.7.1: nothing gives the net a type.
    ('module d(inout interconnect p); endmodule module m(inout interconnect p); d a(p), b(p); '
     'endmodule module top; interconnect l; m a(l), b(l); endmodule',
     "the interconnect net 'l' is connected to no net that has a type"),
    # 28.3.6: the width of the net and the number of the instances.
    (SINK + 'module top; interconnect l[2]; d a[1:0](l[0]); endmodule',
     'an interconnect net of width 1 is connected to an array of 2 instances'),
    ('module top; interconnect l; wire w; buf g[1:0](l, w); endmodule',
     'an interconnect net of width 1 is connected to an array of 2 instances'),
    (SINK + 'module top; interconnect [2:0] l; d a[1:0](l); endmodule',
     'an interconnect net of width 3 is connected to an array of 2 instances'),
    (SOURCE + SINK + 'module top; interconnect l; s a(l); d b(l); endmodule',
     "the interconnect net 'l', which connects nets of different types"),
    ('module u(output uwire logic p); endmodule ' + SINK +
     'module top; interconnect l; u a(l); d b(l); endmodule',
     'an interconnect net that connects a uwire net'),
    ('nettype real nt; module r(output nt p); endmodule ' + SINK +
     'module top; interconnect l; r a(l); d b(l); endmodule',
     "the interconnect net 'l', which connects nets of different types"),
    ('module two(input wire logic [1:0] p); endmodule ' + SINK +
     'module top; interconnect #2 a; interconnect b; d x(a), y(b); two z({a, b}); endmodule',
     'a delay on an interconnect net connected to a part of a net'),
    (SINK + 'module top; interconnect #2 a, b; d x(a), y(b); alias a = b; endmodule',
     'an interconnect net that connects nets with delays'),
    ('module d(input interconnect p); e x(p); endmodule module e(input wire logic p); endmodule '
     'module top; interconnect l[2]; d a(l); endmodule',
     "an array of interconnect nets connected to the port 'p'"),
    # 6.6.8: a member of a variable is a part of a variable.
    ('module d(input interconnect p); e x(p); endmodule module e(input wire logic p); endmodule '
     'module top; struct packed { logic a; } s; d x(s.a); endmodule',
     "cannot connect 's' to an interconnect port"),
    # 6.6.8: such a net has no value of its own.
    (SINK + 'module top; interconnect l; d a(l); initial $display(l); endmodule',
     "cannot reference interconnect net 'l' outside of a net port connection"),
    (SINK + 'module top; interconnect l; d a(l); assign l = 1; endmodule',
     "cannot reference interconnect net 'l' outside of a net port connection"),
    ('module d(input var logic p); endmodule module top; interconnect l; d a(l); endmodule',
     "cannot reference interconnect net 'l' outside of a net port connection"),
]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', required=True)
    parser.add_argument('--seeds', type=int, default=16)
    parser.add_argument('--first', type=int, default=0)
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('--keep', type=Path)
    args = parser.parse_args()

    def run(path, tier):
        return subprocess.run([args.kirimasim, f'--tier={tier}', path.name], cwd=path.parent,
                              capture_output=True, text=True, timeout=600)

    def errors(made):
        return '\n'.join(line for line in made.stderr.splitlines() if 'error' in line)[:600]

    def compared(task):
        name, seed = task
        stem = f'{list(TYPES).index(name)}_{seed}'
        paths = [work / f'{stem}_{form}.sv' for form in ('typeless', 'typed')]
        for path, text in zip(paths, design(name, seed)):
            path.write_text(text)
        wanted = run(paths[1], 'vm')
        if wanted.returncode != 0:
            return [f'{paths[1].name}: exit {wanted.returncode}\n{errors(wanted)}']
        problems = []
        for tier in ('vm', 'native'):
            made = run(paths[0], tier)
            if made.returncode != 0 or made.stdout != wanted.stdout:
                problems.append(f'{paths[0].name} {tier}: exit {made.returncode}\n{errors(made)}\n'
                                f'{made.stdout[:400]}\nexpected\n{wanted.stdout[:400]}')
        return problems

    def fixed(name):
        text, lines = FIXED[name]
        path = work / f'fixed_{name.replace(" ", "_")}.sv'
        path.write_text(text)
        problems = []
        for tier in ('vm', 'native'):
            made = run(path, tier)
            if made.returncode != 0 or made.stdout.splitlines() != lines:
                problems.append(f'{path.name} {tier}: exit {made.returncode}\n{errors(made)}\n'
                                f'{made.stdout[:600]}')
        return problems

    def reported(k):
        text, message = REPORTED[k]
        path = work / f'reported_{k}.sv'
        path.write_text(text)
        made = run(path, 'vm')
        if made.returncode != 2 or message not in made.stderr:
            return [f'{path.name}: exit {made.returncode}, no "{message}"\n{errors(made)}']
        if made.stderr.count(' error: ') != 1:
            return [f'{path.name}: one error is wanted\n{errors(made)}']
        return []

    def waved(tier):
        path, wave = work / f'waves_{tier}.sv', work / f'waves_{tier}.vcd'
        path.write_text(WAVES)
        made = subprocess.run([args.kirimasim, f'--tier={tier}', f'--wave={wave.name}', path.name],
                              cwd=work, capture_output=True, text=True, timeout=600)
        if made.returncode != 0:
            return [f'{path.name}: exit {made.returncode}\n{errors(made)}']
        text = wave.read_text()
        # The variables of the top level alone.
        level, found = 0, {}
        for line in text.splitlines():
            level += line.startswith('$scope') - line.startswith('$upscope')
            if line.startswith('$var') and level == 1:
                sign, name = line.split()[3], ' '.join(line.split()[4:-1])
                found[name] = [each.split()[0][1:] for each in text.splitlines()
                               if each.startswith('b') and each.split()[-1] == sign][-1]
        return [] if found == WAVE_NAMES else [f'{path.name}: the waveform has {found}']

    failures = []
    with tempfile.TemporaryDirectory() as scratch:
        work = args.keep or Path(scratch)
        work.mkdir(parents=True, exist_ok=True)
        tasks = [(compared, (name, seed)) for seed in range(args.first, args.first + args.seeds)
                 for name in TYPES]
        tasks += [(fixed, name) for name in FIXED] + [(reported, k) for k in range(len(REPORTED))]
        tasks += [(waved, tier) for tier in ('vm', 'native')]
        with ThreadPoolExecutor(args.jobs) as pool:
            for problems in pool.map(lambda task: task[0](task[1]), tasks):
                failures += problems
    for failure in failures[:12]:
        print(failure)
    print(f'{len(tasks)} designs, {len(failures)} failures')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
