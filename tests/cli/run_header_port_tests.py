#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Ports that the header of a module gives as .p(expression).

IEEE 1800-2023 23.2.2.1 and 23.2.2.2: such a port connects to the nets or
variables of the module that its expression names, whole, in part, by a member
or several of them in a concatenation. Its type is the self-determined type of
the expression. Random designs cross the direction, the form of the expression,
what it names, the style of the header, what the instance connects and where
the instance stands; the expected values come from a model of the bits here,
not from a simulator.
"""

import argparse
import concurrent.futures
import pathlib
import random
import subprocess
import sys
import tempfile

TYPES = ('  typedef struct packed { logic [1:0] a; logic [2:0] b; } pair_t;\n'
         '  typedef struct { logic [3:0] a; logic [2:0] b; } loose_t;\n')
FORMS = ('whole', 'slice', 'up', 'bit', 'member', 'element', 'object', 'pieces', 'nested')
STYLES = ('ansi', 'separate')
CONNECTIONS = ('net', 'part', 'pieces', 'variable', 'wider', 'narrower', 'open')
PLACES = ('module', 'array', 'generate', 'child')


def resolve(*drivers):
    """The bits of a wire with these strong drivers (6.6.1)."""
    out = ''
    for bits in zip(*drivers):
        given = {bit for bit in bits if bit != 'z'}
        out += 'z' if not given else given.pop() if len(given) == 1 else 'x'
    return out


class Signal:
    """A net or variable of the module: its declaration, and its bits from the
    left, of which `value` is the model."""

    def __init__(self, draw, name, kind, direction, style):
        self.name, self.kind, self.signed, self.style = name, kind, False, style
        net = direction == 'inout' or draw.random() < 0.5
        self.net = net
        lead = 'wire' if net else 'logic'
        if kind == 'vector':
            left, right = draw.choice(((7, 4), (3, 0), (0, 5), (2, 6), (5, 0)))
            self.signed = draw.random() < 0.3
            self.left, self.right = left, right
            self.width = abs(left - right) + 1
            sign = 'signed ' if self.signed else ''
            self.type = f'{"wire " if net else "logic "}{sign}[{left}:{right}]'
            self.item = f'{self.type} {name};'
            self.port = f'{direction} {self.type} {name};'
        elif kind == 'packed':
            self.width, self.item = 5, f'{"wire " if net else ""}pair_t {name};'
            self.port = f'{direction} {"wire " if net else ""}pair_t {name};'
        elif kind == 'loose':
            self.width, self.item = 7, f'{"wire " if net else ""}loose_t {name};'
            self.port = f'{direction} {"wire " if net else ""}loose_t {name};'
        else:
            self.width, self.item = 12, f'{lead} [3:0] {name} [0:2];'
            self.port = f'{direction} {lead} [3:0] {name} [0:2];'
        if style == 'separate':
            self.item = self.port

    def select(self, draw, form):
        """An expression of this form and the positions of its bits."""
        n = self.name
        if form == 'member':
            return draw.choice(((f'{n}.a', range(0, 2)), (f'{n}.b', range(2, 5))) if
                               self.kind == 'packed' else
                               ((f'{n}.a', range(0, 4)), (f'{n}.b', range(4, 7))))
        if form == 'element':
            i = draw.randrange(3)
            if self.style == 'ansi' and draw.random() < 0.4:
                return f'{n}[{i}][2:1]', range(i * 4 + 1, i * 4 + 3)
            return f'{n}[{i}]', range(i * 4, i * 4 + 4)
        if form in ('whole', 'object'):
            return n, range(self.width)
        step = 1 if self.left <= self.right else -1
        first = draw.randrange(self.width)
        if form == 'bit':
            return f'{n}[{self.left + step * first}]', range(first, first + 1)
        last = draw.randrange(first, self.width)
        a, b = self.left + step * first, self.left + step * last
        if form == 'up':
            return (f'{n}[{min(a, b)}+:{last - first + 1}]' if draw.random() < 0.5 else
                    f'{n}[{max(a, b)}-:{last - first + 1}]'), range(first, last + 1)
        return f'{n}[{a}:{b}]', range(first, last + 1)


KIND = {'whole': 'vector', 'slice': 'vector', 'up': 'vector', 'bit': 'vector'}


class Port:
    """A port, the signals behind it and what is connected to it."""

    def __init__(self, draw, number, direction, form, style, connection, place):
        self.number, self.direction = number, direction
        self.signals, self.bits, texts = [], [], []

        # In a list without directions slang takes one select and no member,
        # though a constant_select has any number of them (A.1.3).
        simple = [one for one in FORMS[:6] if one != 'member' or style == 'ansi']
        if form == 'member' and style != 'ansi':
            form = 'element'

        def one(form):
            kind = KIND.get(form) or draw.choice(
                {'member': ('packed', 'loose'), 'object': ('loose', 'array')}.get(form, ('array',)))
            signal = Signal(draw, f'n{number}_{len(self.signals)}', kind, direction, style)
            text, bits = signal.select(draw, form)
            self.signals.append(signal)
            self.bits += [(signal, bit) for bit in bits]
            return text, signal.signed and form == 'whole'

        if form == 'pieces':
            texts = [one(draw.choice(simple))[0] for _ in range(draw.choice((2, 3)))]
            self.expression, signed = '{' + ', '.join(texts) + '}', False
        elif form == 'nested':
            texts = [one(draw.choice(simple))[0] for _ in range(3)]
            self.expression, signed = f'{{{texts[0]}, {{{texts[1]}, {texts[2]}}}}}', False
        else:
            self.expression, signed = one(form)
        self.width = len(self.bits)
        self.signed = signed
        self.copies = 2 if place == 'array' else 1
        # What is outside: `outer` bits for each copy. A whole structure or
        # array connects to one of the same type (23.3.3).
        if form == 'object' and connection != 'open':
            connection = 'variable' if connection == 'variable' else 'net'
        if direction == 'inout' and connection in ('variable', 'wider', 'narrower'):
            connection = 'net'
        if self.copies == 2 and connection in ('wider', 'narrower', 'variable'):
            connection = 'net'
        if connection == 'narrower' and self.width == 1:
            connection = 'wider'
        self.connection = connection
        self.outer = self.width + {'wider': 2, 'narrower': -1}.get(connection, 0)
        self.outer_signed = connection in ('wider', 'narrower') and draw.random() < 0.5
        total = self.outer * self.copies
        o, sign = f'o{number}', 'signed ' if self.outer_signed else ''
        lead = 'logic' if connection == 'variable' else 'wire'
        if connection == 'part':
            self.above, self.actual = f'wire [{total + 1}:0] {o};', f'{o}[{total}:1]'
        elif connection == 'pieces' and total > 1:
            self.above = f'wire [{total - 2}:0] {o}_h; wire {o}_l;'
            self.actual = f'{{{o}_h, {o}_l}}'
        elif connection == 'open':
            self.above, self.actual = f'wire [{total - 1}:0] {o};', ''
        else:
            self.above, self.actual = f'{lead} {sign}[{total - 1}:0] {o};', o
        self.total = total
        # The outside by its packed parts, from the left.
        self.seen = [(self.actual or o, total)]
        if form == 'object' and connection != 'open':
            wire = '' if connection == 'variable' else 'wire '
            if self.signals[0].kind == 'loose':
                self.above = f'{wire}loose_t {o};'
                self.seen = [(f'{o}.a', 4), (f'{o}.b', 3)]
            else:
                self.above = f'{wire or "logic "}[3:0] {o} [0:2];'
                self.seen = [(f'{o}[{i}]', 4) for i in range(3)]


class Case:
    def __init__(self, seed):
        draw = random.Random(seed)
        self.style, self.place = draw.choice(STYLES), draw.choice(PLACES)
        # A list without directions takes one concatenation of references and
        # no other (A.1.3).
        forms = FORMS if self.style == 'ansi' else FORMS[:-1]
        if self.place == 'array':
            forms = [form for form in forms if form != 'object']
        self.ports = [Port(draw, i, draw.choice(('input', 'output', 'inout')), draw.choice(forms),
                           self.style, draw.choice(CONNECTIONS), self.place)
                      for i in range(draw.choice((1, 2, 3)))]
        self.copies = 2 if self.place == 'array' else 1
        # What an open input port has (22.9); one of several signals in a list
        # with directions is reported as unsupported.
        self.pull = draw.choice(('', '', '0', '1'))
        if any(port.connection == 'open' and port.direction == 'input' and
               (port.expression[0] == '{' or port.signals[0].kind in ('array', 'loose'))
               for port in self.ports):
            self.pull = ''
        self.steps = []
        for _ in range(3):
            step = {}
            for port in self.ports:
                alphabet = '0011xz'
                for signal in port.signals:
                    for copy in range(self.copies):
                        step[(signal, copy)] = ''.join(
                            draw.choice(alphabet) for _ in range(signal.width))
                step[port] = ''.join(draw.choice(alphabet) for _ in range(port.total))
            self.steps.append(step)
        self.source, self.expected = self.design(), self.model()

    def design(self):
        header, body, instance = [], [], []
        for port in self.ports:
            lead = f'{port.direction} ' if self.style == 'ansi' else ''
            header.append(f'{lead}.p{port.number}({port.expression})')
            instance.append(f'.p{port.number}({port.actual})')
            for signal in port.signals:
                body.append(signal.item)
                if port.direction == 'input':
                    continue
                body.append(f'logic [{signal.width - 1}:0] r_{signal.name};')
                if signal.kind == 'vector' or signal.kind == 'packed':
                    pairs = [(signal.name, f'r_{signal.name}')]
                elif signal.kind == 'loose':
                    pairs = [(f'{signal.name}.a', f'r_{signal.name}[6:3]'),
                             (f'{signal.name}.b', f'r_{signal.name}[2:0]')]
                else:
                    pairs = [(f'{signal.name}[{i}]', f'r_{signal.name}[{11 - 4 * i}:{8 - 4 * i}]')
                             for i in range(3)]
                body += [f'assign {a} = {b};' for a, b in pairs]
        lines = ['package types;', TYPES + 'endpackage']
        lines.append(f'module dev import types::*; ({", ".join(header)});')
        lines += ['  ' + line for line in body] + ['endmodule']
        if self.pull:
            lines = [f'`unconnected_drive pull{self.pull}'] + lines + ['`nounconnected_drive']
        name = {'module': 'u', 'array': 'u [1:0]', 'generate': 'u', 'child': 'u'}[self.place]
        call = f'dev {name}({", ".join(instance)});'
        above = [port.above for port in self.ports]
        for port in self.ports:
            if port.direction == 'output':
                continue
            above += [f'logic [{port.total - 1}:0] q{port.number};']
            if port.connection != 'open':
                left = port.total
                for text, width in port.seen:
                    above.append(f'assign {text} = q{port.number}[{left - 1}:{left - width}];')
                    left -= width
        path = {'module': 'u', 'generate': 'g.u', 'child': 'm.u'}.get(self.place, 'u')
        if self.place == 'generate':
            call = f'if (1) begin : g {call} end'
        if self.place == 'child':
            lines += ['module middle import types::*; ();'] + ['  ' + line for line in above] + \
                     [f'  {call}', 'endmodule', 'module top;', '  middle m();']
        else:
            lines += ['module top import types::*; ();'] + ['  ' + line for line in above] + [f'  {call}']
        outer = 'm.' if self.place == 'child' else ''
        lines.append('  initial begin')
        for step in self.steps:
            for port in self.ports:
                if port.direction != 'output':
                    lines.append(f"    {outer}q{port.number} = {port.total}'b{step[port]};")
                if port.direction != 'input':
                    for signal in port.signals:
                        for copy in range(self.copies):
                            at = path + (f'[{copy}]' if self.copies == 2 else '')
                            lines.append(f"    {at}.r_{signal.name} = "
                                         f"{signal.width}'b{step[(signal, copy)]};")
            lines.append('    #1;')
            for port in self.ports:
                seen = ', '.join(text for text, _ in port.seen)
                if outer:
                    seen = seen.replace('o', 'm.o')
                lines.append(f'    $display("o{port.number} {"%b" * len(port.seen)}", {seen});')
                for signal in port.signals:
                    for copy in range(self.copies):
                        at = path + (f'[{copy}]' if self.copies == 2 else '') + '.' + signal.name
                        parts = {'loose': [f'{at}.a', f'{at}.b'],
                                 'array': [f'{at}[{i}]' for i in range(3)]}.get(signal.kind, [at])
                        lines.append(f'    $display("{signal.name} {"%b" * len(parts)}", '
                                     f'{", ".join(parts)});')
        lines += ['  end', 'endmodule']
        return '\n'.join(lines) + '\n'

    @staticmethod
    def fit(bits, width, signed):
        """An assignment's conversion to a width (10.7)."""
        if width <= len(bits):
            return bits[len(bits) - width:]
        return (bits[0] if signed else '0') * (width - len(bits)) + bits

    def model(self):
        lines = []
        for step in self.steps:
            for port in self.ports:
                outside, inside = '', []
                for copy in range(self.copies):
                    # Element [1] of the array is on the left (23.3.3.5).
                    slot = self.copies - 1 - copy
                    given = step[port][slot * port.outer:(slot + 1) * port.outer]
                    values = {signal: list(step[(signal, copy)]) for signal in port.signals}
                    if port.direction == 'input':
                        for signal in port.signals:
                            values[signal] = ['z' if signal.net else 'x'] * signal.width
                        now = given
                        if port.connection == 'open':
                            # A variable keeps its initial value (23.3.3.2).
                            now = 'z' * port.outer
                            for signal, bit in port.bits if self.pull else ():
                                if signal.net:
                                    values[signal][bit] = self.pull
                        else:
                            bits = self.fit(given, port.width, port.outer_signed)
                            for (signal, bit), value in zip(port.bits, bits):
                                values[signal][bit] = value
                    elif port.direction == 'output':
                        bits = ''.join(values[signal][bit] for signal, bit in port.bits)
                        now = self.fit(bits, port.outer, port.signed)
                        if port.connection == 'open':
                            now = 'z' * port.outer
                    else:
                        bits = ''.join(values[signal][bit] for signal, bit in port.bits)
                        now = 'z' * port.outer
                        if port.connection != 'open':
                            now = bits = resolve(bits, given)
                        for (signal, bit), value in zip(port.bits, bits):
                            values[signal][bit] = value
                    outside = now + outside
                    inside.append(values)
                lines.append(f'o{port.number} {outside}')
                for signal in port.signals:
                    lines += [f'{signal.name} {"".join(values[signal])}' for values in inside]
        return '\n'.join(lines) + '\n'


