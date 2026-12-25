#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The extended VCD files of $dumpports (IEEE 1800-2023 21.7.3, 21.7.4).

Each design has instances whose ports get drivers inside and outside at
random, and a model written here from the clauses and WAVEFORM.md 9 gives the
whole text of each file but its date and version. The axes: the direction of
a port, its shape, how it is declared, what it is connected to, where its
drivers stand, their strengths and values, and the control tasks.
"""
import argparse
import random
import re
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

STRENGTHS = {'highz': 0, 'weak': 3, 'pull': 5, 'strong': 6, 'supply': 7}

# A signal is the set of the levels it can have (28.12): -7 for supply0 to 7
# for supply1, 0 for high impedance.


def driven(value, zero, one):
    """The levels of a driver with these strengths of 0 and of 1."""
    return {'0': {-zero}, '1': {one}, 'z': {0}, 'x': set(range(-zero, one + 1))}[value]


def meet(first, second, kind):
    """The levels of a net where two signals meet (28.12.1 to 28.12.4)."""
    levels = set()
    for a in first:
        for b in second:
            if abs(a) != abs(b):
                levels.add(a if abs(a) > abs(b) else b)
            elif a == b:
                levels.add(a)
            elif kind == 'wire':
                levels |= set(range(-abs(a), abs(a) + 1))
            else:
                levels.add(-abs(a) if kind == 'wand' else abs(a))
    return set(range(min(levels), max(levels) + 1))


def together(signals, kind):
    result = {0}
    for signal in signals:
        result = meet(result, signal, kind)
    return result


def value_of(levels):
    if levels == {0}:
        return 'z'
    if all(level < 0 for level in levels):
        return '0'
    return '1' if all(level > 0 for level in levels) else 'x'


def state(direction, outside, inside, held, kind):
    """The state character and the strengths of a bit (21.7.4.3)."""
    def shown(names, levels):
        return (dict(zip('01xz', names))[value_of(levels)], max(0, -min(levels)),
                max(0, max(levels)))
    if direction == 'input':
        return shown('DUNZ', held)
    if direction == 'output':
        return shown('LHXT', held)
    out, into = together(outside, kind), together(inside, kind)
    if value_of(meet(out, into, kind)) != value_of(held):
        return shown('01?F', held)
    if out == {0} and into == {0}:
        return ('f' if outside and inside else 'Z' if outside else 'T' if inside else 'F', 0, 0)
    if into == {0}:
        return shown('DUNZ', out)
    if out == {0}:
        return shown('LHXT', into)
    strong = [max(abs(level) for level in side) >= 5 for side in (out, into)]
    if strong == [True, False]:
        return shown('duNZ', out)
    if strong == [False, True]:
        return shown('lhXT', into)
    name = {'00': '0', '11': '1', 'xx': '?', '01': 'A', '0x': 'a', '10': 'B', '1x': 'b',
            'x0': 'C', 'x1': 'c'}[value_of(out) + value_of(into)]
    return name, max(0, -min(out), -min(into)), max(0, max(out), max(into))


# The shape of a port: how its type is written, its width and the range that
# the file gives it.
SHAPES = {
    'scalar': ('', 1, ''),
    'down': ('[3:0] ', 4, '[3:0]'),
    'up': ('[0:3] ', 4, '[0:3]'),
    'offset': ('[9:7] ', 3, '[9:7]'),
    'single': ('[5:5] ', 1, '1'),
    'rows': ('[1:0][2:0] ', 6, '[5:0]'),
    'wide': ('[69:0] ', 70, '[69:0]'),
}
# How a port is declared, and what it is connected to.
DECLARED = ('ansi', 'separate', 'renamed', 'joined', 'selected')
CONNECTED = ('net', 'part', 'pieces', 'open', 'value')
# Where the drivers of each side stand.
PLACES = ('module', 'child', 'generate')


class Port:
    """A port, its drivers on both sides, and the source that makes them."""

    def __init__(self, draw, number, direction, shape, declared, connected, place):
        self.name = f'p{number}'
        self.direction = direction
        self.kind = draw.choice(('wire', 'wire', 'wand', 'wor')) if direction == 'inout' else 'wire'
        dims, self.width, self.range = SHAPES[shape]
        if declared == 'joined' and self.width == 1:
            declared = 'renamed'
        self.connected = connected
        # The drivers of each side: [the register, strength0, strength1].
        self.outside, self.inside = [], []
        w = self.width
        inner = {'ansi': self.name, 'separate': self.name}.get(declared, f'n{number}')
        low = w // 2
        self.inner = f'{{{inner}_h, {inner}_l}}' if declared == 'joined' else inner
        # What the file calls it. A concatenated port has an entry for each of
        # its nets (21.7.4.2): the name, the range and the bits from the left.
        self.entries = [(self.name, self.range, slice(0, w))] if declared != 'joined' else [
            (f'{inner}_h', f'[{w - low - 1}:0]' if w - low > 1 else '1', slice(0, w - low)),
            (f'{inner}_l', f'[{low - 1}:0]' if low > 1 else '1', slice(w - low, w))]
        kind = self.kind
        self.listed = None
        if declared == 'ansi':
            self.header, self.items = f'{direction} {kind} {dims}{self.name}', []
        elif declared == 'separate':
            self.header = self.name
            self.items = [f'{direction} {dims}{self.name};', f'{kind} {dims}{self.name};']
        elif declared == 'renamed':
            self.header = f'.{self.name}({inner})'
            self.items = [f'{direction} {dims}{inner};', f'{kind} {dims}{inner};']
        elif declared == 'selected':
            # Some bits of a wider net: the range is that of the select.
            self.inner = f'{inner}[{w + 1}:2]'
            self.entries = [(self.name, f'[{w + 1}:2]' if w > 1 else '1', slice(0, w))]
            self.header = f'.{self.name}({self.inner})'
            self.items = [f'{direction} [{w + 2}:0] {inner};', f'{kind} [{w + 2}:0] {inner};']
        else:
            self.header = f'.{self.name}({{{inner}_h, {inner}_l}})'
            self.items = [f'{direction} [{w - low - 1}:0] {inner}_h;',
                          f'{direction} [{low - 1}:0] {inner}_l;',
                          f'{kind} [{w - low - 1}:0] {inner}_h;', f'{kind} [{low - 1}:0] {inner}_l;']
        # The same port in a list with directions (23.2.2.2), whose nets are
        # declared by themselves.
        if declared not in ('ansi', 'separate'):
            self.listed = (f'{direction} {self.header}', self.items[len(self.items) // 2:])
        # The net outside.
        net = f'w{number}'
        self.above = []
        if connected == 'value':
            self.above.append(f'logic [{w - 1}:0] v{number} = \'x;')
            self.connection = f'v{number} ^ {w}\'d1'
        elif connected == 'open':
            self.connection = ''
        elif connected == 'part':
            self.above.append(f'{kind} [{w + 4}:0] {net};')
            self.connection = f'{net}[{w + 1}:2]'
        elif connected == 'pieces' and w > 1:
            self.above += [f'{kind} [{w - low - 1}:0] {net}_h;', f'{kind} [{low - 1}:0] {net}_l;']
            self.connection = f'{{{net}_h, {net}_l}}'
        else:
            self.above.append(f'{kind} {dims}{net};')
            self.connection = net
        count = {'input': (1, 0), 'output': (0, 1)}.get(direction)
        if count is None:
            count = (draw.choice((0, 1, 1, 2)), draw.choice((0, 1, 1, 2)))
        if connected not in ('value', 'open'):
            for k in range(count[0]):
                self.driver(draw, self.above, self.outside, f'o{number}_{k}', self.connection, place)
        for k in range(count[1]):
            self.driver(draw, self.items, self.inside, f'i{number}_{k}', self.inner, place)

    def driver(self, draw, text, side, name, target, place):
        names = list(STRENGTHS)
        zero, one = draw.choice(names), draw.choice(names)
        if zero == one == 'highz':
            one = 'strong'
        w = self.width
        strengths = f'({zero}0, {one}1)'
        text.append(f'logic [{w - 1}:0] {name} = \'x;')
        if place == 'child':
            text.append(f'source_{zero}_{one} #({w}) at_{name}({name}, {target});')
        elif place == 'generate':
            text.append(f'if (1) begin : at_{name} assign {strengths} {target} = {name}; end')
        else:
            text.append(f'assign {strengths} {target} = {name};')
        side.append([name, STRENGTHS[zero], STRENGTHS[one], 'x' * w])

    def signals(self, bits):
        """The text of an entry's value: states, strengths of 0 and of 1."""
        rows = []
        for bit in range(self.width):
            outside = [driven(d[3][bit], d[1], d[2]) for d in self.outside]
            inside = [driven(d[3][bit], d[1], d[2]) for d in self.inside]
            if self.connected == 'value':
                outside = [driven(self.computed()[bit], 6, 6)]
            held = together(outside + inside, self.kind)
            rows.append(state(self.direction, outside, inside, held, self.kind))
        return 'p{} {} {}'.format(*(''.join(str(row[k]) for row in rows[bits]) for k in range(3)))

    def computed(self):
        bits = self.value
        return bits[:-1] + {'0': '1', '1': '0'}.get(bits[-1], 'x') if 'z' not in bits else \
            ''.join('x' if b == 'z' else b for b in bits[:-1]) + \
            {'0': '1', '1': '0'}.get(bits[-1], 'x')

    value = None

    def unknown(self, bits):
        """As $dumpportsoff writes it."""
        w = bits.stop - bits.start
        letter = {'input': 'N', 'output': 'X', 'inout': '?'}[self.direction]
        return f'p{letter * w} {"6" * w} {"6" * w}'


