#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Ranges of arrays in streaming concatenations (IEEE 1800-2023 11.4.14.4;
VALUE_SEMANTICS.md 8).

A design has arrays of one kind (fixed-size ones of both directions, with
bounds at zero and around it, dynamic arrays, queues, bounded queues) in one
place, each of bytes, of four-state values and of structures. Statements made
from a fixed seed pack and unpack some of their elements with every form of
range, by constants, variables, `$` and values that the same stream gives,
inside and outside the array, among other operands. What they give is worked
out here from the rules. Designs of their own end with an error, or show when a
range is evaluated and what waits for it.

axes: place x kind of array x element x form of range x bound x statement"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import itertools
import random
import subprocess
import sys
import tempfile
from pathlib import Path

# name: (dimension, indices from the left or None, the most elements)
KINDS = {
    'up': ('[0:7]', list(range(8)), 8),
    'down': ('[7:0]', list(range(7, -1, -1)), 8),
    'up_offset': ('[-2:5]', list(range(-2, 6)), 8),
    'down_offset': ('[5:-2]', list(range(5, -3, -1)), 8),
    'dynamic': ('[]', None, None),
    'queue': ('[$]', None, None),
    'bounded': ('[$:9]', None, 10),
}
# name: (type, width, the bits of a new element)
ELEMENTS = {
    'byte': ('byte', 8, '0' * 8),
    'logic': ('logic [2:0]', 3, 'x' * 3),
    'record': ('rec_t', 12, 'x' * 4 + '0' * 8),
}
PLACES = ('module', 'automatic', 'property', 'method', 'static', 'member', 'ref', 'interface',
          'package', 'associative', 'row')
OUTSIDE = 'the range of a stream names elements that its array does not have'


def blocks(bits, size, packing):
    """The blocks of << in reverse order: cut from the right to pack, from the left to unpack."""
    if not size:
        return bits
    cut = []
    if packing:
        for end in range(len(bits), 0, -size):
            cut.append(bits[max(0, end - size):end])
        return ''.join(cut)
    for start in range(0, len(bits), size):
        cut.append(bits[start:start + size])
    return ''.join(reversed(cut))


class Array:
    """One array of the design and its elements, by index."""

    def __init__(self, kind, element, name):
        self.dims, self.order, self.most = KINDS[kind]
        self.queue = self.dims.startswith('[$')
        self.type, self.width, self.new = ELEMENTS[element]
        self.element, self.name = element, name
        self.items = {}

    @property
    def down(self):
        return self.order is not None and self.order[0] > self.order[-1]

    def indices(self):
        return self.order if self.order is not None else range(len(self.items))

    def fill(self, rng):
        """Statements that give the array new elements."""
        self.items = {}
        count = len(self.order) if self.order else rng.randrange(0, 7)
        code = []
        for index in self.order or range(count):
            bits = self.known(''.join(rng.choice('01xz' if self.new[0] == 'x' else '01')
                                      for _ in range(self.width)))
            self.items[index] = bits
            value = f"{self.width}'b{bits}"
            if self.element == 'record':
                value = f"'{{4'b{bits[:4]}, 8'b{bits[4:]}}}"
            code.append(f'{self.name}.push_back({value});' if self.queue else
                        f'{self.name}[{index}] = {value};')
        if self.queue:
            code.insert(0, f'{self.name}.delete();')
        elif self.order is None:
            code.insert(0, f'{self.name} = new[{count}];')
        return ' '.join(code)

    def known(self, bits):
        """What an element keeps of the bits: a two-state part has no x or z."""
        return ''.join('0' if new == '0' and bit in 'xz' else bit
                       for new, bit in zip(self.new, bits))

    def read(self, index):
        return self.items.get(index, self.new)

    def grow(self, first):
        """Before elements from `first` are written."""
        if self.order is None:
            for index in range(len(self.items), first):
                if self.most is None or index < self.most:
                    self.items[index] = self.new

    def write(self, index, bits):
        if self.order is not None:
            if index in self.items:
                self.items[index] = self.known(bits)
        elif index < len(self.items) or (index == len(self.items) and
                                         (self.most is None or index < self.most)):
            self.items[index] = self.known(bits)

    def show(self):
        return f'show_{self.element}({self.name});', \
            f'{len(self.items)}:' + ''.join(' ' + self.read(k) for k in self.indices())


