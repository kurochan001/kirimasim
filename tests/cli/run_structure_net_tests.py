#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Nets of unpacked structures and unions (IEEE 1800-2023 6.7.1; SIR_SPEC.md
3.1).

A design has nets of one kind whose type is an unpacked structure, made from
a fixed seed: single nets and arrays of them. Continuous assignments to the
whole net, to a member and to an element of a member, primitives, and ports
of every direction drive them, with 0, 1, x and z. After each step the
variables behind the drivers change and the design prints every member of
every net. The values are worked out here, bit by bit, with the tables of
28.7 and 6.6.

axes: kind of net x data type x form of driver x port x reading"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import itertools
import random
import subprocess
import sys
import tempfile
from pathlib import Path

# A type: its declaration and its members as (path, width).
TYPES = {
    'plain': ('typedef struct { logic [3:0] a; logic b; } T;', [('.a', 4), ('.b', 1)]),
    'nested': ('typedef struct { struct { logic [2:0] p; integer q; } s; logic [0:4] v; } T;',
               [('.s.p', 3), ('.s.q', 32), ('.v', 5)]),
    'arrays': ('typedef struct { logic [1:0] v[2:0]; logic b[0:1]; } T;',
               [('.v[2]', 2), ('.v[1]', 2), ('.v[0]', 2), ('.b[0]', 1), ('.b[1]', 1)]),
    'packed': ('typedef struct { struct packed { logic [1:0] h; logic l; } p; logic [65:0] w; } T;',
               [('.p', 3), ('.w', 66)]),
    'union': ('typedef struct { union { logic [4:0] x; logic [4:0] y; } u; logic b; } T;',
              [('.u.x', 5), ('.b', 1)]),
}
KINDS = ('wire', 'tri', 'wand', 'triand', 'wor', 'trior', 'tri0', 'tri1', 'uwire')


def bit(kind, values):
    """The value of one bit of a net from the bits that drive it."""
    values = [v for v in values if v != 'z']
    if not values:
        return {'tri0': '0', 'tri1': '1'}.get(kind, 'z')
    if kind in ('wand', 'triand'):
        return '0' if '0' in values else 'x' if 'x' in values else '1'
    if kind in ('wor', 'trior'):
        return '1' if '1' in values else 'x' if 'x' in values else '0'
    return values[0] if len(set(values)) == 1 else 'x'