# What the random designs have not: a delay and strengths.
FIXED = {
    # An inout port of a part of a net with a delay joins the undelayed bits;
    # the net keeps its delay (23.3.3; UNSPECIFIED_BEHAVIOR.md O16).
    'delay': ('''module d(.p(v[3:0]));
  inout [7:0] v; wire [7:0] #3 v;
  logic [7:0] r = 8'h00;
  assign v = r;
endmodule
module top;
  wire [7:0] o;
  d u(o);
  initial begin
    #5 $display("%b %b", o, u.v);
    u.r = 8'h5a;
    #1 $display("%b %b", o, u.v);
    #3 $display("%b %b", o, u.v);
  end
endmodule
''', 'zzzz0000 00000000\nzzzz1010 00000000\nzzzz1010 01011010\n'),
    # Strengths pass a port of a part as they pass one that is connected to a
    # part: the nets are joined (23.3.3.7). Nets of different signedness stay
    # apart, with a strong driver between them (SIR_SPEC.md 3.5).
    'strength': ('''module inner(output .p(v[5:2]), input .q({w[0], w[6:4]}));
  wire [7:0] v, w;
  assign (pull0, pull1) v = 8'hff;
  initial #1 $display("%v %v %v", v[2], w[0], w[4]);
endmodule
module outer(output [3:0] p, input [3:0] q);
  assign (pull0, pull1) p = 4'hf;
  initial #1 $display("%v %v %v", p[0], q[3], q[0]);
endmodule
module top;
  wire [3:0] a, b; wire [7:0] c, d;
  inner i(a, b); outer o(c[5:2], {d[0], d[6:4]});
  assign a[0] = 0; assign (weak0, weak1) b = 4'b1000;
  assign c[2] = 0; assign (weak0, weak1) {d[0], d[6:4]} = 4'b1000;
  assign b[0] = 0; assign d[4] = 0;
  wire signed [3:0] e; inner j(e, );
  assign e[0] = 0;
  initial #2 $display("%b %b %b", a, c[5:2], e);
endmodule
''', 'St0 We1 St0\nSt0 We1 St0\nPu1 HiZ HiZ\n1110 1110 111x\n'),
}