class File:
    """One extended VCD file of the model."""

    def __init__(self, name, call, scopes):
        self.name, self.call, self.scopes = name, call, scopes
        self.entries = [(port, bits) for _, ports in scopes for port in ports
                        for _, _, bits in port.entries]
        self.text, self.last, self.on, self.stamp = '', [], True, None

    def head(self):
        rows, code = ['$scope module top $end'], 0
        for name, ports in self.scopes:
            rows.append(f'$scope module {name} $end')
            for port in ports:
                for entry, span, _ in port.entries:
                    rows.append(f'$var port {span or 1} <{code} {entry} $end')
                    code += 1
            rows.append('$upscope $end')
        return (f'$version\n\tkirimasim\n\t{self.call}\n$end\n$timescale\n\t1 ns\n$end\n' +
                '\n'.join(rows) + '\n$upscope $end\n$enddefinitions $end\n')

    def time(self, now):
        if self.stamp != now:
            self.stamp = now
            self.text += f'#{now}\n'

    def section(self, now, name, unknown=False):
        self.time(now)
        values = [port.unknown(bits) if unknown else port.signals(bits)
                  for port, bits in self.entries]
        self.text += name + '\n' + ''.join(f'{v} <{k}\n' for k, v in enumerate(values)) + '$end\n'
        if not unknown:
            self.last = values

    def end_slot(self, now, controls):
        if not self.last:
            self.section(now, '$dumpports')
        elif self.on:
            for k, (port, bits) in enumerate(self.entries):
                value = port.signals(bits)
                if value != self.last[k]:
                    self.last[k] = value
                    self.time(now)
                    self.text += f'{value} <{k}\n'
        for control in controls:
            if control == 'off' and self.on:
                self.section(now, '$dumpportsoff', True)
                self.on = False
            elif control == 'on' and not self.on:
                self.section(now, '$dumpportson')
                self.on = True
            elif control == 'all' and self.on:
                self.section(now, '$dumpportsall')


