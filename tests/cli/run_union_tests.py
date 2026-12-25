#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Unions that are neither packed nor tagged (IEEE 1800-2023 7.3;
SIR_SPEC.md 4.5).

A design has one union in one place, of a type made from a fixed seed:
vectors of two and four states, reals, packed structures, and structures,
arrays and unions of them. Statements write and read its members and parts of
them in every way: whole and in part, with constant and run-time indices,
inside and outside arrays, as single values and as structures and arrays,
blocking and nonblocking, and copy the union through assignments, arguments
and results. The bits that every member reads after each step are worked out
here, with the union as a list of bits.

axes: place x type of member x form of write x index x way of reading"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import itertools
import random
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

# (type, width, four states, how a part may be selected)
VECTORS = [
    ('byte', 8, False, 'down'), ('shortint', 16, False, 'down'), ('int', 32, False, 'down'),
    ('longint', 64, False, 'down'), ('integer', 32, True, 'down'),
    ('bit [4:0]', 5, False, 'down'), ('logic [6:0]', 7, True, 'down'),
    ('logic signed [0:10]', 11, True, 'up'), ('logic', 1, True, None),
    ('bit [69:0]', 70, False, 'down'), ('logic [1:0][3:0]', 8, True, None),
    ('packed_t', 7, True, None), ('state_t', 3, False, None),
]
REALS = [('real', 64), ('shortreal', 32)]
RANGES = [('[0:2]', [0, 1, 2]), ('[2:0]', [2, 1, 0]), ('[-1:1]', [-1, 0, 1]), ('[4]', [0, 1, 2, 3]),
          ('[1:0]', [1, 0]), ('[5:5]', [5])]
PLACES = ('module', 'automatic', 'static', 'property', 'method', 'static property', 'member',
          'element', 'element at k', 'queue', 'dynamic', 'associative', 'package', 'interface',
          'virtual', 'reference', 'parameterized')
# Where a nonblocking assignment and an always_comb can name the union.
STATIC = ('module', 'member', 'element', 'package', 'interface')


class Type:
    """A type: its leaves are (path, offset, vector or real)."""
    names = itertools.count()

    def __init__(self, text, width, four, kind, parts=()):
        self.text, self.width, self.four, self.kind = text, width, four, kind
        self.parts = parts  # Of a record or union: (name, type); of an array: (index, type).

    def leaves(self, path='', offset=0):
        if self.kind in ('vector', 'real'):
            yield path, offset, self
            return
        for name, part, at in self.children():
            yield from part.leaves(path + name, offset + at)

    def children(self):
        at = 0
        for name, part in self.parts:
            yield (f'[{name}]' if self.kind == 'array' else f'.{name}'), part, at
            if self.kind != 'union':
                at += part.width

    def everything(self, path='', offset=0):
        """Every part, also the ones that are no single value."""
        yield path, offset, self
        if self.kind not in ('vector', 'real'):
            for name, part, at in self.children():
                yield from part.everything(path + name, offset + at)

    def mixed(self):
        return self.kind == 'union' or any(part.mixed() for _, part in self.parts)


class Types:
    def __init__(self, rng):
        self.rng, self.declared = rng, []

    def named(self, made):
        name = f't{len(self.declared)}_t'
        dims = made.text if made.kind == 'array' else ''
        body = made.parts[0][1].text if made.kind == 'array' else made.text
        self.declared.append((name, f'typedef {body} {name}{dims};'))
        made.text = name
        return made

    def make(self, depth):
        rng = self.rng
        choice = rng.random()
        if depth == 0 or choice < 0.35:
            if rng.random() < 0.25:
                text, width = rng.choice(REALS)
                return Type(text, width, False, 'real')
            text, width, four, _ = rng.choice(VECTORS)
            return Type(text, width, four, 'vector')
        if choice < 0.6:
            element = self.make(depth - 1)
            dims, indices = rng.choice(RANGES)
            return self.named(Type(dims, element.width * len(indices), element.four, 'array',
                                   [(k, element) for k in indices]))
        count = rng.choice((1, 2, 2, 3))
        return self.record('struct' if choice < 0.88 else 'union',
                           [self.make(depth - 1) for _ in range(count)])

    def record(self, kind, types):
        parts = [('abcdefgh'[k], t) for k, t in enumerate(types)]
        body = ' '.join(f'{t.text} {name};' for name, t in parts)
        widths = [t.width for t in types]
        return self.named(Type(f'{kind} {{ {body} }}',
                               sum(widths) if kind == 'struct' else max(widths),
                               any(t.four for t in types), kind, parts))


def two(bits):
    return bits.replace('x', '0').replace('z', '0')