class Design:
    def __init__(self, kind, name, seed):
        self.kind, self.name = kind, name
        self.random = random.Random(f'{kind}/{name}/{seed}')
        self.declaration, self.parts = TYPES[name]
        self.expected = []

    def bits(self, width):
        rng = self.random
        if rng.random() < 0.25:
            return 'z' * width
        return ''.join(rng.choice('01xz' if rng.random() < 0.5 else '01') for _ in range(width))

    def value(self):
        return {path: self.bits(width) for path, width in self.parts}

    def source(self, steps):
        rng = self.random
        nets, nodes = [], []
        for k in range(rng.randrange(2, 5)):
            shape = rng.choice([None, None, '[0:1]', '[2:1]', '[2]'])
            nets.append((f'n{k}', shape))
            low = {'[2:1]': [2, 1]}.get(shape, [0, 1])
            nodes += [f'n{k}[{i}]' for i in low] if shape else [f'n{k}']
        single = self.kind == 'uwire'
        drivers = {}   # (node, path): the list of functions that give the bits driving it.
        taken = set()
        whole, scalars, body, declared = [], [], [], {}
        counter = itertools.count()
        now = {}

        def add(node, path, read):
            drivers.setdefault((node, path), []).append(read)

        def drive(node, how):
            if how == 'inout net' and single and '[' in node:
                return  # A uwire is not joined to a part of another (23.3.3.6).
            free = [p for p in self.parts if (node, p[0]) not in taken]
            entire = len(free) == len(self.parts) or not single
            if how != 'member' and not entire or not (free or not single):
                return
            v = f'v{next(counter)}'
            u = f'u{next(counter)}'
            if how == 'member':
                path, width = rng.choice(free if single else self.parts)
                taken.add((node, path))
                scalars.append((v, width))
                form = rng.choice(('assign', 'gate', 'port', 'part')) if width == 1 else \
                    rng.choice(('assign', 'port', 'part'))
                if form == 'gate':
                    scalars.append((f'{v}e', 1))
                    body.append(f'bufif1 {u}({node}{path}, {v}, {v}e);')

                    def gated(v=v):
                        data, enable = now[v], now[f'{v}e']
                        if enable == '0':
                            return 'z'
                        if enable == '1':
                            return 'x' if data == 'z' else data
                        return {'0': 'L', '1': 'H'}.get(data, 'x')
                    add(node, path, gated)
                    return
                if form == 'port':
                    body.append(f'part #({width}) {u}(.o({node}{path}), .i({v}));')
                elif form == 'part' and width > 1 and '[' not in path and width != 32 \
                        and self.name != 'packed' and path != '.v':
                    body.append(f'assign {node}{path}[{width - 1}:1] = {v}[{width - 1}:1];')
                    add(node, path, lambda v=v: now[v][:-1] + 'z')
                    return
                else:
                    body.append(f'assign {node}{path} = {v};')
                add(node, path, lambda v=v: now[v])
                return
            taken.update((node, p) for p, _ in self.parts)
            whole.append(v)
            if how == 'assign':
                body.append(f'assign {rng.choice(["", "#2 "])}{node} = {v};')
            elif how == 'declaration' and '[' not in node and node not in declared:
                declared[node] = v
            elif how == 'output variable':
                body.append(f'output_variable {u}(.o({node}), .i({v}));')
            elif how == 'output net':
                body.append(f'output_net {u}(.o({node}), .i({v}));')
            elif how == 'inout net':
                body.append(f'inout_net {u}({node}, {v});')
            else:
                body.append(f'assign {node} = {v};')
            for path, _ in self.parts:
                add(node, path, lambda v=v, path=path: now[v][path])

        hows = ('assign', 'declaration', 'output variable', 'output net', 'inout net', 'member',
                'member', 'member')
        for _ in range(rng.randrange(3, 9)):
            drive(rng.choice(nodes), rng.choice(hows))
        reads = []
        for k, node in enumerate(nodes):
            how = rng.choice(('direct', 'comb', 'assign', 'port', 'argument'))
            if how == 'comb':
                body.append(f'T r{k}; always_comb r{k} = {node};')
            elif how == 'assign':
                body.append(f'T r{k}; assign r{k} = {node};')
            elif how == 'port':
                body.append(f'reader r{k}({node});')
            reads.append({'direct': node, 'argument': f'copy({node})', 'port': f'r{k}.x'}.get(
                how, f'r{k}'))
        lines = [f'T {v};' for v in whole] + [f'logic [{w - 1}:0] {v};' for v, w in scalars]
        for name, shape in nets:
            value = f' = {declared[name]}' if name in declared else ''
            lines.append(f'{self.kind} T {name}{" " + shape if shape else ""}{value};')
        lines += body
        lines.append('function automatic T copy(input T x); return x; endfunction')
        formats = ' '.join('%b' for _ in self.parts)
        shows = []
        for k, read in enumerate(reads):
            shows.append(f'begin automatic T got = {read}; $display("{k} {formats}", '
                         + ', '.join('got' + path for path, _ in self.parts) + '); end')
        for v in whole:
            now[v] = {path: 'x' * width for path, width in self.parts}
        for v, width in scalars:
            now[v] = 'x' * width
        script = []
        for step in range(steps):
            changes = []
            for v in whole:
                for path, width in self.parts:
                    if step == 0 or rng.random() < 0.3:
                        now[v][path] = self.bits(width)
                        changes.append(f"{v}{path} = {width}'b{now[v][path]};")
            for v, width in scalars:
                if step == 0 or rng.random() < 0.4:
                    now[v] = self.bits(width)
                    changes.append(f"{v} = {width}'b{now[v]};")
            script.append('    ' + ' '.join(changes) + ' #10;\n    ' + '\n    '.join(shows))
            for k, node in enumerate(nodes):
                row = []
                for path, width in self.parts:
                    columns = [read() for read in drivers.get((node, path), [])]
                    row.append(''.join(self.resolve([c[i] for c in columns])
                                       for i in range(width)))
                self.expected.append(f'{k} ' + ' '.join(row))
        lines.append('initial begin\n' + '\n'.join(script) + '\n  end')
        kind = self.kind
        return f'''package types; {self.declaration} endpackage
module output_variable import types::*; (output T o, input T i); always_comb o = i; endmodule
module output_net import types::*; (output {kind} T o, input T i); assign o = i; endmodule
module inner import types::*; (inout {kind} T y, input T i); assign y = i; endmodule
module inout_net import types::*; (inout {kind} T x, input T i); inner deep(x, i); endmodule
module part #(int W = 1) (output {kind} [W - 1:0] o, input [W - 1:0] i); assign o = i; endmodule
module reader import types::*; (input {kind} T x); endmodule
module top; import types::*;
  ''' + '\n  '.join(lines) + '\nendmodule\n'

    def resolve(self, values):
        """L and H: a gate that gives 0 or z, 1 or z (28.12.2)."""
        weak = [v for v in values if v in 'LH']
        strong = [v for v in values if v not in 'LH']
        if not weak:
            return bit(self.kind, strong)
        choices = {bit(self.kind, strong + list(some))
                   for some in itertools.product(*[('z', {'L': '0', 'H': '1'}[v]) for v in weak])}
        return choices.pop() if len(choices) == 1 else 'x'