def modules():
    """The sources with each pair of strengths."""
    text = []
    for zero in STRENGTHS:
        for one in STRENGTHS:
            if zero == one == 'highz':
                continue
            text.append(f'module source_{zero}_{one} #(int W = 1)(input logic [W-1:0] i, '
                        f'inout wire [W-1:0] o);\n  assign ({zero}0, {one}1) o = i;\nendmodule\n')
    return ''.join(text)


def design(seed, place, shape):
    draw = random.Random(seed)
    text, instances = [], []
    above, count = [], 0
    for name in ('one', 'two'):
        ports = []
        for direction in ('input', 'output', 'inout', 'inout', 'inout'):
            connected = draw.choice(CONNECTED if direction == 'input' else CONNECTED[:-1])
            ports.append(Port(draw, count, direction, shape if len(ports) % 2 else
                              draw.choice(list(SHAPES)), draw.choice(DECLARED), connected, place))
            count += 1
        # A port list is wholly of one style (23.2.2).
        if any(' ' in port.header.split('{')[0] for port in ports) and \
                any(' ' not in port.header.split('{')[0] for port in ports):
            for port in ports:
                if ' ' in port.header.split('{')[0]:
                    words = port.header
                    port.items = [words.replace(f' {port.kind} ', ' ', 1) + ';',
                                  words.split(' ', 1)[1] + ';'] + port.items
                    port.header = port.name
        # A list of ports with names of their own goes with either style.
        if all(port.listed for port in ports) and draw.random() < 0.6:
            for port in ports:
                port.items[:len(port.listed[1]) * 2] = port.listed[1]
                port.header = port.listed[0]
        text.append(f'module dev_{name}(' + ', '.join(port.header for port in ports) + ');\n  ' +
                    '\n  '.join(item for port in ports for item in port.items) + '\nendmodule\n')
        for port in ports:
            above += port.above
        above.append(f'dev_{name} {name}(' +
                     ', '.join(f'.{port.name}({port.connection})' for port in ports) + ');')
        instances.append((name, ports))
    every = [port for _, ports in instances for port in ports]
    for port in every:
        port.value = 'x' * port.width
    steps = []

    def change():
        port = draw.choice(every)
        rows = [(d, True) for d in port.outside] + [(d, False) for d in port.inside]
        bits = ''.join(draw.choice('0101xz') for _ in range(port.width))
        if port.connected == 'value':
            port.value = bits
            steps.append(f"v{port.name[1:]} = {port.width}'b{bits};")
        elif rows:
            row, outside = draw.choice(rows)
            row[3] = bits
            path = row[0] if outside else \
                next(name for name, ports in instances if port in ports) + '.' + row[0]
            steps.append(f"{path} = {port.width}'b{bits};")

    for _ in range(12):
        change()
    # One file for both instances, or one for each.
    names = draw.random() < 0.5
    files = []
    now = draw.choice((0, 3))
    if now:
        steps.append(f'#{now};')
    if draw.random() < 0.5:
        first, second = ('one', 'two') if draw.random() < 0.5 else ('two', 'one')
        call = f'$dumpports({first}, {second}, "both.evcd")'
        files.append(File('both.evcd', call, instances))
        steps.append(call + ';')
    else:
        for name, ports in instances:
            call = f'$dumpports({name}, "{name}.evcd")'
            files.append(File(f'{name}.evcd', call, [(name, ports)]))
            steps.append(call + ';')
    for step in range(16):
        controls = {file.name: [] for file in files}
        if step:
            for _ in range(draw.randint(1, 5)):
                change()
        for _ in range(draw.choice((0, 0, 0, 1, 1, 2)) if step else 0):
            what = draw.choice(('off', 'on', 'all', 'flush'))
            one = draw.choice(files).name if names and draw.random() < 0.7 else None
            steps.append(f'$dumpports{what}' + (f'("{one}");' if one else ';'))
            for file in files:
                if one in (None, file.name):
                    controls[file.name].append(what)
        for file in files:
            file.end_slot(now, controls[file.name])
        wait = draw.choice((1, 1, 2, 10))
        steps.append(f'#{wait};')
        now += wait
    source = ("`timescale 1ns/1ns\n" + modules() + ''.join(text) + 'module top;\n  ' +
              '\n  '.join(above) + '\n  initial begin\n    ' + '\n    '.join(steps) +
              '\n  end\nendmodule\n')
    return source, {file.name: file.head() + file.text + f'$vcdclose #{now} $end\n'
                    for file in files}