class Design:
    def __init__(self, place, seed):
        self.rng = rng = random.Random(f'union {place} {seed}')
        self.place = place
        self.types = Types(rng)
        members = [self.types.make(rng.choice((0, 1, 1, 2))) for _ in range(rng.choice((2, 3, 4)))]
        self.union = self.types.record('union', members)
        self.path = {'module': 'u', 'automatic': 'u', 'static': 'u', 'property': 'o.u',
                     'method': 'u', 'static property': 'holder::u', 'member': 's.u',
                     'element': 'a[1]', 'element at k': 'a[k1]', 'queue': 'q[1]',
                     'dynamic': 'q[k1]', 'associative': 'h["x"]', 'package': 'pkg::u',
                     'interface': 'bus.u', 'virtual': 'vif.u', 'reference': 'u',
                     'parameterized': 'o.u'}[place]
        # The bits from bit 0, of the union and of its copy.
        self.bits = ['x' if self.union.four else '0'] * self.union.width
        self.body, self.expected = [], []
        self.whole = [t for t in self.union.everything() if t[2] is not self.union]
        self.leaves = list(self.union.leaves())
        self.seen = []
        if place in STATIC:
            self.seen = rng.sample(self.leaves, min(len(self.leaves), 4))

    # --- The model ---

    def put(self, offset, bits):
        """Writes bits, the first one the most significant."""
        for k, bit in enumerate(reversed(bits)):
            self.bits[offset + k] = bit if self.union.four else two(bit)

    def get(self, offset, width):
        return ''.join(reversed(self.bits[offset:offset + width]))

    def value(self, offset, leaf):
        """What a read of a single value gives, or None for a real that is no number."""
        bits = self.get(offset, leaf.width)
        if not leaf.four:
            bits = two(bits)
        if leaf.kind == 'real':
            exponent = bits[1:12] if leaf.width == 64 else bits[1:9]
            if '0' not in exponent:
                return None
        return bits

    # --- Texts ---

    def literal(self, leaf):
        """A value of a leaf, and its bits."""
        rng = self.rng
        if leaf.kind == 'real':
            number = rng.choice((0.0, 1.5, -2.25, 100.0, 0.375, -1024.5))
            code = struct.pack('>d' if leaf.width == 64 else '>f', number)
            return repr(number), ''.join(f'{b:08b}' for b in code)
        if leaf.text == 'state_t':
            name, bits = rng.choice((('IDLE', '000'), ('RUN', '011'), ('DONE', '110')))
            return name, bits
        bits = ''.join(rng.choice('010101xz' if leaf.four and rng.random() < 0.3 else '01')
                       for _ in range(leaf.width))
        return f"{leaf.width}'b{bits}", bits

    def pattern(self, made):
        """An assignment pattern for a type without unions, and its bits from bit 0."""
        if made.kind in ('vector', 'real'):
            text, bits = self.literal(made)
            return text, bits[::-1]
        texts, bits = [], ''
        for _, part in made.parts:
            text, more = self.pattern(part)
            texts.append(text)
            bits += more
        return "'{" + ', '.join(texts) + '}', bits

    def indexed(self, path):
        """The path, with some of its indices known only at run time."""
        out, rest = '', path
        while '[' in rest:
            before, _, rest = rest.partition('[')
            index, _, rest = rest.partition(']')
            roll = self.rng.random() if index != 'far' else 1
            if roll < 0.35:
                index = {-1: 'km', 0: 'k0', 1: 'k1', 2: 'k2', 3: 'k3', 5: 'k5'}[int(index)]
            elif roll < 0.45:
                index = f'k1 + {int(index) - 1}' if int(index) > 0 else f'k1 - {1 - int(index)}'
            out += f'{before}[{index}]'
        return out + rest

    def show(self, name, leaves, value):
        """Prints single values that `value` gives, each in binary."""
        codes, texts, wanted = [], [], []
        for path, offset, leaf in leaves:
            bits = value(offset, leaf)
            if bits is None:
                continue
            read = name + self.indexed(path)
            if leaf.kind == 'real':
                read = f'${"" if leaf.width == 64 else "short"}realtobits({read})'
            codes.append('%b')
            texts.append(read)
            wanted.append(bits)
        for k in range(0, len(codes), 8):
            self.body.append(f'$display("{" ".join(codes[k:k + 8])}", '
                             f'{", ".join(texts[k:k + 8])});')
            self.expected.append(' '.join(wanted[k:k + 8]))

    def check(self):
        some = self.rng.sample(self.leaves, min(len(self.leaves), 6))
        self.show(self.path, some, self.value)
        if self.seen:
            self.body.append('#1;')
            for k, (_, offset, leaf) in enumerate(self.seen):
                bits = self.value(offset, leaf)
                if bits is not None:
                    self.body.append(f'$display("seen {k} %b", seen{k});')
                    self.expected.append(f'seen {k} {bits}')

    # --- Statements ---

    def single(self):
        rng = self.rng
        path, offset, leaf = rng.choice(self.leaves)
        text, bits = self.literal(leaf)
        nonblocking = self.place in STATIC and rng.random() < 0.3
        self.body.append(f'{self.path}{self.indexed(path)} {"<=" if nonblocking else "="} {text};'
                         + (' #1;' if nonblocking else ''))
        self.put(offset, bits)

    def part(self):
        """A part-select of a vector member."""
        rng = self.rng
        chosen = [(p, o, t) for p, o, t in self.leaves
                  if any(t.text == v[0] and v[3] for v in VECTORS)]
        if not chosen:
            return self.single()
        path, offset, leaf = rng.choice(chosen)
        up = next(v[3] for v in VECTORS if v[0] == leaf.text) == 'up'
        low = rng.randrange(leaf.width)
        high = rng.randrange(low, min(leaf.width, low + 9))
        bits = ''.join(rng.choice('01xz' if leaf.four else '01') for _ in range(high - low + 1))
        left, right = (leaf.width - 1 - high, leaf.width - 1 - low) if up else (high, low)
        select = f'{left}:{right}'
        named = self.indexed(path)
        if low == high and rng.random() < 0.5:
            select = str(left)
        elif rng.random() < 0.3 and right in (0, 1, 2, 3, 5) and not up and 'k' not in named:
            # Inside an element chosen at run time it is not provided
            # (SIR_SPEC.md 5.3).
            select = f'k{right} +: {high - low + 1}'
        self.body.append(f"{self.path}{named}[{select}] = {len(bits)}'b{bits};")
        self.put(offset + low, bits)
        return None

    def change(self):
        """A read-modify-write of a two-state vector member."""
        rng = self.rng
        chosen = [(p, o, t) for p, o, t in self.leaves
                  if t.text in ('byte', 'shortint', 'int', 'longint', 'bit [4:0]')]
        if not chosen:
            return self.single()
        path, offset, leaf = rng.choice(chosen)
        old = int(self.value(offset, leaf), 2)
        step = rng.randrange(1, 100)
        code, new = rng.choice(((f'{{}} += {step};', old + step), ('{}++;', old + 1),
                                ('--{};', old - 1), (f'{{}} ^= {step};', old ^ step)))
        self.body.append(code.format(self.path + self.indexed(path)))
        self.put(offset, format(new % (1 << leaf.width), f'0{leaf.width}b')[-leaf.width:])
        return None

    def outside(self):
        """An index that names no element."""
        chosen = [(p, o, t) for p, o, t in self.leaves if '[' in p]
        if not chosen:
            return self.single()
        path, _, leaf = self.rng.choice(chosen)
        cuts = [k for k, c in enumerate(path) if c == '[']
        cut = self.rng.choice(cuts)
        path = path[:cut] + '[far]' + path[path.index(']', cut) + 1:]
        text, _ = self.literal(leaf)
        if self.rng.random() < 0.5:
            self.body.append(f'{self.path}{path} = {text};')
        self.show(self.path, [(path, 0, leaf)],
                  lambda _, t: ('x' if t.four else '0') * t.width)
        return None

    def aggregate(self):
        """A structure, an array or a union in the union, as a whole."""
        rng = self.rng
        chosen = [w for w in self.whole if w[2].kind not in ('vector', 'real')]
        if not chosen:
            return self.single()
        path, offset, made = rng.choice(chosen)
        held = f'v_{made.text}'
        target = self.path + self.indexed(path)
        way = rng.random()
        if way < 0.4 and not made.mixed():
            text, bits = self.pattern(made)
            nonblocking = self.place in STATIC and rng.random() < 0.3
            self.body.append(f'{target} {"<=" if nonblocking else "="} {text};'
                             + (' #1;' if nonblocking else ''))
            self.put(offset, bits[::-1])
        elif way < 0.7 and not made.mixed():
            text, bits = self.pattern(made)
            self.body.append(f'{held} = {text}; {target} = {held};')
            self.put(offset, bits[::-1])
            self.body.append(f'$display("same %b", {held} === {target});')
            self.expected.append('same 1')
        else:
            # Out of the union: each single value is read by its own type.
            self.body.append(f'{held} = {target};' if rng.random() < 0.6 else
                             f'copy_{made.text}({target}, {held});')
            if made.kind == 'union':
                inner = [(p, offset + o, t) for p, o, t in made.leaves()]
                # The copy has the states of the inner union.
                self.show(held, inner, lambda o, t: self.value(o, t))
            else:
                self.show(held, [(p, offset + o, t) for p, o, t in made.leaves()], self.value)
        return None

    def slice(self):
        rng = self.rng
        chosen = [w for w in self.whole if w[2].kind == 'array' and len(w[2].parts) > 2
                  and not w[2].mixed()]
        if not chosen:
            return self.single()
        path, offset, made = rng.choice(chosen)
        step = made.parts[0][1].width
        first = rng.randrange(len(made.parts) - 1)
        left, right = made.parts[first][0], made.parts[first + 1][0]
        select = rng.choice((f'{left}:{right}', f'{min(left, right)} +: 2',
                             f'k1 + {max(left, right) - 1} -: 2'))
        texts, bits = [], ''
        for _ in range(2):
            text, more = self.pattern(made.parts[0][1])
            texts.append(text)
            bits += more
        self.body.append(f'{self.path}{self.indexed(path)}[{select}] = \'{{{", ".join(texts)}}};')
        self.put(offset + first * step, bits[::-1])
        return None

    def copy(self):
        rng = self.rng
        way = rng.choice(('other = {0};', 'other = pass({0});', 'give({0}, other);',
                          'other = one ? {0} : other;', 'other = {0}; swap({0}, other);'))
        self.body.append(way.format(self.path))
        self.show('other', rng.sample(self.leaves, min(len(self.leaves), 5)), self.value)
        self.body.append(f'{self.path} = other;')

    def source(self, steps):
        self.check()
        for _ in range(steps):
            self.rng.choice((self.single, self.single, self.part, self.change, self.outside,
                             self.aggregate, self.aggregate, self.slice, self.copy))()
            self.check()
        union = self.union.text
        lines = ['package pkg;',
                 '  typedef struct packed { logic [2:0] h; bit [3:0] l; } packed_t;',
                 "  typedef enum bit [2:0] { IDLE = 0, RUN = 3, DONE = 6 } state_t;",
                 *(f'  {text}' for _, text in self.types.declared)]
        if self.place == 'package':
            lines += [f'  {union} u;']
        lines += ['endpackage', 'import pkg::*;']
        if self.place in ('interface', 'virtual'):
            lines += [f'interface holder; {union} u; endinterface']
        variables = 'int k0 = 0, k1 = 1, k2 = 2, k3 = 3, k5 = 5, km = -1, far = 99; bit one = 1;'
        held = ' '.join(f'{name} v_{name};' for name, _ in self.types.declared)
        helpers = [f'function automatic {union} pass({union} v); return v; endfunction',
                   f'task automatic give(input {union} v, output {union} w); w = v; endtask',
                   f'task automatic swap(inout {union} v, ref {union} w); {union} x = v; v = w; '
                   'w = x; endtask']
        helpers += [f'task automatic copy_{name}(input {name} v, output {name} w); w = v; endtask'
                    for name, _ in self.types.declared]
        body = '\n    '.join(self.body)
        before = {'property': 'o = new;', 'parameterized': 'o = new;',
                  'queue': 'q.push_back(other); q.push_back(other);', 'dynamic': 'q = new[3];',
                  'virtual': 'vif = bus;'}.get(self.place, '')
        local = f'{variables} {held} {union} other;'
        if self.place in ('property', 'method', 'static property', 'parameterized'):
            word = 'static ' if self.place == 'static property' else ''
            head = 'class holder' + (' #(type T = int);' if self.place == 'parameterized' else ';')
            lines += [head, f'  {word}{"T" if self.place == "parameterized" else union} u;']
            if self.place == 'method':
                lines += [f'  {h}' for h in helpers]
                lines += ['  task run();', f'    {local}', f'    {body}', '  endtask']
            lines += ['endclass']
        lines += ['module top;']
        if self.place == 'method':
            return '\n'.join([*lines, '  holder o = new; initial o.run();', 'endmodule']) + '\n'
        lines += [f'  {h}' for h in helpers]
        here = {'module': f'{union} u;', 'property': 'holder o;',
                'parameterized': f'holder #({union}) o;', 'member': f'struct {{ byte n; {union} u; '
                'real r; } s;', 'element': f'{union} a[0:2];', 'element at k': f'{union} a[2:0];',
                'queue': f'{union} q[$];', 'dynamic': f'{union} q[];',
                'associative': f'{union} h[string];', 'interface': 'holder bus();',
                'virtual': 'holder bus(); virtual holder vif;'}.get(self.place, '')
        lines += [f'  {here}']
        for k, (path, _, leaf) in enumerate(self.seen):
            read = self.path + path
            if leaf.kind == 'real':
                read = f'${"" if leaf.width == 64 else "short"}realtobits({read})'
            lines += [f'  logic [{leaf.width - 1}:0] seen{k}; always_comb seen{k} = {read};']
        if self.place in ('automatic', 'static', 'reference'):
            life = 'static' if self.place == 'static' else 'automatic'
            formal = f'ref {union} u' if self.place == 'reference' else ''
            local = local.replace('int k0', 'static int k0').replace('bit one', 'static bit one') \
                if life == 'static' else local
            lines += [f'  task {life} run({formal});',
                      f'    {local} {"" if formal else union + " u;"}', f'    {body}', '  endtask']
            if formal:
                lines += [f'  {union} actual;']
            body = f'run({"actual" if formal else ""});'
        else:
            lines += [f'  {local}']
        return '\n'.join([*lines, '  initial begin', f'    {before}', f'    {body}', '  end',
                          'endmodule']) + '\n'


