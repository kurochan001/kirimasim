#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Nets of user-defined nettypes (IEEE 1800-2023 6.6.7, 6.7.3, 23.3.3, 28.8;
SIR_SPEC.md 3.6).

A design has nets of one nettype, made from a fixed seed: single nets and
arrays of them, which ports, aliases and switches join, and drivers of every
kind on them. After each step the variables that drive them, the controls of
the switches and the forces change, and the design prints every net. The
values are worked out here: the nets that are joined are one net, and its
value is what the resolution function gives for the values of its drivers.

axes: data type x resolution function x number and kind of drivers x how nets
are joined x delay x force x place x way of reading"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import itertools
import random
import subprocess
import sys
import tempfile
from pathlib import Path

# A data type: its declaration, its parts as (path, kind, default), and the
# statements of a function that adds the parts of the drivers.
TYPES = {
    'int': ('typedef int T;', [('', 32, 0)]),
    'word': ('typedef logic [6:0] T;', [('', 7, None)]),
    'byte': ('typedef byte unsigned T;', [('', 8, 0)]),
    'wide': ('typedef logic [70:0] T;', [('', 71, None)]),
    'real': ('typedef real T;', [('', 'real', 0.0)]),
    'shortreal': ('typedef shortreal T;', [('', 'real', 0.0)]),
    'packed': ('typedef struct packed { logic [2:0] h; bit [3:0] l; } T;', [('', 7, None)]),
    'record': ('typedef struct { int n = 7; logic [4:0] b[1:0]; real r = 1.5; } T;',
               [('.n', 32, 7), ('.b[1]', 5, None), ('.b[0]', 5, None), ('.r', 'real', 1.5)]),
    'nested': ('typedef struct { struct { shortint unsigned s; real r; } i; bit c; } T;',
               [('.i.s', 16, 0), ('.i.r', 'real', 0.0), ('.c', 1, 0)]),
    'array': ('typedef logic [3:0] T[0:2];',
              [('[0]', 4, None), ('[1]', 4, None), ('[2]', 4, None)]),
    'union': ('typedef union { int i; byte b[4]; } T;', [('.i', 32, 0)]),
}
FUNCTIONS = ('sum', 'largest', 'method', None)
PLACES = ('module', 'generate', 'interface', 'instances')


def text(value):
    if value is None:
        return 'x'
    return f'{value:.2f}' if isinstance(value, float) else str(value)


