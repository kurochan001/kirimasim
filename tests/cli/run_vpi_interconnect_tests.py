#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Interconnect nets through the VPI, and the net that a net is simulated as.

IEEE 1800-2023 6.6.8, 37.16 (details 11 to 13, 20, 24 and 30) and 37.24: an
interconnect net has the type, the parts and the value of the net that it is
connected to, an interconnect array the elements of its declaration, and
vpiSimNet gives the one net that nets joined by ports are simulated as.
Random designs cross the shape of the declaration, the type and the net type
of what it is connected to, the way of the connection and the place of the
declaration. A model of the types here gives what each object and each part of
it, at every depth, has to say.
"""

import argparse
import concurrent.futures
import pathlib
import random
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
KINDS = {'wire': 'vpiWire', 'tri': 'vpiTri', 'wand': 'vpiWand', 'triand': 'vpiTriAnd',
         'wor': 'vpiWor', 'trior': 'vpiTriOr', 'tri0': 'vpiTri0', 'tri1': 'vpiTri1',
         'uwire': 'vpiUwire'}
FORMS = ('whole', 'shared', 'nested', 'parent', 'selected', 'slice', 'array', 'array_whole',
         'vector', 'vector_bits', 'vector_halves', 'vectors', 'two_dimensions', 'terminal',
         'instances', 'nettype')
PLACES = ('top', 'child', 'generate')


def span(bounds):
    left, right = bounds
    return range(left, right + (1 if left <= right else -1), 1 if left <= right else -1)


def spell(dims):
    return ''.join(f'[{left}:{right}]' for left, right in dims)


class Type:
    """What a net is made of: `form` and the dimensions, elements or members."""

    def __init__(self, form, dims=(), of=None, members=()):
        self.form, self.dims, self.of, self.members = form, tuple(dims), of, tuple(members)

    def width(self):
        """The bits, from the leftmost element and the first member on."""
        count = 1
        for dim in self.dims:
            count *= len(span(dim))
        if self.form in ('pack', 'array'):
            return count * self.of.width()
        if self.members:
            return sum(kind.width() for _, kind in self.members)
        return count * {'logic': 1, 'enum': 2, 'integer': 32}[self.form]

    def declare(self, name, types):
        """A declaration of `name`, and the types that it needs."""
        if self.form == 'logic':
            return f'logic {spell(self.dims)} {name}'
        if self.form == 'integer':
            return f'integer {name}'
        if self.form == 'enum':
            types.setdefault('color', 'typedef enum logic [1:0] {R, G, B, W} color;')
            return f'color {name}'
        if self.form == 'pack':
            element = self.of.declare('', types).strip()
            return f'{element} {spell(self.dims)} {name}'
        if self.form == 'array':
            return self.of.declare(name, types) + ' ' + spell(self.dims)
        body = ' '.join(kind.declare(part, types) + ';' for part, kind in self.members)
        packed = 'packed ' if self.form == 'struct' else ''
        text = f'typedef struct {packed}{{ {body} }}'
        own = next((key for key, value in types.items() if value.startswith(text + ' ')), None)
        if own is None:
            own = f's{len(types)}'
            types[own] = f'{text} {own};'
        return f'{own} {name}'

    def literal(self, bits):
        """The value of a net with these bits."""
        if self.form == 'array':
            step = len(bits) // len(span(self.dims[0]))
            inner = Type('array', self.dims[1:], self.of) if self.dims[1:] else self.of
            return "'{" + ', '.join(inner.literal(bits[k:k + step])
                                    for k in range(0, len(bits), step)) + '}'
        if self.form == 'loose':
            out, at = [], 0
            for _, kind in self.members:
                out.append(kind.literal(bits[at:at + kind.width()]))
                at += kind.width()
            return "'{" + ', '.join(out) + '}'
        if self.form == 'enum':
            return 'RGBW'[int(bits, 2)]
        return f"{len(bits)}'b{bits}"

    def parts(self):
        """The suffix, the type and the width of each part one level down."""
        if self.form in ('logic', 'pack', 'array') and self.dims:
            rest = self.dims[1:]
            inner = Type(self.form, rest, self.of) if rest or self.of is None else self.of
            return [(f'[{i}]', inner, inner.width()) for i in span(self.dims[0])]
        return [(f'.{part}', kind, kind.width()) for part, kind in self.members]

    def says(self):
        """The size, the ranges and the typespec that a net of this type gives."""
        if self.form == 'array':
            count = 1
            for dim in self.dims:
                count *= len(span(dim))
            return count, spell(self.dims), 'vpiArrayTypespec'
        if self.form == 'loose':
            return len(self.members), '', 'vpiStructTypespec'
        return (self.width(),
                {'enum': '[1:0]', 'integer': '[31:0]'}.get(self.form, spell(self.dims)),
                {'logic': 'vpiLogicTypespec', 'enum': 'vpiEnumTypespec',
                 'integer': 'vpiIntegerTypespec', 'pack': 'vpiPackedArrayTypespec',
                 'struct': 'vpiStructTypespec'}[self.form])


def net_lines(depth, name, kind, net_type, sim, bits, own=None):
    """An interconnect net that is one with a net of this type. `own` is what
    the whole is simulated as where the parts have another."""
    size, ranges, spec = kind.says()
    shown = '-' if kind.form in ('array', 'loose') else bits
    lines = [f'{depth} {name} vpiInterconnectNet size={size} vpiInterconnect/{net_type} '
             f'ranges={ranges} type={spec} sim={own or sim} value={shown}']
    at = 0
    for suffix, inner, width in kind.parts():
        lines += net_lines(depth + 1, name + suffix, inner, net_type, sim + suffix,
                           bits[at:at + width])
        at += width
    return lines


def array_line(depth, name, size, packed, net_type, ranges, sim):
    return (f'{depth} {name} vpiInterconnectArray size={size} packed={packed} '
            f'vpiInterconnect/{net_type} ranges={ranges} type=- sim={sim} value=-')


SCALAR = Type('logic')


def draw_dim(draw, least=1, most=4):
    count = draw.randint(least, most)
    low = draw.choice((0, 0, 1, 2, -1))
    return (low, low + count - 1) if draw.random() < 0.5 else (low + count - 1, low)


def draw_type(draw, depth=2, unpacked=True):
    forms = ['scalar', 'vector', 'vector', 'matrix', 'enum']
    if depth > 0:
        forms += ['struct', 'struct', 'pack']
        if unpacked:
            forms += ['array', 'array', 'loose', 'loose', 'integer']
    form = draw.choice(forms)
    if form == 'scalar':
        return SCALAR
    if form == 'vector':
        return Type('logic', [draw_dim(draw, 2, 5)])
    if form == 'matrix':
        return Type('logic', [draw_dim(draw, 2, 3), draw_dim(draw, 2, 3)])
    if form in ('enum', 'integer'):
        return Type(form)
    if form == 'struct':
        return Type('struct', members=[(name, draw_type(draw, depth - 1, False))
                                       for name in 'abc'[:draw.randint(2, 3)]])
    if form == 'pack':
        inner = draw.choice((Type('enum'), Type('struct', members=[
            ('a', Type('logic', [draw_dim(draw, 2, 3)])), ('b', SCALAR)])))
        return Type('pack', [draw_dim(draw, 2, 3)], inner)
    if form == 'loose':
        return Type('loose', members=[(name, draw_type(draw, depth - 1))
                                      for name in 'abc'[:draw.randint(2, 3)]])
    inner = draw_type(draw, depth - 1)
    while inner.form == 'array':
        inner = draw_type(draw, depth - 1)
    return Type('array', [draw_dim(draw, 1, 3) for _ in range(draw.choice((1, 1, 2)))], inner)


class Design:
    def __init__(self, seed):
        draw = self.draw = random.Random(seed)
        self.types, self.modules, self.body, self.names = {}, [], [], []
        self.nettypes = []
        self.expected, self.nets, self.arrays, self.typed = [], 0, 0, 0
        self.place = draw.choice(PLACES)
        self.scope = {'top': 't.', 'child': 't.c.', 'generate': 't.g.'}[self.place]
        self.forms = draw.sample(FORMS, 4)
        for number, form in enumerate(self.forms):
            getattr(self, form)(f'n{number}')

    def driver(self, name, kind, net=None, port='p'):
        """A module that drives its port, the bits and the net type."""
        net = net or self.draw.choice(tuple(KINDS))
        bits = ''.join(self.draw.choice('01') for _ in range(kind.width()))
        drives = self.draw.random() < 0.8
        text = f'  assign {port} = {kind.literal(bits)};\n' if drives else ''
        if not drives:
            bits = {'tri0': '0', 'tri1': '1'}.get(net, 'z') * kind.width()
        # An inout port of a uwire has two drivers (6.6.2).
        ways = ('output' if drives else 'input',) + (('inout',) if net != 'uwire' else ())
        way = self.draw.choice(ways)
        self.modules.append(f'module {name}({way} {net} {kind.declare(port, self.types)});\n'
                            f'{text}endmodule\n')
        return bits, KINDS[net]

    def show(self, name, lines):
        self.names.append(self.scope + name)
        self.expected += lines

    def declare(self, text, array=False):
        self.body.append(f'  interconnect {text};')
        if array:
            self.arrays += 1
        else:
            self.nets += 1

    def whole(self, n):
        kind = draw_type(self.draw)
        bits, net = self.driver(f'm_{n}', kind)
        self.declare(n)
        self.body.append(f'  m_{n} u_{n}({n});')
        self.show(n, net_lines(0, self.scope + n, kind, net, f'{self.scope}u_{n}.p', bits))

    def shared(self, n):
        kind = draw_type(self.draw)
        bits, net = self.driver(f'm_{n}', kind, self.draw.choice(('wire', 'tri', 'wand', 'wor')))
        self.declare(n)
        self.body.append(f'  m_{n} u_{n}({n}), v_{n}({n});')
        self.show(n, net_lines(0, self.scope + n, kind, net, f'{self.scope}u_{n}.p', bits))

    def nested(self, n):
        kind = draw_type(self.draw)
        bits, net = self.driver(f'm_{n}', kind)
        self.modules.append(f'module w_{n}(inout interconnect link);\n  m_{n} u(link);\nendmodule\n')
        self.declare(n)
        self.body.append(f'  w_{n} u_{n}({n});')
        sim = f'{self.scope}u_{n}.u.p'
        self.show(n, net_lines(0, self.scope + n, kind, net, sim, bits))
        self.show(f'u_{n}.link', net_lines(0, f'{self.scope}u_{n}.link', kind, net, sim, bits))

    def source(self, n, kind):
        """A net with a type in the scope of the declarations."""
        net = self.draw.choice(tuple(KINDS))
        bits = ''.join(self.draw.choice('01') for _ in range(kind.width()))
        self.body.append(f'  {net} {kind.declare("y_" + n, self.types)};')
        self.body.append(f'  assign y_{n} = {kind.literal(bits)};')
        self.typed += kind.form == 'array'
        self.modules.append(f'module w_{n}(inout interconnect link);\nendmodule\n')
        return bits, KINDS[net]

    def parent(self, n):
        kind = draw_type(self.draw)
        bits, net = self.source(n, kind)
        self.body.append(f'  w_{n} u_{n}(y_{n});')
        self.show(f'u_{n}.link', net_lines(0, f'{self.scope}u_{n}.link', kind, net,
                                           f'{self.scope}y_{n}', bits))

    def selected(self, n):
        kind = whole = draw_type(self.draw)
        while not kind.parts():
            kind = whole = draw_type(self.draw)
        bits, net = self.source(n, whole)
        path = f'y_{n}'
        while kind.parts() and (kind is whole or self.draw.random() < 0.5):
            parts = kind.parts()
            chosen = self.draw.randrange(len(parts))
            start = sum(width for _, _, width in parts[:chosen])
            suffix, kind, width = parts[chosen]
            path, bits = path + suffix, bits[start:start + width]
        self.body.append(f'  w_{n} u_{n}({path});')
        self.show(f'u_{n}.link', net_lines(0, f'{self.scope}u_{n}.link', kind, net,
                                           self.scope + path, bits))

    def slice(self, n):
        """No one object is a part-select: the interconnect net is what is
        simulated, and its bits are those of the vector."""
        left, right = self.draw.choice(((7, 0), (0, 6), (9, 3)))
        bits, net = self.source(n, Type('logic', [(left, right)]))
        order = list(span((left, right)))
        first = self.draw.randrange(1, 4)
        part = (order[first], order[first + 2])
        self.body.append(f'  w_{n} u_{n}(y_{n}{spell([part])});')
        name = f'{self.scope}u_{n}.link'
        self.show(f'u_{n}.link', net_lines(0, name, Type('logic', [part]), net,
                                           f'{self.scope}y_{n}', bits[first:first + 3], name))

    def array(self, n):
        dim = draw_dim(self.draw, 2, 3)
        self.declare(f'{n} {spell([dim])}', True)
        name = self.scope + n
        lines = [array_line(0, name, len(span(dim)), 0, 'vpiInterconnect', spell([dim]), '-')]
        for k, i in enumerate(span(dim)):
            kind = draw_type(self.draw, 1)
            bits, net = self.driver(f'm_{n}_{k}', kind)
            self.body.append(f'  m_{n}_{k} u_{n}_{k}({n}[{i}]);')
            lines += net_lines(1, f'{name}[{i}]', kind, net, f'{self.scope}u_{n}_{k}.p', bits)
        self.show(n, lines)

    def array_whole(self, n):
        """An interconnect array on a port that is an array: element k of the
        one is element k of the other from the left (23.3.3.6)."""
        inner = draw_type(self.draw, 1)
        while inner.form == 'array':
            inner = draw_type(self.draw, 1)
        count = self.draw.randint(2, 3)
        dim, other = draw_dim(self.draw, count, count), draw_dim(self.draw, count, count)
        bits, net = self.driver(f'm_{n}', Type('array', [other], inner))
        self.declare(f'{n} {spell([dim])}', True)
        self.body.append(f'  m_{n} u_{n}({n});')
        name, sim = self.scope + n, f'{self.scope}u_{n}.p'
        lines = [array_line(0, name, count, 0, net, spell([dim]), sim)]
        step = inner.width()
        for k, (i, j) in enumerate(zip(span(dim), span(other))):
            lines += net_lines(1, f'{name}[{i}]', inner, net, f'{sim}[{j}]',
                               bits[k * step:(k + 1) * step])
        self.show(n, lines)

    def bit_lines(self, depth, name, dim, bits):
        return [net_lines(depth, f'{name}[{i}]', SCALAR, net, sim, bit)[0]
                for i, (bit, net, sim) in zip(span(dim), bits)]

    def vector(self, n):
        dim = draw_dim(self.draw, 2, 4)
        other = draw_dim(self.draw, len(span(dim)), len(span(dim)))
        bits, net = self.driver(f'm_{n}', Type('logic', [other]))
        self.declare(f'{spell([dim])} {n}', True)
        self.body.append(f'  m_{n} u_{n}({n});')
        name, sim = self.scope + n, f'{self.scope}u_{n}.p'
        self.show(n, [array_line(0, name, len(bits), 1, net, spell([dim]), sim)] +
                  self.bit_lines(1, name, dim, [(bit, net, f'{sim}[{j}]')
                                                for bit, j in zip(bits, span(other))]))

    def vector_bits(self, n):
        dim = draw_dim(self.draw, 2, 4)
        self.declare(f'{spell([dim])} {n}', True)
        name, found = self.scope + n, []
        for k, i in enumerate(span(dim)):
            bit, net = self.driver(f'm_{n}_{k}', SCALAR)
            self.body.append(f'  m_{n}_{k} u_{n}_{k}({n}[{i}]);')
            found.append((bit, net, f'{self.scope}u_{n}_{k}.p'))
        self.show(n, [array_line(0, name, len(found), 1, 'vpiInterconnect', spell([dim]), '-')] +
                  self.bit_lines(1, name, dim, found))

    def vector_halves(self, n):
        dim = draw_dim(self.draw, 4, 4)
        order = list(span(dim))
        self.declare(f'{spell([dim])} {n}', True)
        found = []
        for k in (0, 1):
            bits, net = self.driver(f'm_{n}_{k}', Type('logic', [(1, 0)]))
            self.body.append(f'  m_{n}_{k} u_{n}_{k}({n}[{order[2 * k]}:{order[2 * k + 1]}]);')
            found += [(bits[j], net, f'{self.scope}u_{n}_{k}.p[{1 - j}]') for j in (0, 1)]
        name = self.scope + n
        self.show(n, [array_line(0, name, 4, 1, 'vpiInterconnect', spell([dim]), '-')] +
                  self.bit_lines(1, name, dim, found))

    def vectors(self, n):
        """An array of vectors, each on a port."""
        outer, dim = draw_dim(self.draw, 2, 2), draw_dim(self.draw, 2, 3)
        self.declare(f'{spell([dim])} {n} {spell([outer])}', True)
        name = self.scope + n
        lines = [array_line(0, name, 2, 0, 'vpiInterconnect', spell([outer]), '-')]
        for k, i in enumerate(span(outer)):
            other = draw_dim(self.draw, len(span(dim)), len(span(dim)))
            bits, net = self.driver(f'm_{n}_{k}', Type('logic', [other]))
            self.body.append(f'  m_{n}_{k} u_{n}_{k}({n}[{i}]);')
            sim = f'{self.scope}u_{n}_{k}.p'
            lines.append(array_line(1, f'{name}[{i}]', len(bits), 1, net, spell([dim]), sim))
            lines += self.bit_lines(2, f'{name}[{i}]', dim,
                                    [(bit, net, f'{sim}[{j}]')
                                     for bit, j in zip(bits, span(other))])
        self.show(n, lines)

    def two_dimensions(self, n):
        outer, inner = draw_dim(self.draw, 2, 2), draw_dim(self.draw, 2, 2)
        self.declare(f'{n} {spell([outer, inner])}', True)
        name = self.scope + n
        lines = [array_line(0, name, 4, 0, 'vpiInterconnect', spell([outer, inner]), '-')]
        for k, i in enumerate(span(outer)):
            lines.append(array_line(1, f'{name}[{i}]', 2, 0, 'vpiInterconnect', spell([inner]),
                                    '-'))
            for l, j in enumerate(span(inner)):
                kind = draw_type(self.draw, 1)
                bits, net = self.driver(f'm_{n}_{k}{l}', kind)
                self.body.append(f'  m_{n}_{k}{l} u_{n}_{k}{l}({n}[{i}][{j}]);')
                lines += net_lines(2, f'{name}[{i}][{j}]', kind, net,
                                   f'{self.scope}u_{n}_{k}{l}.p', bits)
        self.show(n, lines)

    def terminal(self, n):
        """28.3.6 and 23.3.3.7.2: a wire of its own."""
        bit = self.draw.choice('01')
        self.declare(n)
        self.body.append(f"  buf ({n}, 1'b{bit});")
        name = self.scope + n
        self.show(n, net_lines(0, name, SCALAR, 'vpiWire', name, bit))

    def instances(self, n):
        """23.3.3.5: each of an array of instances takes one bit."""
        dim = draw_dim(self.draw, 2, 3)
        order = draw_dim(self.draw, len(span(dim)), len(span(dim)))
        bit, net = self.driver(f'm_{n}', SCALAR)
        self.declare(f'{spell([dim])} {n}', True)
        self.body.append(f'  m_{n} u_{n} {spell([order])} ({n});')
        name = self.scope + n
        self.show(n, [array_line(0, name, len(span(dim)), 1, 'vpiInterconnect', spell([dim]),
                                 '-')] +
                  self.bit_lines(1, name, dim, [(bit, net, f'{self.scope}u_{n}[{j}].p')
                                                for j in span(order)]))

    def nettype(self, n):
        """23.3.3.7.1: the merged net has the nettype, and a part of it is a
        part of a net of a nettype (37.16, detail 11)."""
        kind = self.draw.choice((None, SCALAR, Type('logic', [draw_dim(self.draw, 2, 4)]),
                                 Type('enum'), Type('struct', members=[
                                     ('a', Type('logic', [(1, 0)])), ('b', SCALAR)])))
        name, sim = self.scope + n, f'{self.scope}u_{n}.p'
        self.declare(n)
        self.body.append(f'  m_{n} u_{n}({n});')
        if kind is None:
            number = self.draw.randrange(100)
            self.nettypes.append(f'nettype real r_{n};')
            value, bits = f'{number}.0', f'{number:064b}'
            lines = [f'0 {name} vpiInterconnectNet size=64 vpiInterconnect/vpiNettypeNet '
                     f'ranges= type=vpiRealTypespec sim={sim} value={bits}']
        else:
            bits = ''.join(self.draw.choice('01') for _ in range(kind.width()))
            value = kind.literal(bits)
            self.nettypes.append(f'nettype {kind.declare("r_" + n, self.types)};')
            lines = net_lines(0, name, kind, 'vpiNettypeNet', sim, bits)
            lines[1:] = [line.replace('/vpiNettypeNet ', '/vpiNettypeNetSelect ')
                         for line in lines[1:]]
        self.modules.append(f'module m_{n}(output r_{n} p);\n  assign p = {value};\n'
                            'endmodule\n')
        self.show(n, lines)

    def text(self):
        inside = '\n'.join(self.body) + '\n'
        asks = ''.join(f'    $nets("{name}");\n' for name in self.names)
        body = {'top': inside, 'child': '  body c();\n',
                'generate': f'  if (1) begin : g\n{inside}  end\n'}[self.place]
        wrapped = f'module body;\n{inside}endmodule\n' if self.place == 'child' else ''
        # The types come first, from what needs none to what needs them.
        source = '\n'.join([*self.types.values(), *self.nettypes]) + '\n'
        source += ''.join(self.modules) + wrapped
        source += f'module t;\n{body}  initial #1 begin\n{asks}'
        expected = list(self.expected)
        if self.place == 'top':
            source += '    $count;\n'
            expected.append(f'count {self.nets} {self.arrays} {self.typed}')
        return source + '  end\nendmodule\n', '\n'.join(expected) + '\n'


# A force through an interconnect net reaches the net that is simulated, and a
# value-change callback on the one tells of the other. A net that nothing is
# connected to has no type, no size and no value.
FIXED = {
    'open': ('''module m(inout wire p);
endmodule
module t;
  interconnect n; interconnect a [0:1]; interconnect [1:0] v;
  m x(a[1]), y(v[1]);
  initial $nets("t.n", "t.a", "t.v");
endmodule
''', '''0 t.n vpiInterconnectNet size=0 vpiInterconnect/vpiInterconnect ranges= type=- sim=- value=-
0 t.a vpiInterconnectArray size=2 packed=0 vpiInterconnect/vpiInterconnect ranges=[0:1] type=- sim=- value=-
1 t.a[0] vpiInterconnectNet size=0 vpiInterconnect/vpiInterconnect ranges= type=- sim=- value=-
1 t.a[1] vpiInterconnectNet size=1 vpiInterconnect/vpiWire ranges= type=vpiLogicTypespec sim=t.x.p value=z
0 t.v vpiInterconnectArray size=2 packed=1 vpiInterconnect/vpiInterconnect ranges=[1:0] type=- sim=- value=-
1 t.v[1] vpiInterconnectNet size=1 vpiInterconnect/vpiWire ranges= type=vpiLogicTypespec sim=t.y.p value=z
1 t.v[0] vpiInterconnectNet size=1 vpiInterconnect/vpiInterconnect ranges= type=vpiLogicTypespec sim=- value=-
'''),
    # An array whose elements are those of a net array in another order, or of
    # two arrays, is one with no net. One that is a part of an array for which
    # there is no object is itself what is simulated. The module j joins what
    # its two ports are connected to (23.2.2.1).
    'crossed': ('''module j(.x(n), .y(n));
  inout interconnect n;
endmodule
module t;
  wire [1:0] y [0:1], z [0:2];
  interconnect a [0:1], b [0:1], c [1:0], d [0:1];
  j a0(a[0], y[1]), a1(a[1], y[0]), b0(b[0], y[0]), b1(b[1], z[1]);
  j c0(c[1], y[0]), c1(c[0], y[1]), d0(d[0], z[0]), d1(d[1], z[1]);
  initial $sims("t.a", "t.a[0]", "t.b", "t.b[1]", "t.c", "t.c[0]", "t.d", "t.d[1]");
endmodule
''', '''t.a vpiInterconnect -
t.a[0] vpiWire t.y[1]
t.b vpiInterconnect -
t.b[1] vpiWire t.z[1]
t.c vpiWire t.y
t.c[0] vpiWire t.y[1]
t.d vpiWire t.d
t.d[1] vpiWire t.z[1]
'''),
    # Elements and bits that are apart: an array with an element that is
    # connected to nothing, the first elements of a longer array of
    # structures, and bits of one net in another order or with others between.
    'apart': ('''module j(.x(n), .y(n));
  inout interconnect n;
endmodule
module k(inout interconnect [1:0] p);
endmodule
module t;
  typedef struct { logic a; logic [1:0] b; } pair;
  wire [1:0] y [0:1]; wire pair s [0:2]; wire [2:0] w; logic x;
  interconnect e [0:1][0:1], f [0:1]; interconnect [2:0] v;
  j e0(e[0][0], y[0]), e1(e[1][0], y[1]);
  j f0(f[0], s[0]), f1(f[1], s[1]);
  j v0(v[0], w[0]), v2(v[2], w[1]);
  k k0({w[0], w[2]}), k1({w[0], w[1]});
  assign w = 3\'b001;
  initial #1 begin
    $sims("t.e[0]", "t.e[0][0]", "t.f", "t.f[1]", "t.v", "t.v[2]", "t.x");
    $nets("t.k0.p", "t.k1.p");
  end
endmodule
''', '''t.e[0] vpiInterconnect -
t.e[0][0] vpiWire t.y[0]
t.f vpiInterconnect -
t.f[1] vpiWire t.s[1]
t.v vpiInterconnect -
t.v[2] vpiWire t.w[1]
t.x refused
0 t.k0.p vpiInterconnectArray size=2 packed=1 vpiInterconnect/vpiInterconnect ranges=[1:0] type=- sim=- value=-
1 t.k0.p[1] vpiInterconnectNet size=1 vpiInterconnect/vpiWire ranges= type=vpiLogicTypespec sim=t.w[0] value=1
1 t.k0.p[0] vpiInterconnectNet size=1 vpiInterconnect/vpiWire ranges= type=vpiLogicTypespec sim=t.w[2] value=0
0 t.k1.p vpiInterconnectArray size=2 packed=1 vpiInterconnect/vpiInterconnect ranges=[1:0] type=- sim=- value=-
1 t.k1.p[1] vpiInterconnectNet size=1 vpiInterconnect/vpiWire ranges= type=vpiLogicTypespec sim=t.w[0] value=1
1 t.k1.p[0] vpiInterconnectNet size=1 vpiInterconnect/vpiWire ranges= type=vpiLogicTypespec sim=t.w[1] value=0
'''),
    # Nets of several types that one interconnect net connects: it has the
    # type of the first.
    'first': ('''module j(.x(n), .y(n));
  inout interconnect n;
endmodule
module t;
  typedef struct packed { logic a; logic b; } both;
  wire both q; wire [1:0] l; interconnect n, m;
  j n0(n, q), n1(n, l);
  initial $nets("t.n");
endmodule
''', '''0 t.n vpiInterconnectNet size=2 vpiInterconnect/vpiWire ranges= type=vpiStructTypespec sim=t.q value=zz
1 t.n.a vpiInterconnectNet size=1 vpiInterconnect/vpiWire ranges= type=vpiLogicTypespec sim=t.q.a value=z
1 t.n.b vpiInterconnectNet size=1 vpiInterconnect/vpiWire ranges= type=vpiLogicTypespec sim=t.q.b value=z
'''),
    # What drives and loads a net is found through the ports that join it
    # (37.16, details 4, 17 and 22). An application of 1364-2005 knows nets and
    # net arrays alone.
    'relations': ('''module m(output wire [1:0] p);
  assign p = 2'b10;
endmodule
module r(input interconnect i);
  s x(i);
endmodule
module s(input wire [1:0] q);
  wire k = q[0];
endmodule
module t;
  interconnect n; interconnect [1:0] v; interconnect a [0:1];
  m a0(n);
  r b(n);
  m c(v);
  buf (v[0], 1'b1);
  m e [0:1](a);
  initial begin
    $joined("t.n", "t.b.i", "t.v[0]");
    $editions("t.n"); $editions("t.v"); $editions("t.v[1]"); $editions("t.a");
  end
endmodule
''', '''t.n: driver vpiContAssign at 2
t.n: load vpiContAssign at 8
t.n: instance port vpiPort p
t.n: instance port vpiPort i
t.b.i: driver vpiContAssign at 2
t.b.i: load vpiContAssign at 8
t.b.i: local driver vpiPort i
t.b.i: port vpiPort i
t.b.i: instance port vpiPort q
t.v[0]: driver vpiPrimTerm at 15
t.v[0]: driver vpiContAssignBit at 2
t.v[0]: local driver vpiPrimTerm at 15
t.v[0]: instance port vpiPortBit at 1
t.n 36 533
t.v 36 534
t.v[1] 36 533
t.a 114 534
'''),
    # Nets with types that ports join are one (23.3.3.7), and the net of a
    # nettype is that of the nettype (6.6.7). A port on a part of a net has a
    # net of its own in kirimasim.
    'typed': ('''nettype real level;
module m(inout wire [3:0] p);
  assign p = 4'b0110;
endmodule
module w(inout wire [3:0] q);
  m u(q);
endmodule
module d(output level p);
  assign p = 0.5;
endmodule
module t;
  wire [3:0] a; wire [7:0] b; wire c [0:1];
  interconnect n;
  w x(a), y(b[6:3]);
  d z(n);
  assign c = \'{1\'b1, 1\'b0};
  initial #1 begin
    $sims("t.a", "t.x.q", "t.x.u.p", "t.x.u.p[2]", "t.b", "t.y.q", "t.y.u.p", "t.y.u.p[2]");
    $sims("t.c", "t.c[1]", "t.n", "t.z.p");
  end
endmodule
''', '''t.a vpiWire t.a
t.x.q vpiWire t.a
t.x.u.p vpiWire t.a
t.x.u.p[2] vpiWire t.a[2]
t.b vpiWire t.b
t.y.q vpiWire t.y.q
t.y.u.p vpiWire t.y.q
t.y.u.p[2] vpiWire t.y.q[2]
t.c vpiWire t.c
t.c[1] vpiWire t.c[1]
t.n vpiNettypeNet t.z.p
t.z.p vpiNettypeNet t.z.p
'''),
    'writes': ('''module m(inout wire [3:0] p);
  assign p = 4'b0110;
endmodule
module t;
  interconnect n; interconnect [3:0] v;
  m a(n), b(v);
  initial begin
    #1 $watch("t.n"); $watch("t.v[3]");
    $force("t.n", 9); $force("t.v[3]", 1);
    #1 $display("%b %b", a.p, b.p);
    $force("t.v", 1);
    #1 $free("t.n"); $free("t.v[3]");
    #1 $display("%b %b", a.p, b.p);
  end
endmodule
''', '''t.n is 1001
t.v[3] is 1
1001 1110
refused t.v
t.n is 0110
t.v[3] is 0
0110 0110
'''),
}


def run(executable, library, seed, tier):
    source, expected = FIXED[seed] if seed in FIXED else Design(seed).text()
    with tempfile.TemporaryDirectory(prefix='vpi_interconnect_') as where:
        path = pathlib.Path(where) / 't.sv'
        path.write_text(source)
        result = subprocess.run([executable, f'--vpi={library}', f'--tier={tier}', str(path)],
                                capture_output=True, text=True, cwd=where, timeout=300,
                                check=False)
    if result.returncode == 0 and result.stdout == expected:
        return None
    want, got = expected.splitlines(), result.stdout.splitlines()
    first = next((k for k, pair in enumerate(zip(want, got)) if pair[0] != pair[1]),
                 min(len(want), len(got)))
    return (f'design {seed}, {tier}: exit code {result.returncode}\n{result.stderr[-1500:]}\n'
            f'{source}--- line {first}, expected\n' + '\n'.join(want[first:first + 3]) +
            '\n--- got\n' + '\n'.join(got[first:first + 3]))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', required=True)
    parser.add_argument('--cc', required=True)
    parser.add_argument('--first', type=int, default=0)
    parser.add_argument('--count', type=int, default=200)
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('--verbose', action='store_true')
    args = parser.parse_args()
    executable = str(pathlib.Path(args.kirimasim).resolve())
    with tempfile.TemporaryDirectory(prefix='vpi_interconnect_') as where:
        library = pathlib.Path(where) / 'interconnects.vpi'
        flags = (['-dynamiclib', '-Wl,-undefined,dynamic_lookup'] if sys.platform == 'darwin'
                 else ['-shared'])
        subprocess.run([args.cc, '-std=c11', '-fPIC', '-Wall', '-Wextra', '-Werror',
                        f'-I{ROOT / "src/kernel/include"}',
                        str(ROOT / 'tests/probes/vpi/interconnects.c'), *flags, '-o',
                        str(library)], check=True)
        # Every design runs in the interpreter, one of ten in generated code.
        work = [(seed, tier) for seed in range(args.first, args.first + args.count)
                for tier in (('vm', 'native') if seed % 10 == 0 else ('vm',))]
        work += [(name, tier) for name in FIXED for tier in ('vm', 'native')]
        with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
            results = list(pool.map(lambda item: run(executable, library, *item), work))
    failures = [result for result in results if result is not None]
    for failure in failures if args.verbose else failures[:3]:
        print(failure, file=sys.stderr)
    print(f'{len(work)} runs, {len(failures)} failures')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
