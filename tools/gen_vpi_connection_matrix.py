#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The matrix of connections of VPI (VPI_SPEC.md, "Connections"): shapes of a
net or a variable x selects x forms of use x places.

A form of use says once what it is a driver, a load, a terminal or an
assignment of, and which bits it has. What an application must find for the
whole object and for each of its bits is computed from that (IEEE 1800-2023
37.14, 37.16, 37.21, 37.46). tests/probes/vpi/connections.c asks a design."""
from collections import namedtuple
import re

RELATIONS = ('drivers', 'loads', 'local drivers', 'local loads', 'ports', 'port instances',
             'terminals', 'assigns')

# A part of the object: its text, its lowest bit and its width.
Part = namedtuple('Part', 'text lsb width')


def parts(*rows):
    return [Part(*row) for row in rows]


# name: (dimensions or a type before the name and dimensions after it, the
# selects that uses have, what the application asks for).
SHAPES = {
    'scalar': ('', '', parts(('x', 0, 1)), parts(('x', 0, 1))),
    'vector': ('[3:0]', '', parts(('x', 0, 4), ('x[2]', 2, 1), ('x[2:1]', 1, 2),
                                  ('x[1+:2]', 1, 2), ('x[3-:2]', 2, 2)),
               parts(('x', 0, 4), *((f'x[{i}]', i, 1) for i in range(4)))),
    'ascending': ('[0:3]', '', parts(('x', 0, 4), ('x[0]', 3, 1), ('x[1:2]', 1, 2)),
                  parts(('x', 0, 4), *((f'x[{i}]', 3 - i, 1) for i in range(4)))),
    'offset': ('[6:3]', '', parts(('x[5:4]', 1, 2), ('x[6]', 3, 1)),
               parts(('x', 0, 4), *((f'x[{i}]', i - 3, 1) for i in range(3, 7)))),
    'packed': ('[1:0][1:0]', '', parts(('x', 0, 4), ('x[1]', 2, 2), ('x[1][0]', 2, 1)),
               parts(('x', 0, 4), ('x[0]', 0, 2), ('x[1]', 2, 2), ('x[0][1]', 1, 1),
                     ('x[1][0]', 2, 1))),
    'array': ('[1:0]', '[2:1]', parts(('x[1]', 0, 2), ('x[2][0]', 2, 1), ('x[2]', 2, 2)),
              parts(('x[1]', 0, 2), ('x[2]', 2, 2), ('x[1][1]', 1, 1), ('x[2][0]', 2, 1))),
    'members': ('pair_t', '', parts(('x', 0, 4), ('x.hi', 2, 2), ('x.lo[0]', 0, 1)),
                parts(('x', 0, 4), ('x.hi', 2, 2), ('x.hi[1]', 3, 1), ('x.lo', 0, 2),
                      ('x.lo[1]', 1, 1))),
    # A net of this type is unsupported.
    'record': ('record_t', '', parts(('x.lo', 0, 2), ('x.hi', 2, 2), ('x.lo[0]', 0, 1)),
               parts(('x', 0, 4), ('x.hi', 2, 2), ('x.hi[1]', 3, 1), ('x.lo', 0, 2),
                     ('x.lo[1]', 1, 1))),
}
NET_SHAPES = [shape for shape in SHAPES if shape != 'record']

LEAVES = '''\
typedef struct packed { logic [1:0] hi, lo; } pair_t;
typedef struct { logic [1:0] hi, lo; } record_t;
module drive #(W = 1)(output wire [W-1:0] q);
  assign q = '0;
endmodule
module hold #(W = 1)(output logic [W-1:0] q);
  initial q = '0;
endmodule
module both #(W = 1)(inout wire [W-1:0] z);
  assign z = 'z;
endmodule
module take #(W = 1)(input wire [W-1:0] d);
  wire [W-1:0] w;
  assign w = d;
endmodule
module keep #(W = 1)(input var logic [W-1:0] d);
endmodule
'''

# (the source, the object that uses it, {relation of a net}, {relation of a
# variable}, whether each bit has a bit of the object, only for one bit).
Form = namedtuple('Form', 'source owner net variable exact scalar')
IN, OUT = {'loads', 'local loads', 'assigns'}, {'drivers', 'local drivers', 'assigns'}
THROUGH = {'port instances'}
FORMS = {
    'assign': Form('assign {x} = {{{w}{{one}}}};', 'assign {x}', OUT, OUT, True, False),
    'gate': Form('buf {n}({x}, one);', 'term {n}.0', {'drivers', 'local drivers', 'terminals'},
                 {'drivers', 'local drivers', 'terminals'}, True, True),
    'drive': Form('drive #({w}) {n}({x});', 'assign q', {'drivers', 'assigns'}, set(), True, False),
    'hold': Form('hold #({w}) {n}({x});', 'port {n}.q', {'drivers'}, {'drivers'}, True, False),
    'both': Form('both #({w}) {n}({x});', 'assign z', {'drivers', 'assigns'}, None, True, False),
    'read': Form('wire [{w}-1:0] {n}; assign {n} = {x};', 'assign {n}', IN, IN, True, False),
    'compute': Form('wire [{w}-1:0] {n}; assign {n} = {x} + 1;', 'assign {n}', IN, IN, False,
                    False),
    'concat': Form('wire [{w}:0] {n}; assign {n} = {{{x}, one}};', 'assign {n}', IN, IN, 1, False),
    'mixed': Form('wire [{w}:0] {n}; assign {n} = {{{x}, ~one}};', 'assign {n}', IN, IN, 1, False),
    'cut': Form('wire {n}; assign {n} = {x};', 'assign {n}', IN, IN, True, False),
    'extend': Form('wire [{w}+1:0] {n}; assign {n} = {x};', 'assign {n}', IN, IN, True, False),
    'select': Form('wire {n}; assign {n} = table_of[{x}];', 'assign {n}', IN, IN, False, False),
    'input': Form('buf {n}(out_{n}, {x});', 'term {n}.1', {'loads', 'local loads', 'terminals'},
                  {'loads', 'local loads', 'terminals'}, True, True),
    'take': Form('take #({w}) {n}({x});', 'assign w', {'loads', 'assigns'}, set(), True, False),
    'keep': Form('keep #({w}) {n}({x});', 'port {n}.d', {'loads'}, set(), True, False),
}
INSTANCES = {'drive': 'q', 'hold': 'q', 'both': 'z', 'take': 'd', 'keep': 'd'}
DRIVING = ('assign', 'gate', 'drive', 'hold', 'both')


def answer(shape, uses, variable, around=()):
    """The lines for the whole object and its bits. `uses` has (owner, part,
    size, first bit of the owner or None, relations)."""
    lines = []
    for asked in SHAPES[shape][3]:
        for relation in RELATIONS:
            if variable and relation.startswith('local'):
                continue
            if not variable and asked.width > 1 and relation in ('terminals', 'assigns'):
                continue
            found = []
            for owner, part, size, first, relations in [*uses, *around]:
                if relation not in relations or part.lsb >= asked.lsb + asked.width or \
                        asked.lsb >= part.lsb + part.width:
                    continue
                bit = asked.width == 1 and size > 1 and first is not None and \
                    not owner.startswith('term')
                found.append(f'{owner} bit {first + asked.lsb - part.lsb}' if bit else owner)
            if found:
                lines.append(f'  {asked.text} {relation}: ' + ', '.join(sorted(found)))
    return lines


def use(form, part, name, variable):
    """The source of a use, and what it is to the object."""
    row = FORMS[form]
    text = row.source.format(x=part.text, w=part.width, n=name)
    owner = row.owner.format(x=part.text, n=name)
    first = None if row.exact is False else 0 if row.exact is True else row.exact
    size = part.width + {'concat': 1, 'mixed': 1, 'extend': 2}.get(form, 0)
    if form == 'cut':
        # 37.16, detail 8: the bits that have no place take no part.
        part, size = Part(part.text, part.lsb, 1), 1
    rows = [(owner, part, size, first, row.variable if variable else row.net)]
    if form in INSTANCES:
        rows.append((f'port {name}.{INSTANCES[form]}', part, part.width, 0, THROUGH))
    return text, rows


def body(shape, forms, variable):
    texts, rows = [], []
    for form in forms:
        for i, part in enumerate(SHAPES[shape][2]):
            if FORMS[form].scalar and part.width != 1:
                continue
            if form == 'both' and '.' in part.text:
                continue  # An inout port on a member of a net is unsupported.
            text, own = use(form, part, f'{form}{i}', variable)
            texts.append(text)
            rows += own
    return texts, rows


def ask(shape):
    return 'initial #1 $meets(' + ', '.join(f'"{q.text}"' for q in SHAPES[shape][3]) + ');'


def declare(shape, kind):
    before, after = SHAPES[shape][:2]
    if before.endswith('_t') and kind == 'logic':
        kind = 'var'
    return f'{kind} {before} x {after}'.replace('  ', ' ').rstrip()


COMMON = ['wire one = 1;', 'wire [31:0] table_of = 5;']


def module(name, header, lines):
    return '\n'.join([f'module {name}{header};', *('  ' + line for line in lines), 'endmodule', ''])


def whole(shape):
    asked = SHAPES[shape][3]
    return Part('x', 0, max(q.lsb + q.width for q in asked))


def net_cases():
    for shape in NET_SHAPES:
        texts, rows = body(shape, FORMS, False)
        lines = [*COMMON, declare(shape, 'wire') + ';', *texts, ask(shape)]
        expected = answer(shape, rows, False)
        yield f'net_{shape}_module', LEAVES + module('top', '', lines), expected
        yield f'net_{shape}_generate', LEAVES + module(
            'top', '', ['if (1) begin : g', *lines, 'end']), expected
        yield f'net_{shape}_array', LEAVES + module('dut', '', lines) + module(
            'top', '', ['dut u[2:1]();']), expected + expected
        if shape == 'array':
            continue
        # The object is a port: what is above it is on the same net.
        every = whole(shape)
        size = every.width
        outside = f'wire [{size - 1}:0] o' if size > 1 else 'wire o'
        above = [outside + ';', 'assign o = \'0;', outside.replace(' o', ' away') + ';',
                 'assign away = o;', 'dut u(o);']
        port = ('port u.x', every, size, 0)
        for direction, driver, load, local in (
                ('input', {'drivers', 'assigns'}, {'assigns'}, {'ports', 'local drivers'}),
                ('output', {'assigns'}, {'loads', 'assigns'}, {'ports', 'local loads'}),
                ('inout', {'drivers', 'assigns'}, {'loads', 'assigns'},
                 {'ports', 'local drivers', 'local loads'})):
            around = [('assign o', every, size, 0, driver), ('assign away', every, size, 0, load),
                      (*port, local)]
            inner = [*COMMON, *texts, ask(shape)]
            if direction == 'input':
                # A driver would make the port an inout port (23.3.3.1).
                texts_in, rows_in = body(shape, [f for f in FORMS if f not in DRIVING], False)
                inner = [*COMMON, *texts_in, ask(shape)]
            else:
                rows_in = rows
            yield f'net_{shape}_{direction}', LEAVES + module(
                'dut', '(' + declare(shape, direction + ' wire') + ')', inner) + module(
                    'top', '', above), answer(shape, rows_in, False, around)


def interface_cases():
    """The object is in an interface, and a module uses it through a port of
    that type or of a modport of it (25.5), which has the object or, with a
    name of its own, an expression (25.5.4)."""
    ways = {'interface': ('bus', None, 'c.x'), 'modport': ('bus.m', 'x', 'c.x'),
            'expression': ('bus.m', '.y(x)', 'c.y')}
    for way, (port, item, name) in ways.items():
        for kind, shape in ((k, s) for k in ('wire', 'logic') for s in NET_SHAPES):
            if way == 'expression' and shape == 'array':
                continue  # Unsupported, as writing to a part of such a name is.
            variable = kind == 'logic'
            read = variable or way == 'expression'
            forms = [f for f in FORMS if '{x}' not in FORMS[f].owner and
                     not (read and f in DRIVING)]
            texts, rows = body(shape, forms, variable)
            # Its uses are in another module than the object.
            rows = [(owner, part, size, first, {r for r in relations if not r.startswith('local')})
                    for owner, part, size, first, relations in rows]
            view = f"  modport m({'input' if read else 'inout'} {item});\n" if item else ''
            bus = f'interface bus;\n  {declare(shape, kind)};\n  {ask(shape)}\n{view}endinterface\n'
            user = module('user', f'({port} c)',
                          [*COMMON, *(re.sub(r'\bx\b', name, text) for text in texts)])
            yield f'{way}_{kind}_{shape}', \
                LEAVES + bus + user + module('top', '', ['bus b();', 'user u(b);']), \
                answer(shape, rows, variable)


def variable_cases():
    loads = [f for f in FORMS if f not in DRIVING]
    for shape in SHAPES:
        for driver in ('assign', 'gate', 'drive', 'hold'):
            texts, rows = body(shape, loads, True)
            # One driver for each bit: the first select that the form can have.
            part = next((p for p in SHAPES[shape][2]
                         if p.width == 1 or not FORMS[driver].scalar), None)
            text, own = use(driver, part, driver, True)
            if driver == 'drive':
                own = [('port drive.q', part, part.width, 0, {'drivers'}), *own[1:]]
            lines = [*COMMON, declare(shape, 'logic') + ';', *texts, text, ask(shape)]
            yield f'variable_{shape}_{driver}', LEAVES + module('top', '', lines), \
                answer(shape, rows + own, True)


# Everything below is written out: ports, declarations of nets, and the
# statements that hold a value.
PORTS = LEAVES + '''\
interface bus;
  logic q;
  modport view(input q);
endinterface
module named(input wire [3:0] a, output logic y, input logic signed [1:0] n = 1, inout wire z);
endmodule
module joined(.pa(x), {y, z}, .pc(), .pd({w[1:0], w[3:2]}), v[2:1]);
  input x;
  output y, z;
  input [3:0] w;
  inout [3:0] v;
endmodule
module joins(bus b, bus.view c);
endmodule
module shaped(input wire [0:2] u, input wire [1:0][1:0] m, input real r);
endmodule
module one(input d, output q);
endmodule
module none;
endmodule
module top;
  wire [3:0] v, u;
  wire s, t, a;
  logic [3:0] r;
  wire [1:0] k;
  wire y, z;
  bus i();
  named by_name(.a(r), .y(y), .z(s));
  named in_order(v, , 3, t);
  named implicit_names(.a(v & u), .y, .z, .n());
  named by_star(.*, .a(4'd3), .z());
  joined listed(s, {t, a}, , r, u[1:0]);
  joins views(i, i.view);
  shaped shapes({s, t, a}, u, 1.5);
  one row[3:0](.d({k, s, t}), .q(v));
  one grid[1:0][0:1](r, {u[3:2], k});
  none nothing();
  function automatic int f(input int p, output logic [1:0] q, inout byte unsigned w,
                           ref int e);
    q = 0;
    return p;
  endfunction
  initial #1 begin
    $ports("by_name", "in_order", "implicit_names", "by_star");
    $ports("listed", "views", "shapes");
    $ports("row[3]", "row[0]", "grid[1][0]", "nothing", "f");
  end
endmodule
'''
PORTS_OUTPUT = '''\
  by_name:
    0 a in size 4 vector by-name above r below a
      bit above r[0] below a[0]
      bit above r[1] below a[1]
      bit above r[2] below a[2]
      bit above r[3] below a[3]
    1 y out size 1 scalar by-name above y below y
    2 n in size 2 vector above - below n
      bit above - below n[0]
      bit above - below n[1]
    3 z inout size 1 scalar by-name above s below z
    declares in a size 4 a
    declares out y size 1 y
    declares in n size 2 signed n
    declares inout z size 1 z
  in_order:
    0 a in size 4 vector above v below a
      bit above v[0] below a[0]
      bit above v[1] below a[1]
      bit above v[2] below a[2]
      bit above v[3] below a[3]
    1 y out size 1 scalar above - below y
    2 n in size 2 vector above 3 below n
      bit above 3 below n[0]
      bit above 3 below n[1]
    3 z inout size 1 scalar above t below z
    declares in a size 4 a
    declares out y size 1 y
    declares in n size 2 signed n
    declares inout z size 1 z
  implicit_names:
    0 a in size 4 vector by-name above v & u below a
      bit above v & u below a[0]
      bit above v & u below a[1]
      bit above v & u below a[2]
      bit above v & u below a[3]
    1 y out size 1 scalar by-name above y below y
    2 n in size 2 vector above - below n
      bit above - below n[0]
      bit above - below n[1]
    3 z inout size 1 scalar by-name above z below z
    declares in a size 4 a
    declares out y size 1 y
    declares in n size 2 signed n
    declares inout z size 1 z
  by_star:
    0 a in size 4 vector by-name above 4'd3 below a
      bit above 4'd3 below a[0]
      bit above 4'd3 below a[1]
      bit above 4'd3 below a[2]
      bit above 4'd3 below a[3]
    1 y out size 1 scalar by-name above y below y
    2 n in size 2 vector above - below n
      bit above - below n[0]
      bit above - below n[1]
    3 z inout size 1 scalar above - below z
    declares in a size 4 a
    declares out y size 1 y
    declares in n size 2 signed n
    declares inout z size 1 z
  listed:
    0 pa in size 1 scalar explicit above s below x
    1 - out size 2 vector above {t, a} below {y, z}
      bit above a below z
      bit above t below y
    2 pc in size 0 explicit above - below -
    3 pd in size 4 vector explicit above r below {w[1:0], w[3:2]}
      bit above r[0] below w[2]
      bit above r[1] below w[3]
      bit above r[2] below w[0]
      bit above r[3] below w[1]
    4 - inout size 2 vector above u[1:0] below v[2:1]
      bit above u[0] below v[1]
      bit above u[1] below v[2]
    declares in x size 1 x
    declares out y size 1 y
    declares out z size 1 z
    declares in w size 4 w
    declares inout v size 4 v
  views:
    0 b none size 0 interface above i->top.i below b->top.i
    1 c none size 0 modport above i->top.i.view below c->top.i.view
    declares none b reference
    declares none c reference
  shapes:
    0 u in size 3 vector above {s, t, a} below u
      bit above a below u[2]
      bit above t below u[1]
      bit above s below u[0]
    1 m in size 4 vector above u below m
      bit above u[0] below m[0][0]
      bit above u[1] below m[0][1]
      bit above u[2] below m[1][0]
      bit above u[3] below m[1][1]
    2 r in size 64 vector above 1.5 below r
    declares in u size 3 u
    declares in m size 4 m
    declares in r size 64 r
  row[3]:
    0 d in size 1 scalar by-name above k[1] below d
    1 q out size 1 scalar by-name above v[3] below q
    declares in d size 1 d
    declares out q size 1 q
  row[0]:
    0 d in size 1 scalar by-name above t below d
    1 q out size 1 scalar by-name above v[0] below q
    declares in d size 1 d
    declares out q size 1 q
  grid[1][0]:
    0 d in size 1 scalar above r[3] below d
    1 q out size 1 scalar above u[3] below q
    declares in d size 1 d
    declares out q size 1 q
  nothing: no ports
  f: no ports
    declares in p size 32 signed p
    declares out q size 2 q
    declares inout w size 8 w
    declares ref e reference
'''

NETS = '''\
module top;
  logic a = 1, b = 0;
  wire w;
  tri [3:0] t;
  wand (strong0, pull1) wa = a;
  wor wo = b;
  triand ta;
  trior to_;
  tri0 t0;
  tri1 t1;
  supply0 low;
  supply1 high;
  trireg plain;
  trireg (small) little;
  trireg (large) [1:0] big;
  uwire u = a;
  wire vectored [3:0] v;
  wire scalared [3:0] sc;
  wire (highz0, strong1) h = a;
  wire (supply0, weak1) [1:0] sw = {a, b};
  wire many [0:1];
  buf g(made, a);
  assign also_made = made;
  initial #1 $nets("w", "t", "t[2]", "wa", "wo", "ta", "to_", "t0", "t1", "low", "high", "plain",
                   "little", "big", "big[1]", "u", "v", "sc", "sc[0]", "h", "sw", "sw[0]",
                   "many[1]", "made", "also_made");
endmodule
'''
NETS_OUTPUT = '''\
  w: vpiWire
  t: vpiTri
  t[2]: vpiTri
  wa: vpiWand assigned 0:vpiStrongDrive 1:vpiPullDrive
  wo: vpiWor assigned 0:vpiStrongDrive 1:vpiStrongDrive
  ta: vpiTriAnd
  to_: vpiTriOr
  t0: vpiTri0
  t1: vpiTri1
  low: vpiSupply0
  high: vpiSupply1
  plain: vpiTriReg charge:vpiMediumCharge
  little: vpiTriReg charge:vpiSmallCharge
  big: vpiTriReg charge:vpiLargeCharge
  big[1]: vpiTriReg charge:vpiLargeCharge
  u: vpiUwire assigned 0:vpiStrongDrive 1:vpiStrongDrive
  v: vpiWire vectored
  sc: vpiWire scalared
  sc[0]: vpiWire scalared
  h: vpiWire assigned 0:vpiHiZ 1:vpiStrongDrive
  sw: vpiWire assigned 0:vpiSupplyDrive 1:vpiWeakDrive
  sw[0]: vpiWire assigned 0:vpiSupplyDrive 1:vpiWeakDrive
  many[1]: vpiWire
  made: vpiWire implicit nowhere
  also_made: vpiWire implicit nowhere
'''

# 37.16, details 14 and 15: a statement counts while it holds the value.
HELD = '''\
module top;
  logic [1:0] a = 2, v, h;
  wire [1:0] w, n;
  wire s;
  assign n = a, w = a, s = a[1];
  task meet(input int stage);
    $display("stage %0d", stage);
    $meets("w[0]", "n[0]", "s", "v", "h", "a[1]");
  endtask
  initial begin
    #1 meet(0);
    force w = n;
    force v = a;
    assign h = {s, a[0]};
    #1 meet(1);
    force w[0] = s;
    release v;
    #1 meet(2);
    release w;
    force h = 2'b01;
    #1 meet(3);
    release h;
    deassign h;
    #1 meet(4);
  end
endmodule
'''

HELD_OUTPUT = '''\
stage 0
  w[0] drivers: assign w bit 0
  w[0] local drivers: assign w bit 0
  w[0] assigns: assign w bit 0
  n[0] drivers: assign n bit 0
  n[0] local drivers: assign n bit 0
  n[0] assigns: assign n bit 0
  s drivers: assign s
  s local drivers: assign s
  s assigns: assign s
  a[1] loads: assign n bit 1, assign s, assign w bit 1
  a[1] assigns: assign n bit 1, assign s, assign w bit 1
stage 1
  w[0] drivers: assign w bit 0, force w
  w[0] local drivers: assign w bit 0, force w
  w[0] assigns: assign w bit 0
  n[0] drivers: assign n bit 0
  n[0] loads: force w
  n[0] local drivers: assign n bit 0
  n[0] local loads: force w
  n[0] assigns: assign n bit 0
  s drivers: assign s
  s loads: hold h
  s local drivers: assign s
  s local loads: hold h
  s assigns: assign s
  v drivers: force v
  h drivers: hold h
  a[1] loads: assign n bit 1, assign s, assign w bit 1, force v
  a[1] assigns: assign n bit 1, assign s, assign w bit 1
stage 2
  w[0] drivers: assign w bit 0, force w[0]
  w[0] local drivers: assign w bit 0, force w[0]
  w[0] assigns: assign w bit 0
  n[0] drivers: assign n bit 0
  n[0] loads: force w
  n[0] local drivers: assign n bit 0
  n[0] local loads: force w
  n[0] assigns: assign n bit 0
  s drivers: assign s
  s loads: force w[0], hold h
  s local drivers: assign s
  s local loads: force w[0], hold h
  s assigns: assign s
  h drivers: hold h
  a[1] loads: assign n bit 1, assign s, assign w bit 1
  a[1] assigns: assign n bit 1, assign s, assign w bit 1
stage 3
  w[0] drivers: assign w bit 0
  w[0] local drivers: assign w bit 0
  w[0] assigns: assign w bit 0
  n[0] drivers: assign n bit 0
  n[0] local drivers: assign n bit 0
  n[0] assigns: assign n bit 0
  s drivers: assign s
  s loads: hold h
  s local drivers: assign s
  s local loads: hold h
  s assigns: assign s
  h drivers: force h, hold h
  a[1] loads: assign n bit 1, assign s, assign w bit 1
  a[1] assigns: assign n bit 1, assign s, assign w bit 1
stage 4
  w[0] drivers: assign w bit 0
  w[0] local drivers: assign w bit 0
  w[0] assigns: assign w bit 0
  n[0] drivers: assign n bit 0
  n[0] local drivers: assign n bit 0
  n[0] assigns: assign n bit 0
  s drivers: assign s
  s local drivers: assign s
  s assigns: assign s
  a[1] loads: assign n bit 1, assign s, assign w bit 1
  a[1] assigns: assign n bit 1, assign s, assign w bit 1
'''


def cases():
    """(name, source, the expected lines)."""
    yield from net_cases()
    yield from interface_cases()
    yield from variable_cases()
    yield 'declared_nets', NETS, NETS_OUTPUT.splitlines()
    yield 'ports', PORTS, PORTS_OUTPUT.splitlines()
    yield 'held', HELD, HELD_OUTPUT.splitlines()


if __name__ == '__main__':
    import sys
    wanted = sys.argv[1:]
    for case, text, lines in cases():
        if not wanted:
            print(case, len(lines))
        elif case in wanted:
            print(text, *('// ' + line for line in lines), sep='\n')