class Range:
    """A with range: its text, the statements before it, and its indices from the left."""

    def __init__(self, rng, array, constant, number, length=None):
        self.array, self.before, self.outside = array, [], False
        self.number = number  # of the variables that only this range has
        size = len(array.items)
        count = rng.choice((1, 2, 3) if constant else (0, 1, 2, 3, 4))
        if array.order:
            low = min(array.order) + rng.choice((0, 1, 2, 3, 4, -2, 6, 7))
        else:
            low = rng.choice((0, 0, 1, size, size + 2, max(size - 1, 0)))
        form = rng.choice(('colon', 'up', 'down', 'single'))
        if length is not None:
            form, count = rng.choice(('up', 'colon')), length[1]
        if form == 'single':
            count = 1
        if form == 'colon' and count == 0 and array.order:
            count = 1  # A fixed-size array has no empty range.
        if array.order is None and form == 'down':
            low = max(low, 0) if count else 1
        high = low + count - 1
        self.indices = list(range(low, high + 1))
        if array.down:
            self.indices.reverse()
        bound = self.fixed if constant else lambda value: self.variable(rng, value)
        if form == 'single':
            self.text = bound(low)
        elif form == 'colon':
            left, right = (high, low) if array.down else (low, high)
            if length is not None:
                # The field is unsigned; the sum may be negative.
                last = f"{low} + int'({length[0]}) - 1"
                left, right = (last, str(low)) if array.down else (str(low), last)
                self.text = f'{left}:{right}'
            else:
                self.text = f'{bound(left)}:{bound(right)}'
        else:
            # The width of a range of a fixed-size array is no constant zero.
            width = length[0] if length else bound(count) if count else f'n{number}'
            if width == f'n{number}':
                self.before.append(f'{width} = 0;')
            self.text = f'{bound(low)} +: {width}' if form == 'up' else f'{bound(high)} -: {width}'
        if array.order:
            self.outside = any(k not in array.items for k in self.indices)
        self.constant = not set(self.text) - set('0123456789 +-:')

    @staticmethod
    def fixed(value):
        return str(value)

    def variable(self, rng, value):
        if self.array.queue and rng.random() < 0.3:
            return f'$ + {value - len(self.array.items) + 1}'
        name, most = rng.choice((('i', 1 << 31), ('j', 1 << 31), ('b', 128), ('u', 16),
                                 ('w', 1 << 31)))
        name += str(self.number)
        if any(name == held.split()[0] for held in self.before) or value >= most or \
                (name[0] == 'u' and value < 0):
            return str(value)
        self.before.append(f'{name} = {value};')
        return name

    def operand(self):
        return f'{self.array.name} with [{self.text}]'


