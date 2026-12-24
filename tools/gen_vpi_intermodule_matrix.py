#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The matrix of paths between modules of VPI (VPI_SPEC.md, "Paths between
modules"; IEEE 1800-2023 37.37, 38.10, 38.22, 38.32).

- which paths there are: designs of three levels made at random (fixed seeds),
  whose ports are inputs, outputs and inouts, nets, variables and arrays of
  nets, connected with whole objects, selects and concatenations. The
  application asks for the path between every two ports and every two bits.
  What it must find is computed here, as what can be reached in a graph whose
  nodes are bits and whose edges are ports; designs written by hand add what a
  design made at random does not have.
- their delays: the shapes of a net with loads x an INTERCONNECT of
  $sdf_annotate or vpi_put_delays. Both give the waveform that
  tools/module_path_reference.py computes, and the delays read afterwards are
  those of tools/sdf_reference.py.
- the types of ports, and the calls that fail.

tests/probes/vpi/intermodule.c asks a design."""
import random
import re

import gen_sdf_matrix as sdf

OPTION = '--vpi-path-delays'


# --- Which paths there are -------------------------------------------------

class Port:
    def __init__(self, name, direction, variable, width, up=False, elements=0, up_elements=False):
        self.name, self.direction, self.variable = name, direction, variable
        self.width, self.up, self.elements = width, up, elements
        self.up_elements = up_elements

    def index(self, bit):
        """The declared index of a bit counted from the least significant."""
        return self.width - 1 - bit if self.up else bit

    def element(self, place):
        """The declared index of an element counted from the left."""
        return place if self.up_elements else self.elements - 1 - place

    def shape(self):
        w = self.width - 1
        packed = '' if self.width == 1 else f'[0:{w}] ' if self.up else f'[{w}:0] '
        e = self.elements - 1
        return packed, '' if not self.elements else f' [0:{e}]' if self.up_elements else f' [{e}:0]'

    def declaration(self):
        packed, unpacked = self.shape()
        kind = 'logic' if self.variable else 'wire'
        if self.direction is None:
            return f'  {kind} {packed}{self.name}{unpacked};\n'
        kind = 'var logic' if self.variable else 'wire'
        return f'{self.direction} {kind} {packed}{self.name}{unpacked}'


class Module:
    """A module: its ports, its own nets and variables, and its instances, each
    with a connection for every port: pieces (object, element or None, highest
    bit, lowest bit) from the most significant, a whole array, an expression
    or nothing."""

    def __init__(self, name):
        self.name, self.ports, self.objects, self.instances = name, [], [], []

    def source(self):
        text = f'module {self.name}(' + ', '.join(p.declaration() for p in self.ports) + ');\n'
        text += ''.join(o.declaration() for o in self.objects)
        for instance, module, connections in self.instances:
            text += f'  {module.name} {instance}(' + ', '.join(
                f'.{port.name}({self.expression(pieces)})'
                for port, pieces in zip(module.ports, connections)) + ');\n'
        return text + 'endmodule\n'

    @staticmethod
    def expression(pieces):
        if not isinstance(pieces, list):
            return pieces
        parts = []
        for o, element, high, low in pieces:
            text = o.name + (f'[{o.element(element)}]' if element is not None else '')
            if high is not None and (high, low) != (o.width - 1, 0):
                text += f'[{o.index(high)}]' if high == low else f'[{o.index(high)}:{o.index(low)}]'
            parts.append(text)
        return parts[0] if len(parts) == 1 else '{' + ', '.join(parts) + '}'


def pick(rng, objects, width):
    """Pieces of so many bits of these objects, from the most significant."""
    pieces = []
    while width:
        o = rng.choice(objects)
        size = min(o.width, width) if rng.random() < .7 else rng.randint(1, min(o.width, width))
        low = rng.randint(0, o.width - size)
        pieces.append((o, rng.randrange(o.elements) if o.elements else None, low + size - 1, low))
        width -= size
    return pieces


def connect(rng, module, port, driven):
    """What a port of an instance in `module` is connected to."""
    scope = module.ports + module.objects
    if port.elements:
        same = [o for o in scope if (o.elements, o.width) == (port.elements, port.width) and
                (port.direction == 'input' or not o.variable and o.direction != 'input')]
        return [(rng.choice(same), None, None, None)] if same else ''
    if rng.random() < .08:
        return ''
    nets = [o for o in scope if not o.variable and o.direction != 'input']
    if port.direction == 'input':
        if rng.random() < .08:
            return f"~{{{Module.expression(pick(rng, scope, port.width))}}}"
        return pick(rng, scope, port.width)
    if port.direction == 'output':
        free = [o for o in scope if o.variable and o.direction != 'input' and not o.elements and
                o.width == port.width and o not in driven]
        if free and rng.random() < .4:
            driven.append(free[0])
            return [(free[0], None, port.width - 1, 0)]
    return pick(rng, nets, port.width) if nets else ''


def random_ports(rng, count, arrays):
    ports = []
    for i in range(count):
        direction = rng.choice(('input', 'input', 'output', 'output', 'inout'))
        elements = rng.choice((2, 3)) if arrays and rng.random() < .25 else 0
        variable = direction != 'inout' and not elements and rng.random() < .3
        ports.append(Port(f'p{i}', direction, variable, rng.choice((1, 1, 2, 2, 4)),
                          rng.random() < .3, elements, rng.random() < .5))
    return ports


def random_design(seed):
    rng = random.Random(seed)
    arrays = seed % 3 == 0
    modules, below = [], []
    for level, sizes in enumerate(((3, (1, 3)), (2, (2, 4)), (1, (0, 0)))):
        made = []
        for k in range(sizes[0]):
            m = Module('top' if level == 2 else f'm{level}{k}')
            m.ports = random_ports(rng, rng.randint(*sizes[1]), arrays)
            if level:
                m.objects = [Port(f'n{i}', None, i > 1 and rng.random() < .4,
                                  rng.choice((1, 2, 4, 4)), rng.random() < .3) for i in range(4)]
                if arrays:
                    m.objects.append(Port('a', None, False, rng.choice((1, 2, 4)),
                                          rng.random() < .3, rng.choice((2, 3)),
                                          rng.random() < .5))
                driven = []
                for i in range(rng.randint(2, 4)):
                    child = rng.choice(below if rng.random() < .7 else modules)
                    m.instances.append((f'i{i}', child, [connect(rng, m, p, driven)
                                                         for p in child.ports]))
            made.append(m)
        modules += made
        below = made
    return modules


def reachable(top):
    """The ports of a design, and the paths between them and between their
    bits. A value goes through a port in its direction; where both sides are
    nets they are one net (23.3.3.7)."""
    ports, edges = [], {}

    def bits(path, port, pieces):
        """[(outside, inside)] of each bit of a port of the instance `path`."""
        outer = path.rpartition('.')[0]
        inside = [(path, port.name, e, b) for e in range(port.elements or 1)
                  for b in range(port.width)]
        outside = [None] * len(inside)
        if isinstance(pieces, list) and port.elements:
            o = pieces[0][0]
            outside = [(outer, o.name, e, b) for e in range(o.elements) for b in range(o.width)]
        elif isinstance(pieces, list):
            outside = [(outer, o.name, element or 0, b) for o, element, high, low in
                       reversed(pieces) for b in range(low, high + 1)]
        nets = isinstance(pieces, list) and not port.variable
        for k, (out, inner) in enumerate(zip(outside, inside)):
            if out is None:
                continue
            place = k if port.elements else None
            piece = pieces[0] if place is not None else next(
                p for p in pieces if (outer, p[0].name) == out[:2])
            one_net = nets and not piece[0].variable
            if port.direction != 'output' or one_net:
                edges.setdefault(out, []).append(inner)
            if port.direction != 'input' or one_net:
                edges.setdefault(inner, []).append(out)
        return list(zip(outside, inside))

    def walk(path, module):
        for instance, child, connections in module.instances:
            inner = f'{path}.{instance}'
            for port, pieces in zip(child.ports, connections):
                ports.append((inner, port, bits(inner, port, pieces)))
            walk(inner, child)

    walk('top', top)

    def reach(starts):
        seen, todo = set(starts), [s for s in starts if s]
        while todo:
            for other in edges.get(todo.pop(), ()):
                if other not in seen:
                    seen.add(other)
                    todo.append(other)
        return seen

    lines, refused = [], 0
    for where, p, sides in ports:
        seen = [reach(side) for side in sides]
        for load, q, others in ports:
            if p.direction == 'input' or q.direction == 'output' or p.width != q.width or \
                    p.elements or q.elements:
                # The size of an array port is that of all its elements.
                refused += 1
            elif (where, p) != (load, q) and all(
                    any(side in seen[k] for side in others[k] if side) for k in range(p.width)):
                lines.append(f'{where}.{p.name} -> {load}.{q.name}')
            if p.direction == 'input' or q.direction == 'output' or p.elements or q.elements or \
                    (where, p) == (load, q):
                continue

            def bit(port, k):
                return '' if port.width == 1 else f'[{port.index(k)}]'
            lines += [f'bit {where}.{p.name}{bit(p, a)} -> {load}.{q.name}{bit(q, b)}'
                      for a in range(p.width) for b in range(q.width)
                      if any(side in seen[a] for side in others[b] if side)]
    return sorted(lines) + [f'refused {refused}']


def random_cases():
    for seed in range(60):
        modules = random_design(seed)
        yield (f'random_{seed}',
               ''.join(m.source() for m in modules[:-1]) +
               modules[-1].source().replace('endmodule\n', '  initial #1 $paths;\nendmodule\n'),
               reachable(modules[-1]), ())


LEAVES = '''\
module put #(W = 1)(output wire [W-1:0] o);
  assign o = '0;
endmodule
module get #(W = 1)(input wire [W-1:0] i);
endmodule
module both #(W = 1)(inout wire [W-1:0] io);
endmodule
'''


def path(a, b, width=1):
    """The lines of a path between ports, whose ranges are [width-1:0]."""
    return [f'{a} -> {b}'] + [f'bit {a}{bit} -> {b}{bit}' for bit in
                              ([''] if width == 1 else [f'[{k}]' for k in range(width)])]


def existence_cases():
    """Modules, the lines of the top, the paths, and the ports: 'p.o>2' is an
    output of two bits, < an input and = an inout. Two ports of other
    directions or of two widths are refused."""
    def one(name, modules, lines, found, ports):
        ports = [re.fullmatch(r'.*([<>=])(\d+)', port).groups() for port in ports.split()]
        refused = sum(a == '<' or b == '>' or m != n for a, m in ports for b, n in ports)
        source = LEAVES + modules + 'module top;\n' + ''.join(f'  {line}\n' for line in lines) + \
            '  initial #1 $paths;\nendmodule\n'
        return 'path_' + name, source, sorted(found) + [f'refused {refused}'], ()

    yield one('by_name', '', ['wire i, o;', 'put p(.o(i));', 'get g(.*);'], path('top.p.o', 'top.g.i'),
              'p.o>1 g.i<1')
    yield one('none', '', ['wire a, b;', 'put p(a);', 'get g(b);', 'assign b = a;'], [],
              'p.o>1 g.i<1')
    yield one('gate', '', ['wire a, b;', 'put p(a);', 'get g(b);', 'buf(b, a);'], [],
              'p.o>1 g.i<1')
    yield one('switch', '', ['wire a, b;', 'put p(a);', 'get g(b);', 'tran(a, b);'], [],
              'p.o>1 g.i<1')
    yield one('variable_between', '', ['logic v;', 'put p(v);', 'get g(v);'],
              path('top.p.o', 'top.g.i'),
              'p.o>1 g.i<1')
    yield one('uwire', '', ['uwire n;', 'put p(n);', 'get g(n);'], path('top.p.o', 'top.g.i'),
              'p.o>1 g.i<1')
    yield one('tri1', '', ['tri1 n;', 'put p(n);', 'get g(n);'], path('top.p.o', 'top.g.i'),
              'p.o>1 g.i<1')
    yield one('member', 'typedef struct packed { logic [1:0] hi, lo; } pair_t;\n',
              ['wire pair_t n;', 'put #(2) p(n.hi);', 'get #(2) g(n.hi);', 'get #(2) h(n.lo);'],
              path('top.p.o', 'top.g.i', 2),
              'p.o>2 g.i<2 h.i<2')
    yield one('interface', 'interface bus;\n  wire n;\n  logic v;\n  modport m(inout n);\n'
              'endinterface\nmodule user(bus b, bus.m c);\n  get g(b.n);\n  get h(c.n);\n'
              '  get k(b.v);\nendmodule\n',
              ['bus b();', 'put p(b.n);', 'user i(b, b.m);', 'get g(b.v);'],
              path('top.p.o', 'top.i.g.i') + path('top.p.o', 'top.i.h.i'),
              'p.o>1 i.b=0 i.c=0 i.g.i<1 i.h.i<1 i.k.i<1 g.i<1')
    yield one('instance_array', '', ['wire [3:0] n;', 'put #(2) p[1:0](n);', 'get #(4) g(n);',
                                     'get #(2) h[0:1](n);'],
              path('top.p[1].o', 'top.h[0].i', 2) + path('top.p[0].o', 'top.h[1].i', 2) +
              [f'bit top.p[{k // 2}].o[{k % 2}] -> top.g.i[{k}]' for k in range(4)],
              'p1.o>2 p0.o>2 g.i<4 h0.i<2 h1.i<2')
    yield one('generate', '', ['wire [1:0] n;', 'for (genvar i = 0; i < 2; ++i) begin : l',
                               '  put p(n[i]);', '  if (i) begin : m', '    get g(n[i]);', '  end',
                               '  else begin : m', '    get g(n[i]);', '  end', 'end'],
              path('top.l[0].p.o', 'top.l[0].m.g.i') + path('top.l[1].p.o', 'top.l[1].m.g.i'),
              '0.p.o>1 0.g.i<1 1.p.o>1 1.g.i<1')
    # 23.3.3.2, 23.3.3.7: an input port whose net is driven inside is that net.
    yield one('input_driven_inside', 'module in(input wire i);\n  put p(i);\nendmodule\n',
              ['wire n;', 'in a(n);', 'get g(n);'],
              path('top.a.p.o', 'top.a.i') + path('top.a.p.o', 'top.g.i'),
              'a.i<1 a.p.o>1 g.i<1')
    # An input port that is a variable takes values from above only.
    yield one('input_variable', 'module in(input var logic i);\n  get g(i);\nendmodule\n',
              ['wire n;', 'put p(n);', 'in a(n);'],
              path('top.p.o', 'top.a.i') + path('top.p.o', 'top.a.g.i'),
              'p.o>1 a.i<1 a.g.i<1')
    # An output port that is a variable takes none from above.
    yield one('output_variable', 'module out(output var logic o);\n  initial o = 0;\n  get g(o);\n'
              'endmodule\n', ['wire n;', 'put p(n);', 'out a(n);', 'get g(n);'],
              path('top.p.o', 'top.g.i') + path('top.a.o', 'top.g.i') +
              path('top.a.o', 'top.a.g.i'),
              'p.o>1 a.o>1 a.g.i<1 g.i<1')
    yield one('inout', '', ['wire [1:0] n;', 'both #(2) a(n);', 'both #(2) b(n);', 'both c(n[1]);'],
              path('top.a.io', 'top.b.io', 2) + path('top.b.io', 'top.a.io', 2) +
              [f'bit {a} -> {b}' for x in 'ab' for a, b in
               ((f'top.{x}.io[1]', 'top.c.io'), ('top.c.io', f'top.{x}.io[1]'))],
              'a.io=2 b.io=2 c.io=1')
    # Bits that change places are paths of their own; so are those of a port
    # that is only a part of the other.
    yield one('crossed', '', ['wire [1:0] n;', 'put #(2) p(n);', 'get #(2) g({n[0], n[1]});',
                              'get #(2) h({n[1], 1\'b0});'],
              ['bit top.p.o[0] -> top.g.i[1]', 'bit top.p.o[1] -> top.g.i[0]',
               'bit top.p.o[1] -> top.h.i[1]'],
              'p.o>2 g.i<2 h.i<2')
    yield one('two_ways', '', ['wire [1:0] n;', 'put p(n[0]);', 'put q(n[1]);',
                               'both #(2) b({n[0], n[0]});', 'get #(2) g(n);'],
              ['bit top.p.o -> top.b.io[0]', 'bit top.p.o -> top.b.io[1]',
               'bit top.p.o -> top.g.i[0]', 'bit top.q.o -> top.g.i[1]',
               'bit top.b.io[0] -> top.g.i[0]', 'bit top.b.io[1] -> top.g.i[0]'],
              'p.o>1 q.o>1 b.io=2 g.i<2')
    yield one('port_expression', 'module in(.p({a, b}));\n  input a, b;\n  get g(a);\nendmodule\n',
              ['wire [1:0] n;', 'put #(2) o(n);', 'in i(n);'],
              # The bits of such a port have no index.
              ['top.o.o -> top.i.p', 'bit top.o.o[1] -> top.i.g.i'],
              'o.o>2 i.p<2 i.g.i<1')


# --- Their delays ----------------------------------------------------------

d = sdf.delval
NS = -9
DW = 'module dw(input r, input e, output y);\n  dr i(r, e, y);\nendmodule\n'
DN = 'module dw(input r, input e, output y);\n  db i(r, e, y);\nendmodule\n'
LI = 'module li(inout a);\nendmodule\nmodule lk(inout a);\n  li c(a);\nendmodule\n'
BD = 'module bd(input r, input e, inout a);\n  db k(r, e, a);\n  ld c(a);\nendmodule\n'
LV = 'module lv(input [1:0] v);\nendmodule\nmodule lu(input [0:1] v);\nendmodule\n'


def load(name, **more):
    return sdf.reference.Load(name, NS, NS, **more)


def limits(row, transition):
    """The reject and error limits of a load in ticks."""
    made = []
    for kind, value in row.limits[transition]:
        made.append((value * row.delays[transition] + 99) // 100 if kind == 'percent' else value)
    return made


def reading(source, target, row, pulse, scale=1):
    """The line of three delays of a path, read in ticks and in the unit."""
    values = []
    for t in sdf.reference.ORDER[:3]:
        values += [row.delays[t], *(limits(row, t) if pulse else ())]
    return f'{source} -> {target}: ' + ' '.join(f'{v}={v * scale:g}' for v in values)


def two_ways(name, modules, instances, roots, writes, loads, monitored, reads=(), unit='1ns',
             scale=1, percent=(), **more):
    """A design whose paths take their delays from $sdf_annotate and one whose
    paths take them from vpi_put_delays. writes: (time, [(source, load,
    values, the Loads)]), whose names begin below the top; reads: (source,
    load, Load) more than those written."""
    calls = [(time, [('top', '', [('ABSOLUTE', [
        (sdf.load_item('INTERCONNECT', to, *(d(*map(str, v)) for v in values), source=source), what)
        for source, to, values, what in items])])]) for time, items in writes]
    case = sdf.load_run(name, modules, instances, roots, calls, loads, monitored, args=percent,
                        **more)
    asked = [(source, to, what[0]) for _, items in writes for source, to, _, what in items]
    asked = {(source, to): row for source, to, row in [*asked, *reads]}
    lines, expected = [], []
    for (source, to), row in asked.items():
        for pulse in (0, 1):
            lines.append(f'    $path_read("top.{source}", "top.{to}", 3, {pulse});\n')
            expected.append(reading('top.' + source, 'top.' + to, row, pulse, scale))
    head, _, tail = case['source'].rpartition('endmodule\n')
    source = head + '  final begin\n' + ''.join(lines) + '  end\nendmodule\n' + tail
    expected = case['expected_stdout'] + expected
    yield 'sdf_' + name, {'design.sv': source, **case['sdf']}, expected, tuple(percent)
    order = iter(writes)

    def written(_):
        text = []
        for origin, to, values, _ in next(order)[1]:
            pulse = len(values[0]) > 1
            values = list(values) * 2 if len(values) == 1 else values
            numbers = [str(x) for v in values for x in
                       (v if len(v) == 3 else (*v, v[-1]) if pulse else v)]
            form = 1 if unit != '1ns' or len(text) % 2 else 0
            text.append(f'$path_write("top.{origin}", "top.{to}", {form}, {len(values)}, '
                        f'{int(pulse)}, {", ".join(numbers)});')
        return '\n'.join(['begin', *('      ' + t for t in text), '    end'])
    source = re.sub(r'\$sdf_annotate\([^;]*\);', written, source)
    yield 'vpi_' + name, source, expected, (OPTION, *percent)


def delay_cases():
    def one(name, modules, instances, module, writes, rows, **more):
        n = sdf.Root('n', sdf.WAVE, driver='d', module=module)
        yield from two_ways(name, modules, instances, [n], writes, rows,
                            [('n', [('root', n, 0)])] +
                            [(row.name[4:], [('load', row, n, 0)]) for row in rows], **more)

    for name, values in (('one', [(3,)]), ('two', [(3,), (5,)]), ('three', [(3,), (5,), (7,)]),
                         ('limits', [(6, 2, 4)]), ('limits_two', [(6, 2, 4), (5, 0, 5)]),
                         ('zero', [(0,), (4,)])):
        u = load('top.u.a')
        yield from one('values_' + name, sdf.DR + sdf.LD, ['ld u(n);'], 'dr',
                       [(1, [('d.y', 'u.a', values, [u])])], [u])
    n = sdf.Root('n', sdf.PULSES, driver='d')
    u = load('top.u.a', percent=(25, 75))
    yield from two_ways('percent', sdf.DR + sdf.LD, ['ld u(n);'], [n],
                        [(1, [('d.y', 'u.a', [(6,)], [u])])], [u],
                        [('n', [('root', n, 0)]), ('u.a', [('load', u, n, 0)])],
                        percent=('--pulse-reject=25', '--pulse-error=75'))
    # A second write: a change already scheduled keeps its time.
    u = load('top.u.a')
    n = sdf.Root('n', [(10, '1'), (20, '0'), (34, '1'), (50, '0')], driver='d')
    yield from two_ways('twice', sdf.DR + sdf.LD, ['ld u(n);'], [n],
                        [(1, [('d.y', 'u.a', [(3,), (4,)], [u])]),
                         (35, [('d.y', 'u.a', [(6,), (1,)], [u])])], [u],
                        [('n', [('root', n, 0)]), ('u.a', [('load', u, n, 0)])])
    # One load of two; the other has no delay.
    u, w = load('top.u.a'), load('top.w.a')
    yield from one('one_of_two', sdf.DR + sdf.LD, ['ld u(n);', 'ld w(n);'], 'dr',
                   [(1, [('d.y', 'w.a', [(4,)], [w])])], [u, w], reads=[('d.y', 'u.a', u)])
    # Either of two output ports, one in the other, is the source.
    u = load('top.u.a')
    yield from one('nested_source', sdf.DR + DW + sdf.LD, ['ld u(n);'], 'dw',
                   [(1, [('d.i.y', 'u.a', [(2,)], [u]), ('d.y', 'u.a', [(3,), (4,)], [u])])], [u])
    # What is written to a load is written to the loads inside it.
    for name, items in (('outer', [('w.a', 0)]), ('inner', [('w.c.a', 1)]),
                        ('inner_then_outer', [('w.c.a', 1), ('w.a', 0)]),
                        ('outer_then_inner', [('w.a', 0), ('w.c.a', 1)])):
        a = load('top.w.a')
        c = load('top.w.c.a', parent=a)
        yield from one('nested_' + name, sdf.DR + sdf.LD + sdf.LN, ['ln w(n);'], 'dr',
                       [(1, [('d.y', to, [(4 - k,), (6 - k,)], [(a, c)[which]])
                             for k, (to, which) in enumerate(items)])], [a, c],
                       reads=[('d.y', 'w.a', a), ('d.y', 'w.c.a', c)])
    # An inout port with no driver inside is a load.
    u = load('top.u.a')
    yield from one('inout', sdf.DR + LI, ['li u(n);'], 'dr',
                   [(1, [('d.y', 'u.a', [(5,)], [u])])], [u])
    a = load('top.w.a')
    c = load('top.w.c.a', parent=a)
    yield from one('inout_nested', sdf.DR + LI, ['lk w(n);'], 'dr',
                   [(1, [('d.y', 'w.c.a', [(2,)], [c]), ('d.y', 'w.a', [(6,)], [a])])], [a, c],
                   reads=[('w.a', 'w.c.a', c)])
    g = [load(f'top.g[{k}].u.a') for k in range(2)]
    n = sdf.Root('n', sdf.WAVE, driver='d')
    for case in two_ways('generate', sdf.DR + sdf.LD,
                         ['for (genvar i = 0; i < 2; i++) begin : g\n    ld u(n);\n  end'], [n],
                         [(1, [('d.y', r'g\[1\].u.a', [(3,)], [g[1]])])], g,
                         [('n', [('root', n, 0)]), ('g[0].u.a', [('load', g[0], n, 0)]),
                          ('g[1].u.a', [('load', g[1], n, 0)])]):
        source, expected = case[1], [line.replace('\\', '') for line in case[2]]
        text = source if isinstance(source, str) else source['design.sv']
        text = text.replace(r'top.g\[1\]', 'top.g[1]')
        yield case[0], text if isinstance(source, str) else {**source, 'design.sv': text}, \
            expected, case[3]
    for kind in ('tri', 'tri1', 'trireg'):
        n = sdf.Root('n', sdf.WAVE, kind=kind, driver='d')
        u = load('top.u.a')
        yield from two_ways('net_' + kind, sdf.DR + sdf.LD, ['ld u(n);'], [n],
                            [(1, [('d.y', 'u.a', [(3,), (5,), (7,)], [u])])], [u],
                            [('n', [('root', n, 0)]), ('u.a', [('load', u, n, 0)])])
    n = sdf.Root('n', [(10, '1'), (20, '0'), (30, '1'), (80, '0')], driver='d')
    u, w = load('top.u.a'), load('top.w.a')
    yield from two_ways('force_inside', sdf.DR + sdf.LD, ['ld u(n);', 'ld w(n);'], [n],
                        [(1, [('d.y', 'w.a', [(4,), (5,)], [w])])], [u, w],
                        [('n', [('root', n, 0)]), ('u.a', [('load', u, n, 0)]),
                         ('w.a', [('load', w, n, 0)])], reads=[('d.y', 'u.a', u)],
                        force_inside=[(62, 72, 'u.a', '0'), (64, 74, 'w.a', '0')])
    # The unit is that of the load's module.
    n = sdf.Root('n', [(10, '1'), (20, '0'), (30, '1')], driver='d')
    u = load('top.u.a')
    for name, source, expected, options in two_ways(
            'unit', '`timescale 10ns/1ns\n' + sdf.LD + '`timescale 1ns/1ns\n' + sdf.DR, ['ld u(n);'],
            [n], [(1, [('d.y', 'u.a', [(3,), (5,)], [u])])], [u],
            [('n', [('root', n, 0)]), ('u.a', [('load', u, n, 0)])], scale=.1):
        yield name, source, expected, options

    # Several sources: each has its own delays to the load.
    one_, two_ = [(10, '1'), (30, 'z'), (50, '0'), (70, 'z'), (90, 'x'), (100, 'z')], \
        [(20, '0'), (40, 'z'), (60, '1'), (80, 'z'), (95, '1'), (110, 'z')]
    rest = [(25, '1'), (35, 'z'), (85, '0'), (88, 'z')]
    inner = [(15, '1'), (45, 'z'), (65, '0'), (75, 'z'), (105, '1')]

    def rows(name, sources, parents=None):
        return [load(name, source=s, parent=parents[k] if parents else None)
                for k, s in enumerate(sources)]
    names = ['top.d1.y', 'top.d2.y', 'rest']
    n = sdf.Sources('n', [('d1', one_), ('d2', two_)], rest=rest)
    r = rows('top.u.a', names)
    yield from two_ways('sources', sdf.DB + sdf.LD, ['ld u(n);'], [n],
                        [(1, [('d1.y', 'u.a', [(3,)], [r[0]]),
                              ('d2.y', 'u.a', [(7,), (4,)], [r[1]])])], r,
                        [('n', [('root', n, 0)]), ('u.a', [('rows', r, n, 0)])])
    n = sdf.Sources('n', [('d1', one_), ('d2', two_)], pull='1')
    r = rows('top.u.a', names)
    yield from two_ways('sources_pull', sdf.DB + sdf.LD, ['ld u(n);'], [n],
                        [(1, [('d2.y', 'u.a', [(7,)], [r[1]])])], r,
                        [('n', [('root', n, 0)]), ('u.a', [('rows', r, n, 0)])],
                        reads=[('d1.y', 'u.a', r[0])])
    n = sdf.Sources('n', [('d1', one_), ('d2', two_)], rest=rest)
    a = rows('top.w.a', names)
    c = rows('top.w.c.a', names, parents=a)
    yield from two_ways('sources_nested', sdf.DB + sdf.LD + sdf.LN, ['ln w(n);'], [n],
                        [(1, [('d1.y', 'w.a', [(3,)], [a[0]]), ('d2.y', 'w.c.a', [(5,)], [c[1]]),
                              ('d2.y', 'w.a', [(2,)], [a[1]])])], a + c,
                        [('n', [('root', n, 0)]), ('w.a', [('rows', a, n, 0)]),
                         ('w.c.a', [('rows', c, n, 0)])],
                        reads=[('d1.y', 'w.c.a', c[0]), ('d2.y', 'w.c.a', c[1])])
    n = sdf.Sources('n', [('d1', one_), ('d2', two_)], module='dw')
    r = rows('top.u.a', ['top.d1.i.y', 'top.d2.i.y'])
    yield from two_ways('sources_inside', sdf.DB + DN + sdf.LD, ['ld u(n);'], [n],
                        [(1, [('d1.y', 'u.a', [(3,)], [r[0]]), ('d2.i.y', 'u.a', [(6,)], [r[1]])])],
                        r, [('n', [('root', n, 0)]), ('u.a', [('rows', r, n, 0)])],
                        reads=[('d1.i.y', 'u.a', r[0]), ('d2.y', 'u.a', r[1])])
    # A port around the load is the source of what comes from above it.
    down = ['top.d1.y', 'top.d2.y', 'top.w.k.y', 'rest']
    n = sdf.Sources('n', [('d1', one_), ('d2', two_), ('w', inner, 'bd')], rest=rest)
    r = rows('top.w.c.a', down)
    yield from two_ways('sources_down', sdf.DB + sdf.LD + BD, [], [n],
                        [(1, [('w.a', 'w.c.a', [(5,)], [r[0], r[1], r[3]]),
                              ('w.k.y', 'w.c.a', [(2,)], [r[2]])])], r,
                        [('n', [('root', n, 0)]), ('w.c.a', [('rows', r, n, 0)])],
                        reads=[('d1.y', 'w.c.a', r[0]), ('d2.y', 'w.c.a', r[1])])
    # A load on a bit of a net.
    n = sdf.Sources('n', [('d1', one_), ('d2', two_)], rest=rest, width=4, at='[1]')
    r = rows('top.u.a', names)
    yield from two_ways('select_sources', sdf.DB + sdf.LD, ['ld u(n[1]);'], [n],
                        [(1, [('d1.y', 'u.a', [(3,)], [r[0]]),
                              ('d2.y', 'u.a', [(7,), (4,)], [r[1]])])], r,
                        [('n[1]', [('root', n, 1)]), ('u.a', [('rows', r, n, 1)])])
    # A load of two bits, of which one has the source.
    n = sdf.Sources('n', [('d', one_)], module='dr', width=4, at='[2]')
    p = {k: load(f'top.p.v[{k}]') for k in (0, 1)}
    q = {k: load(f'top.q.v[{k}]') for k in (1, 0)}
    yield from two_ways('bit_of_port', sdf.DR + LV, ['lv p(n[2:1]);', 'lu q(n[2:1]);'], [n],
                        [(1, [('d.y', 'p.v[1]', [(4,)], [p[1]]), ('d.y', 'q.v[0]', [(6,)], [q[0]])])],
                        [p[0], p[1], q[1], q[0]],
                        [('n[2]', [('root', n, 2)]), ('p.v[1]', [('load', p[1], n, 2)]),
                         ('q.v[0]', [('load', q[0], n, 2)])])


def type_cases():
    """The whole of a port of several bits, by its type."""
    kinds = 'typedef struct packed { logic a; logic [2:0] b; } pair_t;\n' \
        'typedef enum logic [3:0] { ZERO, LAST = 15 } state_t;\n'
    for name, before, after, bit in (
            ('vector', 'logic [3:0]', '', 'i[2]'), ('ascending', 'logic [0:3]', '', 'i[1]'),
            ('offset', 'logic [7:4]', '', 'i[6]'), ('negative', 'logic [1:-2]', '', 'i[0]'),
            ('packed', 'logic [1:0][1:0]', '', None), ('structure', 'pair_t', '', None),
            ('enumeration', 'state_t', '', None)):
        read = '    $path_read("top.d.o", "top.g.i", 2, 0);\n'
        lines = ['0 0000', '10 0000', '13 1111', '15 1111']
        text = kinds + f'''\
module drive(output wire {before} o{after});
  logic [3:0] v = 0;
  assign o = {"state_t'" if before == 'state_t' else ''}(v);
  initial #10 v = 15;
endmodule
module take(input wire {before} i{after});
  initial $strobe("%0t %b", $time, i);
  initial #10 $strobe("%0t %b", $time, i);
  initial #13 $strobe("%0t %b", $time, i);
  initial #15 $strobe("%0t %b", $time, i);
endmodule
module top;
  wire {before} n{after};
  drive d(n);
  take g(n);
  initial begin
    #1 $path_write("top.d.o", "top.g.i", 0, 2, 0, 3, 4);
{read}'''
        first = ['top.d.o -> top.g.i: 3=3 4=4']
        if bit:
            port = bit.replace('i[', 'o[')
            text += f'''\
    $path_write("top.d.{port}", "top.g.{bit}", 0, 2, 0, 5, 4);
{read}    $path_read("top.d.{port}", "top.g.{bit}", 2, 0);
'''
            first += ['top.d.o -> top.g.i: the bits of this path have different delays; a path '
                      'between two bits of the ports has its own',
                      f'top.d.{port} -> top.g.{bit}: 5=5 4=4']
            lines[2] = '13 1011'
        yield 'type_' + name, text + '  end\nendmodule\n', [lines[0], *first, *lines[1:]], (OPTION,)


NONE = ('this port has no delays of its own: with --vpi-path-delays, an input or inout port '
        'between nets with no driver inside has them')


def refusal_cases():
    def one(name, modules, lines, answers, options=(OPTION,), files=None):
        source = sdf.DR + sdf.DB + sdf.LD + modules + 'module top;\n' + \
            ''.join(f'  {line}\n' for line in lines) + '  initial begin\n    #1;\n'
        expected = []
        for a, b, before, wrong, after in answers:
            a, b = 'top.' + a, 'top.' + b
            asked = f'$path_read("{a}", "{b}", 2, 0);'
            source += f'    {asked}\n    $path_write("{a}", "{b}", 0, 2, 0, 3, 4);\n    {asked}\n'
            expected += [f'{a} -> {b}: {before}'] + ([f'{a} -> {b}: {wrong}'] if wrong else []) + \
                [f'{a} -> {b}: {after}']
        source += '  end\nendmodule\n'
        return 'write_' + name, {'design.sv': source, **files} if files else source, \
            expected, options

    zero, given = '0=0 0=0', '3=3 4=4'
    d1, u = "dr d(1'b0, 1'b1, n);", 'ld u(n);'
    refused = [('d.y', 'u.a', zero, NONE, zero)]
    yield one('without_option', '', ['wire n;', d1, u], refused, ())
    # The nets of a design that calls $sdf_annotate have such delays anyway.
    yield one('with_sdf', '', ['wire n;', d1, u, 'initial $sdf_annotate("t.sdf");'],
              [('d.y', 'u.a', '7=7 7=7', '', given)], (),
              {'t.sdf': '(DELAYFILE (SDFVERSION "3.0") (TIMESCALE 1ns)\n (CELL (CELLTYPE "top") '
                        '(INSTANCE)\n  (DELAY (ABSOLUTE (INTERCONNECT d.y u.a (7))))))\n'})
    yield one('driven_inside', "module kd(inout a);\n  assign a = 1'bz;\nendmodule\n",
              ['wire n;', d1, 'kd u(n);'], refused)
    yield one('through_variable', '', ['logic n;', d1, u], refused)
    yield one('into_variable', 'module kv(input var logic a);\nendmodule\n',
              ['wire n;', d1, 'kv u(n);'], refused)
    yield one('uwire', '', ['uwire n;', d1, u], refused)
    # A net inside that is one net with a net of another kind (23.3.3.7).
    yield one('kind_inside', 'module kt(a);\n  inout a;\n  tri1 a;\nendmodule\n'
              'module kd(inout a);\n  kt t(a);\nendmodule\n', ['wire n;', d1, 'kd u(n);'], refused)
    yield one('concatenation', 'module lv(input [1:0] a);\nendmodule\nmodule dv(output [1:0] y);\n'
              "  assign y = 0;\nendmodule\n", ['wire x, y;', 'dv d({x, y});', 'lv u({x, y});'],
              refused)
    apart = 'the drivers of this net are not apart: it is joined to another net by a switch, or ' \
        'of a kind other than wire and tri'
    d2 = "db e(1'b0, 1'b0, n);"
    several = [('d.y', 'u.a', zero, apart, zero), ('e.y', 'u.a', zero, apart, zero)]
    yield one('wor', '', ['wor n;', d1, d2, u], several)
    yield one('switch', '', ['wire n, m;', 'tran t(n, m);', d1, d2, u], several)
    nothing = 'this output port drives nothing on the net'
    # One bit without a load of its own refuses the write to both.
    yield one('drives_one_bit', 'module lv(input [1:0] a);\nendmodule\n'
              'module dv(output [1:0] y);\n  assign y = 0;\nendmodule\n'
              'module hd(inout [1:0] y);\n  assign y[0] = 0;\nendmodule\n',
              ['wire [1:0] n;', 'dv d(n);', 'hd q(n);', 'lv u(n);'],
              [('q.y', 'u.a', zero, nothing, zero), ('d.y', 'u.a', zero, '', given)])
    yield one('drives_nothing', 'module nd(inout y);\nendmodule\n',
              ['wire n;', d1, 'nd q(n);', u],
              [('q.y', 'u.a', zero, nothing, zero),
               ('d.y', 'u.a', zero, '', given)])
    forms = ['one delay', 'four delays', 'six delays', 'min:typ:max', 'appended', 'suppressed',
             'negative', 'not a number', 'error below reject', 'no descriptor', 'its value',
             'its name', 'of another kind', 'without a port', 'a port of another kind']
    for name, options in (('wrong', (OPTION,)), ('wrong_without_option', ())):
        yield (name, sdf.DR + sdf.LD + 'module top;\n  wire n;\n  ' + d1 + '\n  ' + u +
               '\n  initial begin\n    #1 $path_write("top.d.y", "top.u.a", 0, 2, 1, 6, 2, 4, 5, 1, '
               '3);\n    $path_wrong("top.d.y", "top.u.a");\n  end\nendmodule\n',
               ([] if options else [f'top.d.y -> top.u.a: {NONE}']) + ['top.d.y -> top.u.a'] +
               [f'  {form}: refused' for form in forms] +
               ['  then: ' + ('6=6 2=2 4=4 5=5 1=1 3=3 6=6 2=2 4=4' if options else
                              ' '.join(['0=0'] * 9))], options)


def arrange(lines):
    """Paths in one order, whichever the application asks for first."""
    paths = [line for line in lines if re.fullmatch(r'(bit )?\S+ -> \S+', line)]
    if lines and lines[-1].startswith('refused '):
        return sorted(paths) + [line for line in lines if line not in paths]
    return list(lines)


def cases():
    yield from random_cases()
    yield from existence_cases()
    yield from delay_cases()
    yield from type_cases()
    yield from refusal_cases()


if __name__ == '__main__':
    print(len(list(cases())))