class Design:
    def __init__(self, kind, function, place, seed):
        self.kind, self.function, self.place = kind, function, place
        self.random = random.Random(f'{kind}/{function}/{place}/{seed}')
        self.declaration, self.parts = TYPES[kind]
        self.expected = []

    # --- Values -----------------------------------------------------------
    def value(self):
        rng = self.random
        made = []
        for _, kind, _ in self.parts:
            if kind == 'real':
                made.append(rng.randrange(-40, 41) / 4)
            else:
                made.append(rng.choice([0, 1, rng.randrange(1 << kind)]))
        if self.kind == 'int' or self.kind == 'union':
            made = [v if v < 1 << 31 else v - (1 << 32) for v in made]
        if self.kind == 'record':
            made[0] = made[0] if made[0] < 1 << 31 else made[0] - (1 << 32)
        return made

    def signed(self, index):
        return self.parts[index][1] == 32

    def default(self):
        return [d for _, _, d in self.parts]

    def resolve(self, values):
        if self.function is None:
            return values[0] if values else self.default()
        result = []
        for k, (_, kind, _) in enumerate(self.parts):
            column = [v[k] for v in values]
            if None in column:  # Before the first values, every driver has x.
                total = None
            elif self.function == 'largest':
                total = max(column, default=0.0 if kind == 'real' else 0)
            else:
                total = sum(column)
                if kind == 'real':
                    total = float(total)
                else:
                    total %= 1 << kind
                    if self.signed(k) and total >= 1 << 31:
                        total -= 1 << 32
            result.append(total)
        return result

    # --- Source -----------------------------------------------------------
    def literal(self, value):
        def one(v, kind):
            if kind == 'real':
                return f'{v}'
            return f"-32'sd{-v}" if v < 0 else f"{kind}'d{v}"
        items = [one(v, kind) for v, (_, kind, _) in zip(value, self.parts)]
        if self.kind == 'record':
            return f"'{{{items[0]}, '{{{items[1]}, {items[2]}}}, {items[3]}}}"
        if self.kind == 'nested':
            return f"'{{'{{{items[0]}, {items[1]}}}, {items[2]}}}"
        if self.kind == 'array':
            return "'{" + ', '.join(items) + '}'
        return items[0]

    def assign(self, target, value):
        if self.kind == 'union':
            return f'{target}.i = {self.literal(value)};'
        return f'{target} = {self.literal(value)};'

    def package(self):
        lines = [f'package types;\n  {self.declaration}']
        if self.function:
            body = ['  function automatic T add(input T d[]);' if self.function != 'method' else
                    '  class Adder #(type E = int); static function E add(input E d[]);',
                    '    ' + ('T' if self.function != 'method' else 'E') + ' made;']
            for path, kind, _ in self.parts:
                body.append(f'    made{path} = 0;')
            body.append('    foreach (d[k]) begin')
            for path, kind, _ in self.parts:
                if self.function == 'largest':
                    body.append(f'      if (k == 0 || d[k]{path} > made{path}) '
                                f'made{path} = d[k]{path};')
                else:
                    body.append(f'      made{path} += d[k]{path};')
            body.append('    end\n    return made;\n  endfunction')
            if self.function == 'method':
                body.append('  endclass')
            lines += body
        resolver = {None: '', 'method': ' with Adder#(T)::add'}.get(self.function, ' with add')
        lines.append(f'  nettype T first_t{resolver};\n  nettype first_t net_t;\nendpackage')
        return '\n'.join(lines)

    def source(self, steps):
        rng = self.random
        resolved = self.function is not None
        # The nets: (name, range or nothing), an element of an array a node.
        nets, nodes = [], []
        for k in range(rng.randrange(3, 6)):
            shape = rng.choice([None, None, '[0:2]', '[2:0]', '[-1:0]'])
            name = f'n{k}'
            delay = rng.choice(['', '', '', '#2 ', '#(3) '])
            if shape and self.kind == 'array':
                shape = None
            nets.append((name, shape, delay))
            if shape:
                left, right = (int(x) for x in shape[1:-1].split(':'))
                step = 1 if left <= right else -1
                nodes += [f'{name}[{i}]' for i in range(left, right + step, step)]
            else:
                nodes.append(name)
        parent = {n: n for n in nodes}
        grouped = {n: n for n in nodes}

        def of(tree, n):
            while tree[n] != n:
                n = tree[n]
            return n

        def join(tree, a, b):
            tree[of(tree, a)] = of(tree, b)

        drivers = []      # (node, variable or constant value)
        declared, body, variables, controls = {}, [], [], []
        joined = set()
        counter = itertools.count()

        def variable():
            name = f'v{next(counter)}'
            variables.append(name)
            return name

        def free(node):
            """Whether a node may have one more driver."""
            return resolved or not any(of(grouped, d[0]) == of(grouped, node) for d in drivers)

        def drive(node, how):
            if not free(node):
                return
            v = variable()
            delay = rng.choice(['', '', '#1 ', '#4 '])
            name = f'u{next(counter)}'
            if how == 'assign':
                body.append(f'assign {delay}{node} = {v};')
            elif how == 'declaration' and '[' not in node and node not in declared:
                declared[node] = v
            elif how == 'output variable':
                body.append(f'output_variable {name}(.o({node}), .i({v}));')
            elif how == 'output net':
                body.append(f'output_net {name}(.o({node}), .i({v}));')
            elif how == 'inout net':
                body.append(f'inout_net {name}({node}, {v});')
            elif how == 'outside':
                body.append(f'nothing {name}({node}); assign {name}.x = {v};')
            else:
                body.append(f'assign {node} = {v};')
            drivers.append((node, v))

        def connect(a, b, how):
            if of(grouped, a) == of(grouped, b):
                return
            if not resolved:
                both = {of(grouped, a), of(grouped, b)}
                if len({of(grouped, d[0]) for d in drivers} & both) == 2:
                    return
            if how == 'alias':
                body.append(f'alias {a} = {b};')
            elif how == 'tran':
                body.append(f'tran ({a}, {b});')
            elif how == 'tran inside':
                body.append(f'joins j{next(counter)}({a}, {b});')
            else:
                control = f'c{next(counter)}'
                delay = rng.choice(['', '#1 ', '#(2, 5) '])
                body.append(f'{how} {delay}({a}, {b}, {control});')
                controls.append((control, how, a, b))
                join(grouped, a, b)
                joined.update((a, b))
                return
            join(parent, a, b)
            join(grouped, a, b)
            joined.update((a, b))

        # slang takes an inout port and a terminal of a switch as drivers, so a
        # net without a function has no other there.
        hows = ('assign', 'assign', 'declaration', 'output variable', 'output net') + (
            ('inout net', 'outside') if resolved else ())
        ties = ('alias', 'tran', 'tran inside', 'tranif0', 'tranif1') if resolved else ('alias',)
        for _ in range(rng.randrange(4, 10)):
            if rng.random() < 0.6:
                drive(rng.choice(nodes), rng.choice(hows))
            elif len(nodes) > 1:
                a, b = rng.sample(nodes, 2)
                connect(a, b, rng.choice(ties))
        # A whole array of nets at a port.
        arrays = [n for n in nets if n[1]]
        if arrays and resolved and rng.random() < 0.7:
            name, shape, _ = rng.choice(arrays)
            members = [n for n in nodes if n.startswith(name + '[')]
            count = len(members)
            values = [variable() for _ in members]
            body.append(f'inout_array #({count}) w({name}, \'{{{", ".join(values)}}});')
            drivers += list(zip(members, values))
            joined.update(members)
        forced = [n for n in nodes if n not in joined and '[' not in n and self.kind != 'union']

        reads = []
        for k, node in enumerate(nodes):
            how = rng.choice(('direct', 'comb', 'assign', 'argument', 'port'))
            if how == 'comb':
                body.append(f'T r{k}; always_comb r{k} = {node};')
                reads.append(f'r{k}')
            elif how == 'assign':
                body.append(f'T r{k}; assign r{k} = {node};')
                reads.append(f'r{k}')
            elif how == 'port':
                body.append(f'reader r{k}({node});')
                reads.append(f'r{k}.x')
            elif how == 'argument':
                reads.append(f'copy({node})')
            else:
                reads.append(node)
        lines = []
        for name, shape, delay in nets:
            value = f' = {declared[name]}' if name in declared else ''
            lines.append(f'net_t {delay}{name}{" " + shape if shape else ""}{value};')
        lines = [f'T {v};' for v in variables] + [f'logic {c[0]} = 0;' for c in controls] + lines
        lines += body
        lines.append('function automatic T copy(input T x); return x; endfunction')
        shows = []
        formats = ' '.join('%0.2f' if kind == 'real' else '%0d' for _, kind, _ in self.parts)
        for k, read in enumerate(reads):
            shows.append(f'begin automatic T got = {read}; $display("{k} {formats}", '
                         + ', '.join('got' + path for path, _, _ in self.parts) + '); end')

        now = {v: self.default() for v in variables}
        switches = {c[0]: 0 for c in controls}
        held = {}
        steps_text = []
        for step in range(steps):
            changes = []
            for v in variables:
                if step == 1 or step > 1 and rng.random() < 0.3:
                    now[v] = self.value()
                    changes.append(self.assign(v, now[v]))
            for c in controls:
                if rng.random() < 0.5:
                    switches[c[0]] = rng.choice([0, 1, 1, 'x', 'z'])
                    changes.append(f"{c[0]} = 1'b{switches[c[0]]};")
            for node in forced:
                if rng.random() < 0.15:
                    held[node] = self.value()
                    changes.append(f'force {node} = {self.literal(held[node])};')
                elif node in held and rng.random() < 0.5:
                    del held[node]
                    changes.append(f'release {node};')
            steps_text.append('    ' + ' '.join(changes) + ' #20;\n    ' + '\n    '.join(shows))
            tree = dict(parent)
            for control, how, a, b in controls:
                if switches[control] == int(how[-1]):
                    join(tree, a, b)
            for k, node in enumerate(nodes):
                root = of(tree, node)
                value = held.get(node) or self.resolve(
                    [now[v] for n, v in drivers if of(tree, n) == root])
                self.expected.append(f'{k} ' + ' '.join(text(v) for v in value))
        lines.append('initial begin\n' + '\n'.join(steps_text) + '\n  end')
        inside = '\n  '.join(lines)
        children = '''
module output_variable import types::*; (output T o, input T i); assign o = i; endmodule
module output_net import types::*; (output net_t o, input T i); assign o = i; endmodule
module reader import types::*; (input net_t x); endmodule
'''
        if resolved:
            children += '''module inner import types::*; (inout first_t y, input T i);
  assign y = i;
endmodule
module inout_net import types::*; (inout net_t x, input T i); inner deep(x, i); endmodule
module nothing import types::*; (inout net_t x); endmodule
module joins import types::*; (inout net_t x, y); tran (x, y); endmodule
module inout_array import types::*; #(int N = 1) (inout net_t x[N], input T i[N]);
  for (genvar k = 0; k < N; k++) assign x[N - 1 - k] = i[N - 1 - k];
endmodule
'''
        header = {'module': 'module top; import types::*;\n  {}\nendmodule',
                  'instances': 'module dut; import types::*;\n  {}\nendmodule\n'
                               'module top; dut one[0:0](); endmodule',
                  'interface': 'module top; import types::*;\n  {}\nendmodule',
                  'generate': 'module top; import types::*;\n  if (1) begin : g\n  {}\n  end\n'
                              'endmodule'}[self.place]
        return self.package() + children + header.replace('{}', inside) + '\n'