class Design:
    def __init__(self, place, kind, seed):
        self.rng = random.Random(f'{place} {kind} {seed}')
        self.place, self.kind = place, kind
        self.body, self.expected, self.errors, self.modules = [], [], 0, []
        path = {'module': 'a_{}', 'automatic': 'a_{}', 'property': 'o.a_{}', 'method': 'a_{}',
                'static': 'holder::a_{}', 'member': 's.a_{}', 'ref': 'a_{}',
                'interface': 'bus.a_{}', 'package': 'pkg::a_{}', 'associative': 'k_{}["x"]',
                'row': 'k_{}[1]'}[place]
        # A row is a packed value of an element: it has no structures.
        # A container of structures in a structure is not implemented yet.
        self.arrays = [Array(kind, e, path.format(e)) for e in ELEMENTS
                       if e != 'record' or (place != 'row' and
                                            (place != 'member' or KINDS[kind][1]))]

    def bits(self, count, four=True):
        return ''.join(self.rng.choice('0101xz' if four else '01') for _ in range(count))

    def operator(self):
        size = self.rng.choice((0, 0, 1, 3, 4, 8, 16))
        return size, ('>>' if size == 0 else '<<' if size == 1 else f'<< {size}')

    def fill(self, array):
        self.body.append(array.fill(self.rng))

    def pack(self):
        rng = self.rng
        items, stream, constant = [], '', rng.random() < 0.4
        for array in self.arrays:
            self.fill(array)
        for _ in range(rng.choice((1, 1, 2, 3))):
            if rng.random() < 0.25:
                bits = self.bits(rng.randrange(1, 9))
                items.append(f"{len(bits)}'b{bits}")
                stream += bits
                continue
            array = rng.choice(self.arrays)
            made = Range(rng, array, constant, len(items))
            self.body += made.before
            text, bits = made.operand(), ''.join(map(array.read, made.indices))
            if rng.random() < 0.2:
                size, operator = self.operator()
                text, bits = f'{{{operator}{{{text}}}}}', blocks(bits, size, True)
            items.append(text)
            stream += bits
        size, operator = self.operator()
        value = blocks(stream, size, True)
        text = f'{{{operator}{{{", ".join(items)}}}}}'
        if not value:
            constant = False
        way = rng.choice(('variable', 'variable', 'queue', 'argument'))
        if way == 'queue':
            value += '0' * (-len(value) % 4)
            self.body.append(f'nibbles = {text}; show_nibbles(nibbles);')
            self.expected.append(f'{len(value) // 4}:' + ''.join(
                ' ' + value[k:k + 4] for k in range(0, len(value), 4)))
            return
        value = value.ljust(200, '0')
        self.body.append(f'v = {text}; $display("%b", v);' if way == 'variable' else
                         f'print({text});')
        self.expected.append(value)

    def unpack(self):
        rng = self.rng
        constant, greedy = rng.random() < 0.4, rng.random() < 0.3
        chosen = rng.sample(self.arrays, rng.choice((1, 1, 2, len(self.arrays))))
        left, names, stream, writes, show = [], iter('xyzt'), '', [], []
        for array in chosen:
            self.fill(array)
        for array in chosen:
            length = None
            if not constant and rng.random() < 0.4:
                # The stream itself says how many elements follow.
                length = (f'len{len(left)}', rng.randrange(0 if array.order is None else 1, 5))
                left.append(length[0])
                stream += format(length[1], '03b')
                self.body.append(f'{length[0]} = 7;')
            elif rng.random() < 0.4:
                name, bits = next(names), self.bits(5)
                left.append(name)
                stream += bits
                show.append((f'$display("%b", {name});', bits))
            made = Range(rng, array, constant, len(left), length)
            self.body += made.before
            left.append(made.operand())
            bits = self.bits(len(made.indices) * array.width)
            stream += bits
            writes.append((array, made, bits))
            show.append(None)
        tail = ''
        if greedy:
            share = self.bits(4 * rng.randrange(0, 4))
            left.append('nibbles')
            stream += share
            show.append(('show_nibbles(nibbles);', f'{len(share) // 4}:' + ''.join(
                ' ' + share[k:k + 4] for k in range(0, len(share), 4))))
        if rng.random() < 0.4:
            name, tail = next(names), self.bits(5)
            left.append(name)
            stream += tail
            show.append((f'$display("%b", {name});', tail))
        size, operator = self.operator()
        spare = self.bits(rng.randrange(0, 4) if greedy else rng.choice((0, 0, 3, 11)))
        # What the standard leaves open: VALUE_SEMANTICS.md 8 takes the bits
        # that are used from the left end when the ranges are constants, and
        # reorders all of them otherwise.
        used = all(made.constant for _, made, _ in writes)
        if greedy and not used:
            spare = ''
        if used:
            source = blocks(stream, size, True) + spare
        else:
            source = blocks(stream + spare, size, True)
        if not source:
            source = '0'
            if not used and size:
                stream = '0'
        text = f'{{{operator}{{{", ".join(left)}}}}}'
        self.body.append(f"{text} = {len(source)}'b{source};")
        arrays = iter(writes)
        for item in show:
            if item is not None:
                self.body.append(item[0])
                self.expected.append(item[1])
                continue
            array, made, bits = next(arrays)
            array.grow(made.indices[0] if made.indices else 0)
            for k, index in enumerate(made.indices):
                array.write(index, bits[k * array.width:(k + 1) * array.width])
            self.errors += made.outside
            code, text = array.show()
            self.body.append(code)
            self.expected.append(text)

    def held(self):
        """A nonblocking assignment."""
        rng = self.rng
        array = rng.choice(self.arrays)
        if array.order is None or self.place in ('automatic', 'ref', 'method', 'row'):
            return  # Nothing that a nonblocking assignment may write (10.4.2).
        self.fill(array)
        low, count = rng.randrange(0, 5), rng.randrange(1, 4)
        indices = array.order[low:low + count]
        bits = self.bits(count * array.width)
        text = f'{array.name} with [{indices[0]}:{indices[-1]}]'
        self.body.append(f"{{>>{{{text}}}}} <= {len(bits)}'b{bits}; #1;")
        for k, index in enumerate(indices):
            array.write(index, bits[k * array.width:(k + 1) * array.width])
        code, shown = array.show()
        self.body.append(code)
        self.expected.append(shown)

    def source(self, steps):
        for _ in range(steps):
            self.pack()
            self.unpack()
        self.held()
        dims = KINDS[self.kind][0]
        arrays = ' '.join(f'{ELEMENTS[a.element][0]} a_{a.element}{dims};' for a in self.arrays)
        lines = ['typedef struct { logic [3:0] n; byte b; } rec_t;']
        lines += [f'typedef {ELEMENTS[e][0]} {e}_t{dims};' for e in ELEMENTS]
        shows = []
        for element in ELEMENTS:
            value = '%b%b", a[k].n, a[k].b' if element == 'record' else '%b", a[k]'
            shows.append(f'task automatic show_{element}(const ref {element}_t a); '
                         f'$write("%0d:", $size(a)); foreach (a[k]) $write(" {value}); '
                         '$display(""); endtask')
        shows.append('task automatic show_nibbles(input logic [3:0] a[$]); $write("%0d:", '
                     'a.size()); foreach (a[k]) $write(" %b", a[k]); $display(""); endtask')
        shows.append('task automatic print(input logic [199:0] a); $display("%b", a); endtask')
        names = [f'{n}{k}' for n in 'ijbuwn' for k in range(8)]
        kinds = {'i': 'int', 'j': 'int', 'b': 'byte', 'u': 'logic [3:0]', 'w': 'longint',
                 'n': 'int'}
        variables = ' '.join(f'{kinds[n[0]]} {n};' for n in names) + \
            ' ' + ' '.join(f'bit [2:0] len{k};' for k in range(8)) + \
            ' logic [4:0] x, y, z, t; logic [199:0] v; logic [3:0] nibbles[$];'
        body = '\n    '.join(self.body)
        if self.place == 'package':
            lines = [f'package pkg; {lines[0]} {arrays} endpackage', 'import pkg::*;', *lines[1:]]
        if self.place == 'interface':
            lines += [f'interface holder; {arrays} endinterface']
        if self.place in ('property', 'method', 'static'):
            static = arrays.replace('; ', '; static ')
            lines += ['class holder;',
                      f'  {"static " + static if self.place == "static" else arrays}']
            if self.place == 'method':
                lines += [f'  {s}' for s in shows]
                lines += ['  task run();', f'    {variables}', f'    {body}', '  endtask']
            lines += ['endclass']
        lines += ['module top;']
        if self.place == 'method':
            return '\n'.join([*lines, 'holder o = new; initial o.run();', 'endmodule']) + '\n'
        lines += [f'  {s}' for s in shows]
        here = {'module': arrays, 'property': 'holder o = new;', 'interface': 'holder bus();',
                'member': f'struct {{ {arrays} }} s;'}.get(self.place, '')
        if self.place == 'associative':
            here = ' '.join(f'{a.element}_t k_{a.element}[string];' for a in self.arrays)
        if self.place == 'row':
            here = ' '.join(f'{a.element}_t k_{a.element}[$];' for a in self.arrays)
            body = '\n    '.join(f'k_{a.element} = {{r_{a.element}, r_{a.element}, '
                                 f'r_{a.element}}};' for a in self.arrays) + '\n    ' + body
            here += ' ' + ' '.join(f'{a.element}_t r_{a.element};' for a in self.arrays)
        lines += [f'  {here}']
        if self.place in ('automatic', 'ref'):
            formal = '' if self.place == 'automatic' else ', '.join(
                f'ref {a.element}_t a_{a.element}' for a in self.arrays)
            lines += [f'  task automatic run({formal});',
                      f'    {arrays if self.place == "automatic" else ""} {variables}',
                      f'    {body}', '  endtask']
            if self.place == 'ref':
                lines += ['  ' + ' '.join(f'{a.element}_t v_{a.element};' for a in self.arrays)]
            actual = '' if self.place == 'automatic' else ', '.join(
                f'v_{a.element}' for a in self.arrays)
            body = f'run({actual});'
        else:
            lines += [f'  {variables}']
        return '\n'.join([*lines, '  initial begin', f'    {body}', '  end', 'endmodule']) + '\n'