HEAD = '''$version
\tkirimasim
\t{call}
$end
$timescale
\t1 ns
$end
$scope module top $end
{scopes}
$upscope $end
$enddefinitions $end
'''


def fixed(call, scopes, body):
    return HEAD.format(call=call, scopes=scopes) + body


# (the design, the files and their text, a part of the messages or None)
FIXED = {
    # What no side of an inout port drives has no known direction, and is
    # named by its value: the pull or the charge of a net, a switch, a force.
    # A pullup is a primitive, and drives (21.7.4.3.2).
    'elsewhere': ('''
module pass(inout wire a, inout wire b, input wire on); tranif1 t(a, b, on); endmodule
module dut(inout wire up, inout tri1 one, inout trireg kept, inout wire through, inout wire held);
  logic r = 1'b1, s = 1'b1; assign kept = r; assign through = 1'bz; assign (weak0, weak1) held = s;
endmodule
module top;
  wire up, through, far; trireg kept; logic on = 1, f = 0;
  pullup p(up); assign far = f; pass y(through, far, on);
  dut u(up, , kept, through, );
  initial begin
    $dumpports(u, "a.evcd");
    #1 u.r = 1'bz; f = 1;
    #1 force u.held = 1'b0;
    #1 release u.held; on = 0;
  end
endmodule
''', {'a.evcd': fixed('$dumpports(u, "a.evcd")', '''$scope module u $end
$var port 1 <0 up $end
$var port 1 <1 one $end
$var port 1 <2 kept $end
$var port 1 <3 through $end
$var port 1 <4 held $end
$upscope $end''', '''#0
$dumpports
pU 0 5 <0
p1 0 5 <1
pH 0 6 <2
p0 6 0 <3
pH 0 3 <4
$end
#1
p1 0 2 <2
p1 0 6 <3
#2
p0 6 0 <4
#3
pT 0 0 <3
pH 0 3 <4
$vcdclose #3 $end
''')}, None),
    # Real ports have size 64 and no x; the ports of other types are left out.
    'types': ('''
typedef struct packed { logic [1:0] a; logic b; } pair_t;
typedef enum logic [1:0] { P, Q } name_t;
module dut(input real r, output var shortreal s, input pair_t t, output name_t e, input int i,
           input string text, input logic rows[2], output bit b);
  assign s = r / 4.0; assign e = Q; assign b = 1;
endmodule
module top;
  real r = 1.5; shortreal s; pair_t t = 3'b01x; name_t e; int i = 5; string text; logic rows[2];
  bit b;
  dut u(.*);
  initial begin
    $dumpports(u, "a.evcd");
    #1 r = -0.1;
    #1 $dumpportsoff; r = 3; t = 0;
    #1 $dumpportson;
  end
endmodule
''', {'a.evcd': fixed('$dumpports(u, "a.evcd")', '''$scope module u $end
$var port 64 <0 r $end
$var port 64 <1 s $end
$var port [2:0] <2 t $end
$var port [1:0] <3 e $end
$var port [31:0] <4 i $end
$var port 1 <5 b $end
$upscope $end''', f'''#0
$dumpports
r1.5 <0
r0.375 <1
pDUN 606 066 <2
pLH 60 06 <3
p{'D' * 29}UDU {'6' * 29}060 {'0' * 29}606 <4
pH 0 6 <5
$end
#1
r-0.1 <0
r-0.02500000037252903 <1
#2
r3 <0
r0.75 <1
pDDD 666 000 <2
$dumpportsoff
pNNN 666 666 <2
pXX 66 66 <3
p{'N' * 32} {'6' * 32} {'6' * 32} <4
pX 6 6 <5
$end
#3
$dumpportson
r3 <0
r0.75 <1
pDDD 666 000 <2
pLH 60 06 <3
p{'D' * 29}UDU {'6' * 29}060 {'0' * 29}606 <4
pH 0 6 <5
$end
$vcdclose #3 $end
''')}, None),
    # The instance that holds the call and dumpports.vcd, when none is named.
    # The scopes above and generate blocks go with the names of modules.
    'defaults': ('''
module dut(input wire a, output wire y);
  assign y = ~a;
  initial $dumpports;
endmodule
module mid(input wire a); if (1) begin : g
    for (genvar i = 0; i < 2; i++) begin : h if (i) begin : last wire y; dut u(a, y); end end
  end endmodule
module top;
  logic a = 0; mid m(a);
  initial #2 a = 1;
endmodule
''', {'dumpports.vcd': fixed('$dumpports', '''$scope module m $end
$scope module g.h[1].last.u $end
$var port 1 <0 a $end
$var port 1 <1 y $end
$upscope $end
$upscope $end''', '''#0
$dumpports
pD 6 0 <0
pH 0 6 <1
$end
#2
pU 0 6 <0
pL 6 0 <1
$vcdclose #2 $end
''')}, None),
    # A driver below the port is inside, one beside it outside, also when an
    # inner instance is the one dumped.
    'depth': ('''
module leaf(inout wire p); logic r = 1'b0; assign p = r; endmodule
module middle(inout wire p); leaf a(p); leaf b(p); endmodule
module top;
  wire n; middle m(n); logic r = 1'bz; assign n = r;
  initial begin
    $dumpports(m, m.a, "a.evcd");
    #1 m.b.r = 1'bz;
    #1 m.b.r = 1'b1; m.a.r = 1'bz;
    #1 r = 1'b0;
  end
endmodule
''', {'a.evcd': fixed('$dumpports(m, m.a, "a.evcd")', '''$scope module m $end
$var port 1 <0 p $end
$scope module a $end
$var port 1 <1 p $end
$upscope $end
$upscope $end''', '''#0
$dumpports
pL 6 0 <0
p0 6 0 <1
$end
#1
pL 6 0 <1
#2
pH 0 6 <0
pU 0 6 <1
#3
pA 6 6 <0
pN 6 6 <1
$vcdclose #3 $end
''')}, None),
    # The final time is written also while the dump is paused, and calls for
    # what the file does already are ignored.
    'paused': ('''
module dut(input wire a); endmodule
module top;
  logic a = 0; string name = "a.evcd"; bit [8*6:1] bits = "a.evcd";
  dut u(a);
  initial begin
    $dumpports(u, name);
    $dumpportson;
    #1 a = 1; $dumpportsoff(bits); $dumpportsoff; $dumpportsall;
    #1 a = 0; $dumpportsoff("a.evcd"); $dumpportson("another");
    #1 $finish(0);
  end
endmodule
''', {'a.evcd': fixed('$dumpports(u, name)', '''$scope module u $end
$var port 1 <0 a $end
$upscope $end''', '''#0
$dumpports
pD 6 0 <0
$end
#1
pU 0 6 <0
$dumpportsoff
pN 6 6 <0
$end
$vcdclose #3 $end
''')}, None),
    # A run that ends in the middle of a time slot has its changes, and a call
    # in that slot its file.
    'ended': ('''
module dut(input wire a, output logic y); assign y = a ? 1'bz : 1'b0; endmodule
module top;
  logic a = 0; wire y; dut u(a, y); dut v(a, );
  initial begin
    $dumpports(u, "a.evcd");
    #5 a = 1;
    $dumpportsall("a.evcd");
    #0 $finish(0);
  end
endmodule
''', {'a.evcd': fixed('$dumpports(u, "a.evcd")', '''$scope module u $end
$var port 1 <0 a $end
$var port 1 <1 y $end
$upscope $end''', '''#0
$dumpports
pD 6 0 <0
pL 6 0 <1
$end
#5
pU 0 6 <0
pT 0 0 <1
$dumpportsall
pU 0 6 <0
pT 0 0 <1
$end
$vcdclose #5 $end
''')}, None),
    # Later calls: at another time, of the same file, of the same scope.
    'calls': ('''
module dut(input wire a); endmodule
module top;
  logic a = 0; dut u(a); dut v(a); dut w(a);
  initial begin
    $dumpports(u, "a.evcd");
    $dumpports(v, "a.evcd");
    $dumpports(u, w, "c.evcd");
    #1 $dumpports(v, "d.evcd");
  end
endmodule
''', {'a.evcd': fixed('$dumpports(u, "a.evcd")', '''$scope module u $end
$var port 1 <0 a $end
$upscope $end''', '''#0
$dumpports
pD 6 0 <0
$end
$vcdclose #1 $end
''')}, ['an earlier call named this file', 'an earlier call named one of these scopes',
        'an earlier call ran at another time']),
    # A file that cannot be made is told of, and the run and the other files
    # go on.
    'unwritable': ('''
module dut(input wire a); endmodule
module top;
  logic a = 0; dut u(a); dut v(a);
  initial begin
    $dumpports(u, "missing/a.evcd");
    $dumpports(v, "b.evcd");
    #1 $dumpportsall;
  end
endmodule
''', {'b.evcd': fixed('$dumpports(v, "b.evcd")', '''$scope module v $end
$var port 1 <0 a $end
$upscope $end''', '''#0
$dumpports
pD 6 0 <0
$end
#1
$dumpportsall
pD 6 0 <0
$end
$vcdclose #1 $end
''')}, ['$dumpports cannot open the file "missing/a.evcd"']),
}
# What 21.7.3.1 does not allow.
REPORTED = {
    'twice': ('module dut(input wire a); endmodule module top; wire a; dut u(a); '
              'initial $dumpports(u, u); endmodule', "names the scope 'top.u' twice"),
}