# The value that a union has at first, `%p`, and what else has no place in the
# designs above.
FIXED = {
    'first value': ('''
module top;
  typedef union { struct { int a = 5; logic [3:0] b = 4'b1x0z; int c[2] = '{7, 8}; } s; logic [99:0] v;
  } u_t;
  typedef union { bit [3:0] n; logic [7:0] w; } v_t;
  typedef struct { byte p; u_t u; } r_t;
  class c; u_t u, z[2]; r_t r; endclass
  u_t u, a[2], q[]; r_t r; v_t v; c o = new; int k = 7;
  function automatic u_t make(); u_t x; return x; endfunction
  function automatic void set(output u_t x); endfunction
  initial begin
    $display("%0d %b %0d %0d %h", u.s.a, u.s.b, u.s.c[0], u.s.c[1], u.v[99:96]);
    $display("%0d %0d %0d %0d", a[1].s.a, r.u.s.a, o.u.s.c[1], o.r.u.s.a);
    begin automatic u_t x; $display("%0d %b", x.s.a, x.s.b); end
    u.s.a = 1; set(u); $display("%0d", u.s.a);
    $display("%0d %b %b", make().s.a, v.n, v.w);
    u.s.a = 1; a = '{u, u}; r.u = u; o.z = a;
    $display("%0d %b %0d %0d", a[k].s.a, a[k].s.b, a[k].s.c[1], a[k].v[99:96] === 4'b0);
    $display("%0d %0d %0d", o.z[k].s.a, o.z[1].s.a, q[k].s.a); u = a[k]; $display("%0d", u.s.c[0]);
  end
endmodule
''', ['5 1x0z 7 8 0', '5 5 8 5', '5 1x0z', '5', '5 0000 xxxxxxxx',
      '5 1x0z 8 1', '5 1 5', '7']),
    'pattern': ('''
module top;
  typedef enum bit [1:0] { A, B } e_t;
  typedef union { int i; real r; } p_t;
  typedef union { shortreal f; int i; } f_t;
  typedef union { struct { byte n; real r; logic [3:0] a[1:0]; e_t e; p_t p; } s; int i; } u_t;
  u_t u; p_t p, q[$], h[string]; f_t f; struct { int k; p_t p; } s; e_t e = B;
  initial begin
    p.i = -3; f.f = 2.5; s.k = 1; s.p.i = 4; q = {p, p}; q[0].i = 9; h["x"].i = 6;
    u.s.n = 7; u.s.r = 0.5; u.s.a = '{4'h3, 4'bx}; u.s.e = B; u.s.p.i = 11;
    $display("%p %p %p", p, f, s);
    $display("%p %p", q, h);
    $display("%p", u);
    $display("%0p", u);
  end
endmodule
''', ["'{i:-3} '{f:2.5} '{k:1, p:'{i:4}}", "'{'{i:9}, '{i:-3}} '{\"x\":'{i:6}}",
      "'{s:'{n:7, r:0.5, a:'{3, x}, e:B, p:'{i:11}}}", "'{'{7, 0.5, '{3, x}, B, '{11}}}"]),
    'constants': ('''
module top;
  typedef union { int i; struct { byte a; logic [7:0] b; } s; real r; } u_t;
  function automatic u_t whole(int x); u_t v; v.i = x; return v; endfunction
  function automatic u_t parts(byte x); u_t v; v.s.a = x; v.s.b = 8'b1x; return v; endfunction
  function automatic u_t number(real x); u_t v; v.r = x; return v; endfunction
  localparam u_t W = whole(258), P = parts(3), N = number(1.5);
  u_t a = W, b = P;
  parameter u_t L[2] = '{W, P};
  initial begin
    $display("%0d %0d %b", W.i, a.s.a, b.s.b);
    $display("%f %0d %0d", N.r, L[0].i, L[1].s.a);
    $display("%b", a.r == N.r);
  end
endmodule
''', ['258 2 0000001x', '1.500000 258 3', '0']),
    'classes': ('''
typedef union { int i; struct { byte a; logic [7:0] b[2]; } s; } u_t;
class c;
  rand bit [7:0] k; u_t u; static u_t s; const u_t n; u_t q[$];
  constraint near { k > u.i; k < u.i + 5; }
  function new(u_t v); u = v; n = v; endfunction
  function u_t get(); return u; endfunction
  virtual task put(input u_t v = u, output u_t o); o = v; o.s.a++; endtask
  function c copy(); copy = new this; endfunction
endclass
class g #(type T = int); T v; function T f(T x); v = x; return v; endfunction endclass
module top;
  c o, d; u_t x; g #(u_t) h = new; int f[$];
  initial begin
    x.i = 100; o = new(x); void'(o.randomize());
    $display("%b", o.k inside {[101:104]});
    d = o.copy(); d.u.s.a = 1; $display("%0d %0d %0d", o.u.i, d.u.i, o.n.i);
    o.put(.o(x)); c::s = x; $display("%0d %0d %0d", x.i, o.s.i, o.get().s.a);
    $display("%0d", h.f(x).i);
    o.q.push_back(x); o.q[0].s.b = '{1, 2}; $display("%h", o.q[0].i);
    f = o.q.find_index(e) with (e.s.a == 101); $display("%p %0d", f, o.q.sum(e) with (e.i));
    x = o.q.pop_front(); $display("%h", x.i);
  end
endmodule
''', ['1', '100 1 100', '101 101 100', '101', '00020165', "'{0} 131429", '00020165']),
    'coverage': ('''
module top;
  typedef union { int i; byte b; } u_t; u_t u; bit clk;
  covergroup cg @(posedge clk); a: coverpoint u.b { bins x[] = {1, 2, 3}; } endgroup
  cg g = new;
  initial begin
    u.i = 1; #1 clk = 1; #1 clk = 0; u.b = 3; #1 clk = 1; #1 $display("%0.1f", g.a.get_coverage());
  end
endmodule
''', ['66.7']),
    'events': ('''
module top;
  typedef union { int i; struct { byte a; logic b; } s; real r; } u_t;
  u_t u, a[2]; int c1, c2, c3, c4, c5;
  always @(u.i) c1++;
  always @(posedge u.s.b) c2++;
  always @(u.s.a) c3++;
  always @(a[1].s.a or a[0].i) c4++;
  always @(u.r) c5++;
  initial begin
    #1 u.i = 32'h100; #1 u.i = 32'h101; #1 u.i = 32'h001; #1 u.s.b = 1;
    #1 a[1].i = 5; #1 a[1].i = 32'h10005; #1 a[0].i = 1;
    #1 $display("%0d %0d %0d %0d", c1, c2, c3, c4);
    fork begin wait (u.s.a == 9); $display("woke %0t", $time); end join_none
    #1 u.i = 9; #1;
    $monitor("%0d %p", u.s.a, u); #1 u.i = 10; #1 u.i = 32'h10a;
    #1 c5 = 0; #1 u.r = 2.0; #1 $display("%0d", c5);
  end
endmodule
''', ['4 2 1 2', 'woke 9', "9 '{i:9}", "10 '{i:10}", "10 '{i:266}", "0 '{i:0}", '1']),
    'force': ('''
module top;
  typedef union { int i; struct { byte a; logic [7:0] b[2]; } s; shortreal r; } u_t; u_t u, w;
  initial begin
    u.i = 32'h11223344; force u.s.a = 8'h77; #1 $display("%h", u.i);
    u.i = 0; #1 $display("%h", u.i);
    release u.s.a; u.s.a = 1; #1 $display("%h", u.i);
    assign u.s.b[1] = 8'haa; #1 $display("%h", u.i);
    deassign u.s.b[1]; u.i = 5; #1 $display("%h", u.i);
    force w = u; #1 $display("%h", w.i); release w;
  end
endmodule
''', ['11223377', '00000077', '00000001', '00aa0001', '00000005', '00000005']),
    'elaboration': ('''
module sub #(parameter type T = int, T V = 0)(input T a, output T b);
  assign b = a; T c = V;
endmodule
module top;
  typedef union { int i; byte b[4]; } u_t;
  function automatic u_t mk(int x); mk.i = x; endfunction
  localparam u_t P = mk(77);
  if (P.i == 77) begin : g initial $display("gen %0d", P.b[0]); end
  u_t x, y; sub #(.T(u_t), .V(P)) s(x, y); int d[P.i];
  initial begin x.i = 6; #1 $display("%0d %0d %0d", y.i, s.c.i, $size(d)); end
endmodule
''', ['gen 77', '6 77 77']),
    'mailbox': ('''
module top;
  typedef union { int i; byte b[4]; } u_t; mailbox #(u_t) m = new; u_t u, v;
  struct { u_t u; int k; } s, t;
  initial begin
    u.i = 32'h0a0b0c0d; m.put(u); m.get(v); $display("%h", v.b[3]);
    s.u = v; t = s; t.u.b[0] = 1; $display("%h %h", s.u.i, t.u.i);
    s.u.i++; $display("%h", s.u.i); s.u.b[1] += 2; $display("%h", s.u.i);
    {u.b[0], u.b[1]} = 16'h1122; $display("%h", u.i);
  end
endmodule
''', ['0a', '0a0b0c0d 0a0b0c01', '0a0b0c0e', '0a0b0e0e', '0a0b2211']),
    'delayed': ('''
module top;
  typedef union { int i; struct { byte a; logic [7:0] b[2]; } s; shortreal r; } u_t;
  u_t u, w, a[2]; event e; int k = 1;
  initial begin
    u.i = 0; u.s.a <= #2 8'h12; u.s.b[k] <= #1 8'h34; k = 0;
    #1 $display("%h", u.i); #1 $display("%h", u.i);
    u.r <= 1.5; #1 $display("%h %f", u.i, u.r);
    u.s.b <= '{8'h1, 8'h2}; #1 $display("%h", u.i);
    w <= u; a[k] <= #1 u; #2 $display("%h %h", w.i, a[0].i);
    u.s.a <= @(e) 8'h55; #1 ->e; #1 $display("%h", u.i);
    w.s <= @(e) u.s; u.i = 0; ->e; #1 $display("%h", w.s.a);
    u.s.a = #1 8'h56; $display("%h", u.i);
  end
endmodule
''', ['00000000', '00340000', '3fc00000 1.500000', '3f020100', '3f020100 3f020100', '3f020155',
      '55', '00000056']),
    'sampled': ('''
module top;
  typedef union { struct { byte a = 7; logic b; logic [3:0] c[2]; } s; int i; } u_t;
  u_t u, w[2]; bit clk; int k, bad; always #5 clk = ~clk; struct { u_t u; } r;
  assert property (@(posedge clk) u.s.c[k] == 3 |=> $stable(u.s.a) && r.u.i == 5) else bad++;
  assert property (@(posedge clk) w[1].s.b |-> w[k].s.b);
  always @(posedge clk)
    $display("%0t %0d %0d %b", $time, $past(u.s.a), $sampled(u.s.a), $changed(u.s.a));
  initial begin
    r.u.i = 5; #1 u.s.c[0] = 3; k = 1; #7 u.s.c[1] = 3; u.s.a = 3; w[1].s.b = 1;
    #10 u.s.a = 4; #10 u.i = 3; #15 $display("%0d", bad); $finish;
  end
endmodule
''', ['5 7 7 0', '15 7 3 1', '25 3 4 1', '35 4 3 1', '2']),
    'streams': ('''
module top;
  typedef union { byte m; int n; } un_t;
  typedef struct { byte p; un_t u; byte r; } su_t;
  typedef union { struct { byte a[2]; logic [3:0] n; } s; logic [63:0] v; } dn_t;
  un_t un, u2[1:0], q[$], h[int]; su_t su; dn_t d; byte b, bq[$];
  logic [15:0] r16; logic [23:0] r24;
  initial begin
    un.n = 32'h1122335a; su.p = 1; su.u.n = 32'habcd02; su.r = 3;
    d.s.a = '{8'h81, 8'h42}; d.s.n = 4'b1x0z;
    u2[1].m = 8'he1; u2[0].m = 8'he0; q = {un, u2[1]}; h[3] = un; h[1] = u2[0];
    r16 = {>>{un, 8'hc3}}; $display("%h", r16);
    r24 = {>>{su}}; $display("%h", r24);
    r24 = {<<8{su}}; $display("%h", r24);
    r24 = {>>{d}}; $display("%b", r24);
    r16 = {>>{u2}}; $display("%h", r16);
    r16 = {>>{q}}; $display("%h", r16);
    r16 = {>>{h}}; $display("%h", r16);
    {>>{un, b}} = 16'h7788; $display("%h %h %h", un.n, un.m, b);
    {>>{su}} = 24'h010203; $display("%h %h %h", su.p, su.u.n, su.r);
    {<<8{su}} = 24'h010203; $display("%h %h %h", su.p, su.u.n, su.r);
    {>>{d}} = 20'habcde; $display("%h %h %h", d.s.a[0], d.s.a[1], d.s.n);
    {>>{u2}} = 16'h3344; $display("%h %h", u2[1].m, u2[0].m);
    bq = {>>{un, su}}; $display("%p", bq);
    {>>{un, bq}} = 32'h01020304; $display("%h %p", un.m, bq);
    r24 = {>>{un.n[7:0], su.u}}; $display("%h", r24);
  end
endmodule
''', ['5ac3', '010203', '030201', '10000001010000101x0z0000', 'e1e0', '5ae1', 'e05a',
      '11223377 77 88', '01 00abcd02 03', '03 00abcd02 01', 'ab cd e', '33 44', "'{119, 3, 2, 1}",
      "01 '{2, 3, 4}", '010200']),
    'sensitivity': ('''
module top;
  typedef union { bit [31:0] w; struct { byte a; byte c[2]; byte d; } s; real r; } u_t;
  u_t u; int k = 1, n, m, e, e2; byte x, y; real z;
  always_comb begin x = u.s.d; n++; end
  always_comb begin y = u.s.c[k]; m++; end
  always @(z) e++;
  always @(z * 2.0) e2++;
  initial begin
    #1 $display("%0d %0d %0d %0d", x, y, n, m);
    #1 u.s.d = 5; #1 $display("%0d %0d %0d %0d", x, y, n, m);
    #1 u.s.a = 1; #1 $display("%0d %0d %0d %0d", x, y, n, m);
    #1 u.s.c[1] = 7; #1 $display("%0d %0d %0d %0d", x, y, n, m);
    #1 k = 0; #1 u.s.c[0] = 3; #1 $display("%0d %0d %0d %0d", x, y, n, m);
    z = 1.25; #1 z = 1.5; #1 z = 1.5; #1 $display("%0d %0d", e, e2);
  end
endmodule
''', ['0 0 1 1', '5 0 2 1', '5 0 2 1', '5 7 2 2', '5 3 2 4', '2 2']),
    'constant bits': ('''
module top;
  typedef struct { byte a; logic b; } s_t; typedef union { s_t s; logic [11:0] w; byte n; } u_t;
  function u_t f(byte n); f.n = n; endfunction
  localparam u_t P = f(5); const u_t c = f(6); u_t u, a[1:0]; localparam u_t Q[2] = '{f(1), f(2)};
  initial begin
    $display("%b %b %b", P.w, c.w, Q[1].w); u = P; $display("%b", u.w); a = Q; $display("%b", a[0].w);
    u.w = 12'bx0z1_0000_00x1; $display("%p", u);
  end
endmodule
''', ['xxxx00000101 xxxx00000110 xxxx00000010', 'xxxx00000101', 'xxxx00000010', "'{s:'{a:1, b:1}}"]),
    'waveform': ('''
module top;
  typedef union { logic [9:0] n; struct { byte a; logic b; } s; } u_t; typedef union { bit b; } o_t;
  u_t u; o_t o; struct { int k; u_t u; } r; string s; int f;
  initial begin
    $dumpfile("w.vcd"); $dumpvars(1, u, o, r); u.n = 10'h2a5; o.b = 0;
    #1 u.s.a = 8'h3c; r.u.s.b = 1; o.b = 1; #1 u.s.b = 1; #1 $dumpflush;
    f = $fopen("w.vcd", "r");
    while ($fgets(s, f) != 0)
      if (s.len() > 1 && (s.substr(0, 3) == "$var" || s[0] inside {"b", "0", "1", "#"}))
        $write("%s", s);
  end
endmodule
''', ['$var reg 10 ! u [9:0] $end', '$var reg 1 " o $end', '$var integer 32 # k [31:0] $end',
      '$var reg 10 $ u [9:0] $end', '#0', 'b1010100101 !', '0"', 'b0 #', 'bx $', '#1',
      'b1000111100 !', '1"', 'bx1xxxxxxxx $', '#2', 'b1100111100 !']),
    'files': ('''
module top;
  typedef struct { logic [7:0] a; logic [39:0] b; } two_t;
  typedef union { two_t t; longint w; } u_t;
  typedef struct { byte n; u_t u; logic [15:0] m; } r_t;
  typedef union { logic [15:0] h; logic [31:0] w; } alt_t;
  r_t r, s; u_t u; alt_t a[2], b; int fd, n; string f = "%p", t;
  initial begin
    r.n = 1; r.u.t = '{8'h22, 40'h3344556677}; r.m = 16'h8899; u.t = '{8'h1x, 40'h1};
    fd = $fopen("union.bin", "wb"); $fwrite(fd, "%u%z%0d", r, u, 5); $fclose(fd);
    fd = $fopen("union.bin", "rb");
    while (!$feof(fd)) begin n = $fgetc(fd); if (n >= 0) $write("%h", n[7:0]); end
    $display(""); void'($rewind(fd)); b.w = '1;
    n = $fread(s.u, fd); $display("%0d %h %h", n, s.u.t.a, s.u.t.b);
    n = $fread(b, fd); $display("%0d %h", n, b.w);
    n = $fread(a, fd); $display("%0d %h %h", n, a[0].h, a[1].h);
    $fclose(fd); t = $sformatf(f, b); $display("%s", t);
  end
endmodule
''', ['01000000' '22000000' '77665544' '33000000' '99880000' '1f000000' '0f000000' '01000000'
      '00000000' '00000000' '00000000' '35',
      '6 01 0000002200', '2 ffff0000', '4 7766 5544', "'{h:0}"]),
    'condition': ('''
module top;
  typedef union { int i; logic [39:0] v; } u_t;
  typedef union { bit [7:0] a; byte b; } t_t;
  u_t p, q, r; t_t m, n, o; logic c = 1'bx; int calls;
  function automatic u_t f(u_t x); calls++; return x; endfunction
  initial begin
    p.v = 40'h1234567890; q.v = 40'h12345678ff; m.a = 5; n.a = 6;
    r = c ? p : q; $display("%h", r.v);
    r = c ? p : p; $display("%h", r.v);
    o = c ? m : n; $display("%0d", o.a);
    c = 1; r = c ? f(p) : f(q); $display("%h %0d", r.v, calls);
    c = 0; r = c ? f(p) : f(q); $display("%h %0d", r.v, calls);
  end
endmodule
''', ['xxxxxxxxxx', '1234567890', '0', '1234567890 1', '12345678ff 2']),
    'ports': ('''
typedef union { int i; logic [7:0] b[4]; real r; } u_t;
typedef union { logic [15:0] w; logic [7:0] b[2]; } n_t;
module add(input var u_t a, output u_t y, input n_t n, output logic [7:0] m);
  int k = 2;
  always_comb begin y = a; y.b[k] = a.b[0] + 1; end
  assign m = n.b[1];
endmodule
module top;
  u_t x, z; n_t n; logic [7:0] m; int wakes;
  add one(.a(x), .y(z), .n(n), .m(m));
  assign n.b[0] = 8'h12; assign n.b[1] = z.b[3];
  always @(z.b[3]) wakes++;
  initial begin
    #1 x.i = 32'h44332211;
    #1 $display("%h %h %h %0d", z.i, m, n.w, wakes);
    x.b[1] = 8'hee;
    #1 $display("%h %h %0d", z.i, m, wakes);
  end
endmodule
''', ['44122211 44 4412 1', '4412ee11 44 1']),
    'loops': ('''
module top;
  typedef union { byte b[4]; struct { shortint h[2]; } s; int i; } u_t;
  u_t u, q[$]; int sum; byte got[$]; shortint both[2];
  initial begin
    foreach (u.b[k]) u.b[k] = byte'(k + 1);
    foreach (u.s.h[k]) sum += u.s.h[k];
    $display("%h %h", u.i, sum);
    got = {u.b}; $display("%p %0d", got, u.b.sum());
    both = u.s.h; both.reverse(); u.s.h = both; $display("%h", u.i);
    q.push_back(u); q[0].b[0]++; $display("%h %h", q[0].i, u.i);
    for (int k = 0; k < 4; k++) u.b[k] <= #1 byte'(8'h10 * k);
    #2 $display("%h %b", u.i, u.b[0] inside {u.b});
    fork begin automatic u_t w; w.i = 5; #1 w.b[1] = 1; $display("%h", w.i); end join
  end
endmodule
''', ['04030201 00000604', "'{1, 2, 3, 4} 10", '02010403', '02010404 02010403', '30201000 1',
      '00000105']),
}