# When a range is evaluated, and what waits for it.
BEHAVIOUR = '''
module top;
  byte m[0:7], got[0:3], put[0:3]; byte q[$]; int i, n, calls, runs; logic [15:0] y, z, r, src;
  assign y = {>>{m with [i +: 2]}};
  always_comb z = {<<8{m with [i:i + 1]}};
  function logic [15:0] get(); return {>>{m with [i +: 2]}}; endfunction
  always_comb r = get();
  always_comb begin got = '{default: 0}; {>>{got with [i +: 2]}} = src; end
  function void store(logic [15:0] v); {>>{put with [i +: 2]}} = v; endfunction
  always_comb begin runs++; store(src); end
  function automatic int next(int by); calls++; return by; endfunction
  function automatic string text(byte a[], int from); return string'({>>{a with [from +: 2]}});
  endfunction
  initial begin
    for (int k = 0; k < 8; k++) m[k] = byte'(8'h41 + k);
    src = 16'h1234; #1 $display("%h %h %h %p %p", y, z, r, got, put);
    i = 2; #1 $display("%h %h %h %p %p", y, z, r, got, put);
    m[3] = 8'h61; #1 $display("%h %h %h %0d", y, z, r, runs);
    // Once for each evaluation, and the source before the range.
    y0: begin
      logic [23:0] v;
      v = {>>{m with [next(1) +: next(3)]}}; $display("%h %0d", v, calls);
      {>>{q with [next(q.size()) +: next(2)]}} = v[15:0]; $display("%p %0d", q, calls);
      {>>{n, q with [n:n + 1]}} = 48'h1_1122; $display("%p", q);
      {>>{q with [n:n], n}} = 40'h33_0000_0000; $display("%p %0d", q, n);
      i = 5; {>>{m with [i:i]}} = {>>{m with [0:0]}}; $display("%h", m[5]);
    end
    m[0:1] <= '{1, 2}; {>>{m with [2:3]}} <= #2 16'h0708; i = 3;
    #1 $display("%p", m); #2 $display("%p", m);
    $display("%s %s", text('{8'h68, 8'h69, 8'h21}, 0), text('{8'h68, 8'h69, 8'h21}, 1));
  end
endmodule
'''
BEHAVED = '''4142 4241 4142 '{18, 52, 0, 0} '{18, 52, 0, 0}
4344 4443 4344 '{0, 0, 18, 52} '{18, 52, 18, 52}
4361 6143 4361 2
424361 2
'{67, 97} 4
'{67, 17, 34}
'{67, 51, 34} 0
41
'{1, 2, 67, 97, 69, 65, 71, 72}
'{1, 2, 7, 8, 69, 65, 71, 72}
hi i!
'''