# Designs whose times and orders are fixed: (source, lines of output).
FIXED = {
    # 6.6.7, 9.4.2.3: the members change at once, so a condition on another
    # member has its new value.
    'condition on another member': ('''
typedef struct { real volts; bit driven; } level_t;
nettype level_t net_t;
module top;
  net_t #3 bus; level_t v; int count;
  assign bus = v;
  always @(bus.volts iff bus.driven) count++;
  initial begin
    #10 v = '{1.5, 1}; #10 $display("%0d", count);
    v = '{2.5, 0}; #10 $display("%0d", count);
    v = '{3.5, 1}; #10 $display("%0d", count);
  end
endmodule
''', ['1', '1', '2']),
    # 6.6.7, 10.3.3, 28.16: a net changes whole after its delay, and a change
    # that is replaced before it is due is not seen.
    'delays': ('''
package p; typedef struct { int a; real r; } T;
  function automatic T add(input T d[]);
    add = '{0, 0.0}; foreach (d[i]) begin add.a += d[i].a; add.r += d[i].r; end
  endfunction
  nettype T net_t with add; endpackage
module top; import p::*;
  T v = '{1, 0.5}; net_t #5 n; net_t #3 m = v; net_t k; assign #2 k = v; assign n = v;
  int seen;
  always @(n.a) begin seen++; $display("%0t n %0d %0.1f", $time, n.a, n.r); end
  always @(m.r) $display("%0t m %0d %0.1f", $time, m.a, m.r);
  always @(k.r) $display("%0t k %0d %0.1f", $time, k.a, k.r);
  initial begin
    #10 v = '{2, 1.5};
    #1 v = '{3, 1.5};
    #20 v = '{4, 2.5};
    #1 v = '{3, 1.5};
    #20 $display("%0d", seen);
  end
endmodule
''', ['2 k 1 0.5', '3 m 1 0.5', '5 n 1 0.5', '13 k 3 1.5', '14 m 3 1.5', '16 n 3 1.5', '2']),
    # 6.6.7: only a change of a driver calls the resolution function, not
    # what the function reads itself.
    'calls': ('''
module top;
  int bias = 100;
  function automatic int add(input int d[]);
    add = bias; foreach (d[i]) add += d[i];
  endfunction
  nettype int net_t with add;
  int v = 1; net_t n, alone; assign n = v; assign n = 10;
  initial begin
    #1 $display("%0d %0d", n, alone); bias = 200;
    #1 $display("%0d %0d", n, alone); v = 2;
    #1 $display("%0d %0d", n, alone);
  end
endmodule
''', ['111 100', '111 100', '212 100']),
    # 6.6.7: the function is called for one driver, and for none. One process
    # drives a net that an alias joins and one that stands alone.
    'one driver': ('''
module top;
  function automatic int more(input int d[]);
    more = 100; foreach (d[i]) more += d[i];
  endfunction
  nettype int net_t with more; nettype int plain_t;
  net_t one, none; plain_t list[2], other; int v[2] = '{3, 4};
  assign one = v[0]; assign list = v; alias list[0] = other;
  initial begin
    #1 $display("%0d %0d %0d %0d %0d", one, none, list[0], list[1], other);
    v = '{7, 8};
    #1 $display("%0d %0d %0d %0d %0d", one, none, list[0], list[1], other);
  end
endmodule
''', ['103 100 3 4 3', '107 100 7 8 7']),
    # 6.7.3: the initial value is there before any procedure runs.
    'initial value': ('''
module top;
  typedef struct { int a = 4; logic [3:0] b = 4'b10zx; logic c; } T;
  nettype T net_t; net_t n, m[2];
  nettype logic [1:0] two_t; two_t t;
  initial begin
    $display("%0d %b %b", n.a, n.b, n.c);
    $display("%0d %b %b %b", m[1].a, m[0].b, m[1].c, t);
    #1 $display("%0d %b %b %b", m[1].a, m[0].b, m[1].c, t);
  end
endmodule
''', ['4 10zx x', '4 10zx x xx', '4 10zx x xx']),
    # 10.6.2: a released net takes the value of its drivers at once.
    'force': ('''
package p;
  function automatic real add(input real d[]);
    add = 0; foreach (d[i]) add += d[i];
  endfunction
  nettype real net_t with add;
endpackage
module top; import p::*;
  real v = 1.0, w = 0.5; net_t n; assign n = v; assign n = w; sub s(n);
  initial begin
    #1 force n = v * 10.0; #1 $display("%0.2f %0.2f", n, s.x);
    v = 2.0; #1 $display("%0.2f %0.2f", n, s.x);
    release n; $display("%0.2f %0.2f", n, s.x);
    #1 force s.x = 7.0; #1 $display("%0.2f %0.2f", n, s.x);
    release s.x; $display("%0.2f %0.2f", n, s.x);
  end
endmodule
module sub import p::*; (input net_t x); endmodule
''', ['10.00 10.00', '20.00 20.00', '2.50 2.50', '7.00 7.00', '2.50 2.50']),
}