class Fixed:
    def __init__(self, name):
        self.source, self.expected = FIXED[name]


def run(executable, seed, tier):
    case = Fixed(seed) if seed in FIXED else Case(seed)
    with tempfile.TemporaryDirectory(prefix='header_port_') as where:
        path = pathlib.Path(where) / 't.sv'
        path.write_text(case.source)
        result = subprocess.run([executable, f'--tier={tier}', str(path)], capture_output=True,
                                text=True, cwd=where, timeout=300, check=False)
    if result.returncode == 0 and result.stdout == case.expected:
        return None
    if 'unsupported' in result.stderr:
        line = next(x for x in result.stderr.splitlines() if 'unsupported' in x)
        return f'design {seed}, {tier}: {line}\n{case.source}'
    return (f'design {seed}, {tier}: exit code {result.returncode}\n{result.stderr[:800]}\n'
            f'{case.source}--- expected\n{case.expected}--- got\n{result.stdout}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', required=True)
    parser.add_argument('--first', type=int, default=0)
    parser.add_argument('--count', type=int, default=240)
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('--verbose', action='store_true')
    args = parser.parse_args()
    executable = str(pathlib.Path(args.kirimasim).resolve())
    # Every design runs in the interpreter, one of twelve in generated code.
    work = [(seed, tier) for seed in range(args.first, args.first + args.count)
            for tier in (('vm', 'native') if seed % 12 == 0 else ('vm',))]
    work += [(name, tier) for name in FIXED for tier in ('vm', 'native')]
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        results = list(pool.map(lambda item: run(executable, *item), work))
    failures = [result for result in results if result is not None]
    for failure in failures if args.verbose else failures[:3]:
        print(failure, file=sys.stderr)
    print(f'{len(work)} runs, {len(failures)} failures')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