# What ends the run: (declarations, statement, words of the diagnostic).
ENDS = [
    ('byte q[$] = \'{1, 2}; logic [3:0] u = 4\'b0x01;', 'v = {>>{q with [u:3]}};',
     'has an unknown bound'),
    ('byte a[0:3]; logic [3:0] u = 4\'bz001;', '{>>{a with [0 +: u]}} = 32\'h1;',
     'has an unknown bound'),
    ('byte q[$] = \'{1, 2}; int i = -1;', 'v = {>>{q with [i:1]}};', 'has a negative index'),
    ('byte d[];', '{>>{d with [-1]}} = 8\'h1;', 'has a negative index'),
    ('byte d[]; int i = 1;', '{>>{d with [i -: 3]}} = 24\'h1;', 'has a negative index'),
    ('byte a[0:3]; int i = 3;', 'v = {>>{a with [i:1]}};', 'runs against its array'),
    ('byte a[3:0]; int i = 1;', '{>>{a with [i:2]}} = 16\'h1;', 'runs against its array'),
    ('byte q[$]; int i = -2;', 'v = {>>{q with [0 +: i]}};', 'has a negative width'),
    ('byte q[$]; int unsigned i = 32\'hffff_fff0;', '{>>{q with [i]}} = 8\'h1;',
     'has too many elements'),
    ('byte q[$]; longint i = 64\'h1_0000_0000;', 'v = {>>{q with [0 +: i]}};',
     'has too many elements'),
    ('byte q[$]; bit [70:0] i = 71\'h40_0000_0000_0000_0000;', 'v = {>>{q with [0:i]}};',
     'has too many elements'),
    ('byte d[]; int i = 3; byte x;', '{>>{d with [0 +: i], x}} = 24\'h1;',
     'has fewer bits than its targets need'),
]
# What is reported before the run.
REJECTED = [
    ('byte a[0:3];', 'v = {>>{a with [3:1]}};', 'is reversed'),
    # The bounds are part of what a function does (16.6).
    ('int n; bit c; function int bump(); return n++; endfunction '
     'function automatic bit f(); byte a[0:3]; {>>{a with [bump()]}} = 8\'h1; return a[0][0]; '
     'endfunction assert property (@(posedge c) f());', '',
     "function 'f' is called in a concurrent assertion but writes 'n'"),
]