# Designs whose text is fixed: (source, lines of output).
FIXED = {
    # 21.2.1.4, 21.2.1.7: whole nets in %p, parts in %v; 6.6.4 and 6.6.6.
    'display': ('''
module top;
  typedef struct { logic [1:0] a; logic b; } T;
  wire T n = '{2'b1z, 1'b0}; tri1 T u; supply0 T g; wire T m[1:0];
  assign (weak1, pull0) m[1].b = 1'b0; assign m[0] = n;
  initial #1 $display("%p %p %p %p %v %v", n, u, g, m, m[1].b, u.b);
endmodule
''', ["'{a:Z, b:0} '{a:3, b:1} '{a:0, b:0} '{'{a:z, b:0}, '{a:Z, b:0}} Pu0 Pu1"]),
    # 23.3.3, 7.2.1: a member of a packed structure net, also of an element of
    # an array of them, at an inout port (#360).
    'packed_member': ('''
module pad(inout wire p, input wire en, input wire d); assign p = en ? d : 1'bz; endmodule
module pads(inout wire [1:0] p, input wire en); assign p = en ? 2'b01 : 2'bzz; endmodule
module top;
  typedef struct packed { logic a; logic [1:0] b; logic c; } S;
  wire S s; wire S t[2]; logic en = 1;
  pad u(s.a, en, 1'b1); pads v(s.b, en); pad w(t[1].c, en, 1'b0); pads x(t[0].b, en);
  assign s.c = 1'b0; assign t[1].b = 2'b1z;
  initial begin #1 $display("%b %b %b", s, t[0], t[1]); en = 0; #1 $display("%b %b %b", s, t[0], t[1]); end
endmodule
''', ['1010 z01z z1z0', 'zzz0 zzzz z1zz']),
    # 6.5, 10.3.1: the assignment in the declaration of an array of nets.
    'initializers': ('''
module top;
  logic v = 1; wire a[2] = '{1'b0, v}; wire [1:0] b[1:0] = '{2'd2, {v, v}}; wand c[2] = a;
  assign c[1] = 1'b0;
  initial begin #1 $display("%p %p %p", a, b, c); v = 0; #1 $display("%p %p %p", a, b, c); end
endmodule
''', ["'{0, 1} '{2, 3} '{0, 0}", "'{0, 0} '{2, 0} '{0, 0}"]),
    # 9.4.2, 10.6.2: events on members, force and release of members.
    'events': ('''
module top;
  typedef struct { logic [1:0] a; logic b; } T;
  T v = '{2'd1, 1'b0}; wire T n = v; int whole, one;
  always @(n.a) whole++;
  always @(posedge n.b) one++;
  initial begin
    #1 v.b = 1; #1 $display("%0d %0d", whole, one);
    v.a = 3; #1 $display("%0d %0d", whole, one);
    force n.a = 0; #1 v.a = 2; #1 $display("%0d %0d %b", whole, one, n.a);
    release n.a; #1 $display("%0d %0d %b", whole, one, n.a);
  end
endmodule
''', ['1 1', '2 1', '3 1 00', '4 1 10']),
    # 23.3.3.2, 23.3.3.7: members of a structure net at ports, and an
    # interface that holds one.
    'ports': ('''
typedef struct { logic [3:0] a; logic b; } T;
interface bus; wire T n; endinterface
module pull(inout [3:0] a, inout b); assign a[3:2] = 2'b10; assign b = 1'bz; endmodule
module side(bus i); assign i.n.a[0] = 1'b1; assign i.n.b = 1'b0; endmodule
module top;
  bus one(); side s(one); pull p(one.n.a, one.n.b); wire T n; assign n = one.n;
  initial #1 $display("%b %b %b", n.a, n.b, one.n.a);
endmodule
''', ['10z1 0 10z1']),
}