def run(program, scratch, name, text, tier):
    """The exit code, the messages and the files that the run made."""
    place = Path(scratch) / f'{name}-{tier}'
    place.mkdir()
    (place / 'd.sv').write_text(text)
    done = subprocess.run([program, f'--tier={tier}', 'd.sv'], capture_output=True, text=True,
                          timeout=300, check=False, cwd=place)
    files = {}
    for path in sorted(place.glob('*.*')):
        if path.name == 'd.sv' or path.suffix not in ('.evcd', '.vcd'):
            continue
        found = path.read_text()
        # "day month date time year", and the version of kirimasim.
        found, dates = re.subn(r'\A\$date\n\t(Mon|Tue|Wed|Thu|Fri|Sat|Sun) [A-Z][a-z]{2} '
                               r'\d{1,2} \d\d:\d\d:\d\d \d{4}\n\$end\n', '', found)
        found, versions = re.subn(r'\A\$version\n\tkirimasim \S+\n', '$version\n\tkirimasim\n', found)
        files[path.name] = found if dates == versions == 1 else 'no date or version\n' + found
    told = ''.join(line for line in (done.stdout + done.stderr).splitlines(True)
                   if line.strip() and not line.startswith('kirimasim: info: '))
    return done.returncode, told, files


def limits(program, scratch):
    """$dumpportslimit ends a file with a comment near the limit (21.7.3.4)."""
    text = '''
module dut(input wire [7:0] a); endmodule
module top;
  logic [7:0] a = 0; dut u(a); dut v(a);
  initial begin
    $dumpports(u, "a.evcd"); $dumpports(v, "b.evcd");
    $dumpportslimit(1000%s);
    repeat (100) #1 a++;
  end
endmodule
'''
    failures = 0
    for case, name, limited in (('named', ', "a.evcd"', ('a.evcd',)),
                                ('every', '', ('a.evcd', 'b.evcd'))):
        code, messages, files = run(program, scratch, f'limit-{case}', text % name, 'vm')
        note = '$comment the dump limit of 1000 bytes was reached $end\n$vcdclose #100 $end\n'
        # The date and the version are not in what is compared.
        size = {file: len(found.removesuffix(note)) for file, found in files.items()}
        right = code == 0 and not messages and all(
            files[file].endswith(note) == (file in limited) and
            (800 < size[file] < 1000) == (file in limited) for file in ('a.evcd', 'b.evcd'))
        if not right:
            failures += 1
            print(f'limit-{case}: exit {code}, {size}, {messages[:300]}')
    return failures


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--kirimasim', required=True)
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('--count', type=int, default=6)
    args = parser.parse_args()
    args.kirimasim = str(Path(args.kirimasim).resolve())  # Each run has its own directory.
    designs = {f'fixed-{name}': row for name, row in FIXED.items()}
    for place in PLACES:
        for shape in SHAPES:
            for k in range(args.count):
                name = f'{place}-{shape}-{k}'
                designs[name] = (*design(name, place, shape), None)
    failures = 0
    with tempfile.TemporaryDirectory() as scratch:
        with ThreadPoolExecutor(args.jobs) as pool:
            waiting = []
            for name, (text, expected, messages) in designs.items():
                for tier in ('vm', 'native') if name.startswith('fixed') or name.endswith('-0') \
                        else ('vm',):
                    waiting.append((name, tier, text, expected, messages or [],
                                    pool.submit(run, args.kirimasim, scratch, name, text, tier)))
            for name, tier, text, expected, messages, job in waiting:
                code, told, files = job.result()
                if code == 0 and files == expected and all(m in told for m in messages) and \
                        bool(told) == bool(messages):
                    continue
                failures += 1
                print(f'{name} {tier}: exit {code}, files {sorted(files)}\n{told[:400]}')
                for file, right in expected.items():
                    got = files.get(file, '').split('\n')
                    want = right.split('\n')
                    at = next((i for i, pair in enumerate(zip(got, want)) if pair[0] != pair[1]),
                              min(len(got), len(want)))
                    if got != want:
                        time = next((w for w in reversed(want[:at + 1]) if w.startswith('#')), '')
                        print(f'  {file} line {at + 1} {time}: {got[at:at + 1]} for '
                              f'{want[at:at + 1]}')
        failures += limits(args.kirimasim, scratch)
        for name, (text, message) in REPORTED.items():
            code, told, files = run(args.kirimasim, scratch, f'reported-{name}', text, 'vm')
            if code != 2 or files or message not in told:
                failures += 1
                print(f'reported-{name}: exit {code}, {told[:300]}')
    print(f'{len(designs) + 2} designs and {len(REPORTED)} reports, {failures} failures')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