def ways(args, source, saved):
    """The design run by the VM, with native code and, if `saved`, from its SIR."""
    with tempfile.TemporaryDirectory() as folder:
        def run(*form):
            return subprocess.run([args.kirimasim.resolve(), *form], cwd=folder, text=True,
                                  capture_output=True, timeout=300)
        Path(folder, 'design.sv').write_text(source)
        yield run('--tier=vm', 'design.sv')
        yield run('--tier=auto', 'design.sv')
        if saved:
            Path(folder, 'design.sir').write_text(run('--dump-sir=1', 'design.sv').stdout)
            yield run('--load-sir=design.sir')


def compare(name, expected, errors, made):
    """What is wrong with a run that should print these lines and report so many errors."""
    wrong = [f'- {want}\n+ {got}' for want, got in
             itertools.zip_longest(expected, made.stdout.splitlines()) if want != got]
    reported = made.stderr.count(OUTSIDE)
    if not wrong and not made.returncode and reported == errors == made.stderr.count(' error:'):
        return None
    lines = [line for line in made.stderr.splitlines() if ' error: ' in line]
    return '\n'.join([f'{name}: exit {made.returncode}, {reported} errors for {errors}',
                      *wrong[:3], *lines[:4]])


def check(args, place, kind, seed):
    design = Design(place, kind, seed)
    source = design.source(args.steps)
    for made in ways(args, source, seed == 0):
        failure = compare(f'{place} {kind} {seed}', design.expected, design.errors, made)
        if failure:
            if args.keep:
                Path(args.keep, f'{place}_{kind}_{seed}.sv').write_text(source)
            return failure
    return None


def behaves(args):
    failures = (compare('behaviour', BEHAVED.splitlines(), 2, made)
                for made in ways(args, BEHAVIOUR, True))
    return next(filter(None, failures), None)


def ends(args, case):
    declarations, statement, words = case
    source = (f'module top; {declarations} logic [63:0] v; initial begin {statement} '
              '$display("after"); end endmodule\n')
    for made in ways(args, source, case in ENDS):
        if made.returncode != 2 or words not in made.stderr or 'after' in made.stdout:
            return f'{source}exit {made.returncode}\n{made.stderr[-600:]}'
    return None


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', type=Path, required=True)
    parser.add_argument('--seeds', type=int, default=2)
    parser.add_argument('--steps', type=int, default=12)
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('--keep', metavar='FOLDER', help='where to write the designs that fail')
    parser.add_argument('--print', metavar=('PLACE', 'KIND'), nargs=2)
    args = parser.parse_args()
    if args.print:
        print(Design(*args.print, 0).source(args.steps))
        return 0
    cases = [(place, kind, seed) for place in PLACES for kind in KINDS for seed in range(args.seeds)
             if place not in ('row', 'associative')
             # A row has a fixed size; rows in associative arrays are not implemented yet.
             or (KINDS[kind][1] is not None) == (place == 'row')]
    with ThreadPoolExecutor(args.jobs) as pool:
        failures = [f for f in pool.map(lambda case: check(args, *case), cases) if f]
        failures += [f for f in pool.map(lambda case: ends(args, case), ENDS + REJECTED) if f]
    failures += filter(None, [behaves(args)])
    for failure in failures:
        print(failure, file=sys.stderr)
    total = len(cases) + len(ENDS) + len(REJECTED) + 1
    print(f'stream ranges: {total - len(failures)}/{total} designs')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