def run(kirimasim, work, name, source, tier):
    path = work / f'{name}.sv'
    path.write_text(source)
    return subprocess.run([kirimasim, f'--tier={tier}', str(path)], cwd=work,
                          capture_output=True, text=True, timeout=300)


WAVE = '''
module top;
  typedef struct { logic [1:0] a; logic b; } T;
  typedef struct { real v; int n; } R;
  typedef union { logic [3:0] n; logic [1:0] m; } U;
  nettype R net_t; nettype real plain;
  tri0 T t; wire U u; net_t r; plain p;
  assign t.a = 2; assign u.n = 9; assign r = '{1.5, 7}; assign p = 0.25;
  initial begin $dumpfile("nets.vcd"); $dumpvars; #1; end
endmodule
'''
# The variables with their kinds and values (WAVEFORM.md 3).
WAVE_ROWS = {'u': ('wire', '4', 'b1001 '), 'p': ('real', '64', 'r0.25 '), 'a': ('tri0', '2', 'b10 '),
             'b': ('tri0', '1', '0'), 'v': ('real', '64', 'r1.5 '), 'n': ('wire', '32', 'b111 ')}


def waveform(kirimasim, work):
    made = run(kirimasim, work, 'wave', WAVE, 'vm')
    if made.returncode:
        return [f'wave: {made.stderr[:600]}']
    lines = (work / 'nets.vcd').read_text().splitlines()
    variables = {words[4]: words for words in map(str.split, lines) if words[:1] == ['$var']}
    problems = []
    for name, (kind, width, value) in WAVE_ROWS.items():
        _, found, size, code = variables.get(name, ['', '', '', ''])[:4]
        if (found, size) != (kind, width) or value + code not in lines:
            problems.append(f'wave: {name} is {found} {size}, expected {kind} {width} {value}')
    return problems


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', required=True)
    parser.add_argument('--seeds', type=int, default=2)
    parser.add_argument('--first', type=int, default=0)
    parser.add_argument('--steps', type=int, default=5)
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('--keep', type=Path)
    parser.add_argument('--kind')
    args = parser.parse_args()
    failures = []

    def check(name, source, expected):
        problems = []
        for tier in ('vm', 'native'):
            made = run(args.kirimasim, work, f'{name}_{tier}', source, tier)
            if made.returncode or made.stdout.splitlines() != expected:
                got = made.stdout.splitlines()
                line = next((k for k, pair in enumerate(itertools.zip_longest(got, expected))
                             if pair[0] != pair[1]), 0)
                problems.append(f'{name} ({tier}): exit {made.returncode}, line {line + 1}: '
                                f'{got[line:line + 1]}, expected {expected[line:line + 1]}\n'
                                f'{made.stderr[:600]}')
        return problems

    def one(task):
        kind, name, seed = task
        design = Design(kind, name, seed)
        return check(f'{kind}_{name}_{seed}', design.source(args.steps), design.expected)

    with tempfile.TemporaryDirectory() as scratch:
        work = args.keep or Path(scratch)
        work.mkdir(parents=True, exist_ok=True)
        kinds = [args.kind] if args.kind else KINDS
        tasks = [(k, t, s) for s in range(args.first, args.first + args.seeds)
                 for k in kinds for t in TYPES]
        with ThreadPoolExecutor(args.jobs) as pool:
            for problems in pool.map(one, tasks):
                failures += problems
            fixed = [] if args.kind else list(FIXED.items())
            for problems in pool.map(lambda f: check(f[0], *f[1]), fixed):
                failures += problems
        failures += waveform(args.kirimasim, work)
    for failure in failures[:20]:
        print(failure)
    count = len(tasks) + (0 if args.kind else len(FIXED))
    print(f'{count} designs, {len(failures)} failures')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