# (design, what is reported): forms that are not implemented.
REFUSED = [
    ('typedef union { int i; byte b; } u_t; u_t u, v; initial if (u == v) $display("no");',
     'comparison of a union'),
    ('typedef union { int i; event e; } u_t; u_t u;', "a union with a member of type 'event'"),
    ('typedef union { int i; byte b[4]; } u_t; u_t u;'
     'task automatic t(ref int x); x = 1; endtask initial t(u.i);', 'a ref argument'),
    ('typedef union { int i; byte b[4]; } u_t; u_t u; typedef byte b_t[4];'
     'task automatic t(ref b_t x); x[0] = 1; endtask initial t(u.b);', 'part of a union'),
    ('typedef union { int i; byte b; } u_t; int h[u_t]; initial h[\'{default: 0}] = 1;', None),
]


def run(kirimasim, work, name, source, tier):
    path = work / f'{name}.sv'
    path.write_text(source)
    return subprocess.run([kirimasim, f'--tier={tier}', str(path)], cwd=work,
                          capture_output=True, text=True, timeout=300)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', required=True)
    parser.add_argument('--seeds', type=int, default=3)
    parser.add_argument('--first', type=int, default=0)
    parser.add_argument('--steps', type=int, default=14)
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('--keep', type=Path)
    parser.add_argument('--place')
    args = parser.parse_args()
    failures = []
    places = [args.place] if args.place else PLACES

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
        place, seed = task
        design = Design(place, seed)
        source = design.source(args.steps)
        return check(f'{place.replace(" ", "_")}_{seed}', source, design.expected)

    with tempfile.TemporaryDirectory() as scratch:
        work = args.keep or Path(scratch)
        work.mkdir(parents=True, exist_ok=True)
        tasks = [(p, s) for s in range(args.first, args.first + args.seeds) for p in places]
        with ThreadPoolExecutor(args.jobs) as pool:
            for problems in pool.map(one, tasks):
                failures += problems
            fixed = [] if args.place else list(FIXED.items())
            for problems in pool.map(lambda f: check(f[0].replace(' ', '_'), *f[1]), fixed):
                failures += problems
        for k, (body, message) in enumerate([] if args.place else REFUSED):
            made = run(args.kirimasim, work, f'refused_{k}', f'module top; {body} endmodule\n',
                       'vm')
            if made.returncode != 2 or (message and message not in made.stderr):
                failures.append(f'refused {k}: exit {made.returncode}\n{made.stderr[:400]}')
    for failure in failures[:20]:
        print(failure)
    count = len(tasks) + (0 if args.place else len(FIXED) + len(REFUSED))
    print(f'{count} designs, {len(failures)} failures')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