# (design, exit code, what is reported).
REPORTED = [
    ('nettype int nt; nt n; assign n = 1; assign n = 2;', 'multiple drivers'),
    ('nettype int nt; nt n, m; assign n = 1; assign m = 2; tran (n, m);', 'multiple drivers'),
    ('nettype int nt; nt n, m; assign n = 1; assign m = 2; alias n = m;', ''),
    ('int calls; function automatic int f(input int d[]); calls++; return 0; endfunction '
     'nettype int nt with f; nt n; assign n = 1;', "writes 'calls'"),
    ('nettype int nt; nt n; struct {nt a;} s;', ''),
    ('function automatic int f(input int d[]); return d.size(); endfunction '
     'nettype int nt with f; nt n, m; logic c; assign n = 1; tranif1 (n, m, c); '
     'initial force n = 3;', 'force of a net of a nettype that a switch'),
]


def run(kirimasim, work, name, source, tier):
    path = work / f'{name}.sv'
    path.write_text(source)
    return subprocess.run([kirimasim, f'--tier={tier}', str(path)], cwd=work,
                          capture_output=True, text=True, timeout=300)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', required=True)
    parser.add_argument('--seeds', type=int, default=2)
    parser.add_argument('--first', type=int, default=0)
    parser.add_argument('--steps', type=int, default=6)
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('--keep', type=Path)
    parser.add_argument('--type')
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
        kind, function, seed = task
        place = PLACES[(seed + list(TYPES).index(kind)) % len(PLACES)]
        design = Design(kind, function, place, seed)
        return check(f'{kind}_{function}_{seed}', design.source(args.steps), design.expected)

    with tempfile.TemporaryDirectory() as scratch:
        work = args.keep or Path(scratch)
        work.mkdir(parents=True, exist_ok=True)
        kinds = [args.type] if args.type else list(TYPES)
        tasks = [(k, f, s) for s in range(args.first, args.first + args.seeds)
                 for k in kinds for f in FUNCTIONS]
        with ThreadPoolExecutor(args.jobs) as pool:
            for problems in pool.map(one, tasks):
                failures += problems
            fixed = [] if args.type else list(FIXED.items())
            for problems in pool.map(lambda f: check(f[0].replace(' ', '_'), *f[1]), fixed):
                failures += problems
        for k, (body, message) in enumerate([] if args.type else REPORTED):
            made = run(args.kirimasim, work, f'reported_{k}', f'module top; {body} endmodule\n',
                       'vm')
            if made.returncode != 2 or message not in made.stderr:
                failures.append(f'reported {k}: exit {made.returncode}\n{made.stderr[:400]}')
    for failure in failures[:20]:
        print(failure)
    count = len(tasks) + (0 if args.type else len(FIXED) + len(REPORTED))
    print(f'{count} designs, {len(failures)} failures')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
