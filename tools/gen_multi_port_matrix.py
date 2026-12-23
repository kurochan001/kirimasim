#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix tests of ports made of several signals
(TEST_SUITE.md, "Mechanism matrix") in tests/suite/ports/.

  tools/gen_multi_port_matrix.py           # writes the files
  tools/gen_multi_port_matrix.py --check   # exit 1 if a file differs from what it would write

The rules:

- 23.2.2.1: a port may be the concatenation of signals of the module,
  whole or selected, with a name (".p({a, b[5:2]})") or without one.
- 23.3.3, 23.3.3.8: the connection of an input or output port is one
  continuous assignment, and an expression on a port has the type, the
  size and the value it has in an assignment. So a value narrower than
  the port is extended by its own sign, a wider one loses its high bits,
  a sum has the width of the whole port and keeps its carry, and an
  output's value, a concatenation, is extended with zeros (11.8.1).
- 23.3.3: an inout port joins its bits to those of the connection, from
  the right; bits beyond either end are joined to nothing.
- 23.3.3.5: in an array of instances, a connection as wide as one port
  goes to each instance, and one as wide as all of them is divided, the
  rightmost instance taking the rightmost bits.
- 23.3.2: the forms of a connection (by position, .p(x), .p, .*).

The axes: the direction (in, out, inout, one signal of each in one port),
the widths of the signals (within a word, over several words), the place
of the instance (the top module, a generate block, arrays [1:0], [0:1] and
[1:0][0:1]) and, inside each test, the kind of the connection and its
width against the port's.

The expected output is computed here from the values, without reading
kirimasim's code. A person checks it once for all the tests made from it
(TEST_SUITE.md, "Sampling by people"). For reference, checked 2026-12-24:
Icarus Verilog 14.0 devel gives the same values for every connection in
the top module and in a generate block except two: it drops the carry of
a sum, on a port of one signal too, and it extends an output by the sign
of the first signal. In a port of both directions it does not drive the
output. It gives x to all but one of an array's inputs, stops on arrays
of inout ports and does not take arrays of two dimensions. Verilator
5.054 does not take these ports.
"""

import argparse
import itertools
import sys
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / "tests" / "suite" / "ports"
VERSION = 1

DIRECTIONS = ["input", "output", "inout", "mixed"]
# The signals of the port, leftmost first: (name, width declared, the part
# in the port as (high, low), or None for the whole signal). The first is
# signed, which a concatenation drops.
SHAPES = {
    "word": [("a", 4, None), ("b", 1, None), ("v", 8, (5, 2))],
    "wide": [("a", 65, None), ("b", 1, None), ("v", 70, (66, 3))],
}
# The place of the instances: the ranges of the array.
PLACES = {
    "top": [],
    "generate": [],
    "array_down": [(1, 0)],
    "array_up": [(0, 1)],
    "array_two": [(1, 0), (0, 1)],
}


def pattern(width, seed, letters="01"):
    """A fixed string of `width` letters, the most significant first."""
    x, out = seed * 2654435761 % 4294967296 or 1, []
    for _ in range(width):
        x = (x * 1103515245 + 12345) % 2147483648
        out.append(letters[(x >> 16) % len(letters)])
    return "".join(out)


def literal(bits):
    return f"{len(bits)}'b{bits}"


def fit(bits, width, signed=False):
    """The value assigned to `width` bits (10.7)."""
    if len(bits) >= width:
        return bits[len(bits) - width:]
    return (bits[0] if signed else "0") * (width - len(bits)) + bits


def widths(shape):
    return [w if part is None else part[0] - part[1] + 1 for _, w, part in shape]


def port_expression(shape):
    return "{" + ", ".join(n if p is None else f"{n}[{p[0]}:{p[1]}]" for n, _, p in shape) + "}"


def divide(bits, shape):
    """The bits of the port as the values of its whole signals."""
    out, at = [], 0
    for (_, w, part), n in zip(shape, widths(shape)):
        bit = bits[at:at + n]
        at += n
        out.append(bit if part is None else "z" * (w - 1 - part[0]) + bit + "z" * part[1])
    return out


def joined(values, shape):
    """The bits of the port, from the values of its whole signals."""
    return "".join(v if part is None else v[len(v) - 1 - part[0]:len(v) - part[1]]
                   for v, (_, _, part) in zip(values, shape))


def elements(place):
    """The index text of each instance, the rightmost of the array first."""
    if not PLACES[place]:
        return [""]
    axes = [range(r, l + 1) if l > r else range(r, l - 1, -1) for l, r in PLACES[place]]
    return ["".join(f"[{i}]" for i in index) for index in itertools.product(*axes)]


class Test:
    def __init__(self, direction, size, place):
        self.direction, self.size, self.place = direction, size, place
        self.shape = SHAPES[size]
        self.total = sum(widths(self.shape))
        self.instances = elements(place)
        self.modules, self.body, self.expected = [], [], []
        self.steps = [[], []]    # what the top does at each of two times
        self.prints = [[], []]
        self.count = 0

    def dims(self):
        return "".join(f" [{l}:{r}]" for l, r in PLACES[self.place])

    def show(self, step, path, names, values):
        args = ", ".join(f"{path}.{n}" for n in names)
        text = " ".join(f"{n}=%b" for n in names)
        self.prints[step].append(f'$display("{path} {text}", {args});')
        self.expected.append((step, f"{path} " + " ".join(
            f"{n}={v}" for n, v in zip(names, values))))

    def show_value(self, step, name, value):
        self.prints[step].append(f'$display("{name}=%b", {name});')
        self.expected.append((step, f"{name}={value}"))

    def label(self):
        self.count += 1
        return f"u{self.count}"

    def port(self, name="p"):
        e = port_expression(self.shape)
        return f".{name}({e})" if name else e

    def signals(self, direction):
        sign = ["signed ", "", ""]
        return ["  " + f"{direction} {s}[{w - 1}:0] {n};" for (n, w, _), s in
                zip(self.shape, sign)]

    # A connection to an input port: its name, the value of its bits at
    # each time, and whether the value is signed.
    def input_connections(self):
        t, many = self.total, len(self.instances)
        narrow = t - widths(self.shape)[0] + 2    # ends inside the first signal
        short = widths(self.shape)[2] - 1         # ends inside the last one
        out = [("reg", "", t, "01xz"), ("wire", "", t, "01xz")]
        if many > 1:
            return out + [("reg", "", t * many, "01xz"), ("wire", "", t * many, "01xz")]
        return out + [("reg", "", narrow, "01"), ("reg", "signed ", narrow, "01"),
                      ("wire", "", narrow, "01x"), ("wire", "signed ", short, "01"),
                      ("reg", "", 1, "01"), ("wire", "", t + 7, "01xz")]

    def make_input(self):
        names = [n for n, _, _ in self.shape]
        self.modules += [f"module named({self.port()});", *self.signals("input"), "endmodule",
                         f"module unnamed({self.port(None)});", *self.signals("input"),
                         "endmodule"]
        for i, (kind, sign, width, letters) in enumerate(self.input_connections()):
            u, x = self.label(), f"x{i}"
            values = [pattern(width, 17 * i + s + 1, letters) for s in range(2)]
            if sign:
                values = ["1" + values[0][1:], "0" + values[1][1:]]
            self.body.append(f"reg {sign}[{width - 1}:0] r{i};")
            if kind == "wire":
                self.body.append(f"wire {sign}[{width - 1}:0] {x} = r{i};")
            name = x if kind == "wire" else f"r{i}"
            self.body.append(f"named {u}{self.dims()}(.p({name}));" if i % 2 == 0 else
                             f"unnamed {u}{self.dims()}({name});")
            for step, v in enumerate(values):
                self.steps[step].append(f"r{i} = {literal(v)};")
                for k, index in enumerate(self.instances):
                    if width == self.total * len(self.instances) and len(self.instances) > 1:
                        end = width - k * self.total
                        bits = v[end - self.total:end]
                    else:
                        bits = fit(v, self.total, bool(sign))
                    self.show(step, u + index, names, divide(bits, self.shape))
        if len(self.instances) > 1:
            return
        # Expressions: a sum keeps the carry, as the port gives it its
        # width; the parts of a concatenation; a constant.
        n = 6
        self.body += [f"reg [{n - 1}:0] e, f; reg [{self.total - 1}:0] p;"]
        sums = [("111111", "000001"), ("101010", "010011")]
        whole = [pattern(self.total, 90 + s, "01xz") for s in range(2)]
        for step, (e, f) in enumerate(sums):
            self.steps[step].append(f"e = {literal(e)}; f = {literal(f)}; "
                                    f"p = {literal(whole[step])};")
        u, w, c = self.label(), self.label(), self.label()
        self.body += [f"named {u}(.p(e + f));", f"unnamed {w}({{e, f}});",
                      f"named {c}(.p({n}'sb{sums[1][0]}));"]
        both = self.label()
        self.body.append(f"named {both}(.p);")
        star = self.label()
        self.body.append(f"named {star}(.*);")
        for step, (e, f) in enumerate(sums):
            total = format(int(e, 2) + int(f, 2), f"0{self.total}b")
            for name, bits in ((u, total), (w, fit(e + f, self.total)),
                               (c, fit(sums[1][0], self.total, True)), (both, whole[step]),
                               (star, whole[step])):
                self.show(step, name, names, divide(bits, self.shape))

    def make_output(self):
        t, many = self.total, len(self.instances)
        self.modules += [f"module named({self.port()});", *self.signals("output reg"), "endmodule",
                         f"module unnamed({self.port(None)});", *self.signals("output reg"),
                         "endmodule"]
        connections = [("wire", t * many), ("logic", t * many)]
        if many == 1:
            connections += [("wire", t + 9), ("logic", t + 9), ("wire signed", t + 70),
                            ("wire", t - 2), ("logic", 3), ("wire", 1), ("concat", t)]
        for i, (kind, width) in enumerate(connections):
            u, x = self.label(), f"x{i}"
            if kind == "concat":
                self.body.append(f"wire [{width - 6}:0] {x}; wire [4:0] y{i};")
                name = f"{{{x}, y{i}}}"
            else:
                self.body.append(f"{kind} [{width - 1}:0] {x};")
                name = x
            self.body.append(f"named {u}{self.dims()}(.p({name}));" if i % 2 == 0 else
                             f"unnamed {u}{self.dims()}({name});")
            for step in range(2):
                bits = ""
                for k, index in enumerate(self.instances):
                    values = [pattern(w, 31 * i + 7 * k + s + 40 * step + 1, "01xz")
                              for s, (_, w, _) in enumerate(self.shape)]
                    # The first signal is signed and starts with a one.
                    values[0] = "1" + values[0][1:]
                    self.steps[step] += [f"{u}{index}.{n} = {literal(v)};" for (n, _, _), v in
                                         zip(self.shape, values)]
                    bits = joined(values, self.shape) + bits
                bits = fit(bits, width)
                if kind == "concat":
                    self.show_value(step, x, bits[:-5])
                    self.show_value(step, f"y{i}", bits[-5:])
                else:
                    self.show_value(step, x, bits)

    def make_inout(self):
        t, many = self.total, len(self.instances)
        names = [n for n, _, _ in self.shape]
        drive = [f"  reg [{w - 1}:0] d{n} = {{{w}{{1'bz}}}}; assign {n} = d{n};" for n, w, _ in
                 self.shape]
        self.modules += [f"module named({self.port()});", *self.signals("inout"), *drive,
                         "endmodule", f"module unnamed({self.port(None)});",
                         *self.signals("inout"), *drive, "endmodule"]
        connections = [t * many]
        if many == 1:
            connections += [t - 2, t + 9, 3]
        else:
            connections += [t]
        for i, width in enumerate(connections):
            u, x = self.label(), f"x{i}"
            self.body += [f"wire [{width - 1}:0] {x};",
                          f"reg [{width - 1}:0] r{i} = {{{width}{{1'bz}}}}; assign {x} = r{i};",
                          f"named {u}{self.dims()}(.p({x}));" if i % 2 == 0 else
                          f"unnamed {u}{self.dims()}({x});"]
            # First the top drives every bit of the net, then the modules
            # drive every bit of the port.
            outside = pattern(width, 53 * i + 3)
            self.steps[0].append(f"r{i} = {literal(outside)};")
            divided = many > 1 and width == t * many

            def seen(net, k):
                bits = net[len(net) - (k + 1) * t:len(net) - k * t] if divided else net
                return divide(("z" * t + bits)[-t:], self.shape)
            for k, index in enumerate(self.instances):
                self.show(0, u + index, names, seen(outside, k))
            self.show_value(0, x, outside)
            self.steps[1].append(f"r{i} = {{{width}{{1'bz}}}};")
            inside = []
            for k, index in enumerate(self.instances):
                values = [pattern(w, 71 * i + 5 * (k if divided else 0) + s + 9) for
                          s, (_, w, _) in enumerate(self.shape)]
                inside.append(values)
                self.steps[1] += [f"{u}{index}.d{n} = {literal(v)};" for n, v in
                                  zip(names, values)]
            if divided:
                net = "".join(joined(v, self.shape) for v in reversed(inside))
            else:
                net = ("z" * width + joined(inside[0], self.shape))[-width:]
            for k, index in enumerate(self.instances):
                # Inside, every bit has the module's own driver.
                self.show(1, u + index, names, inside[k])
            self.show_value(1, x, net)

    def make_mixed(self):
        """The second signal is an output, between two inputs."""
        t, many = self.total, len(self.instances)
        (a, wa, _), (b, _, _), (v, wv, part) = self.shape
        self.modules += [f"module named({self.port()});", f"  input signed [{wa - 1}:0] {a};",
                         f"  output {b};", f"  input [{wv - 1}:0] {v};",
                         f"  reg d{b}; assign {b} = d{b};", "endmodule"]
        n = widths(self.shape)
        u = self.label()
        self.body += [f"wire [{t * many - 1}:0] x;", f"named {u}{self.dims()}(.p(x));"]
        for k, index in enumerate(self.instances):
            self.body += [f"reg [{n[0] - 1}:0] ra{k}; reg [{n[2] - 1}:0] rv{k};",
                          f"assign x[{(k + 1) * t - 1}:{k * t + n[2] + 1}] = ra{k};",
                          f"assign x[{k * t + n[2] - 1}:{k * t}] = rv{k};"]
        for step in range(2):
            net = ""
            for k, index in enumerate(self.instances):
                va = pattern(n[0], 11 * k + step + 1, "01xz")
                vv = pattern(n[2], 13 * k + step + 2, "01xz")
                vb = "10"[(k + step) % 2]
                self.steps[step] += [f"ra{k} = {literal(va)};", f"rv{k} = {literal(vv)};",
                                     f"{u}{index}.d{b} = {literal(vb)};"]
                bits = va + vb + vv
                self.show(step, u + index, [a, b, v], divide(bits, self.shape))
                net = bits + net
            self.show_value(step, "x", net)

    def files(self):
        name = f"multi_port_{self.direction}_{self.size}_{self.place}"
        getattr(self, "make_" + self.direction)()
        what = {"input": "an input", "output": "an output", "inout": "an inout",
                "mixed": "a"}[self.direction]
        where = {"top": "in the top module", "generate": "in a generate block"}.get(
            self.place, f"in arrays{self.dims()} of instances")
        described = (f"{what} port made of three signals, one of them selected, "
                     f"{'of both directions ' if self.direction == 'mixed' else ''}"
                     f"connects as one port of {self.total} bits, {where}")
        sv = ["/*", f":name: {name}", f":description: {described}", ":tags: ports",
              ":type: simulation", ":lrm: 1800-2023 23.2.2.1, 23.3.3, 23.3.3.5", ":oracle: spec",
              ":spec_check: ai", ":fourstate: yes", ":nondeterministic: no",
              f":generator: gen_multi_port_matrix.py@{VERSION}", ":top_module: top",
              f":expected_stdout: @{name}.expected", "*/",
              "// Generated by tools/gen_multi_port_matrix.py; change the generator, not this "
              "file.", *self.modules, "module top;"]
        inside = [*self.body, "initial begin"]
        for step in range(2):
            inside += ["  " + s for s in self.steps[step]] + ["  #1;"]
            inside += ["  " + s for s in self.prints[step]] + ["  #1;"]
        inside.append("end")
        if self.place == "generate":
            inside = ["if (1) begin : g", *("  " + s for s in inside), "end"]
        sv += ["  " + s for s in inside] + ["endmodule"]
        expected = [text for step in range(2) for at, text in self.expected if at == step]
        return {f"{name}.sv": "\n".join(sv) + "\n", f"{name}.expected": "\n".join(expected) + "\n"}


# Neighbours of the matrix, one test each: (name, description, clauses,
# source, expected output).
NEIGHBOURS = [
    ("unconnected", "the signals of an unconnected port of several signals take the unconnected "
     "drive of the module, or z", "22.9, 23.3.3.2", '''\
`unconnected_drive pull1
module pulled(.p({a, b}));
  input [1:0] a;
  input b;
  initial #1 $display("pulled %b %b", a, b);
endmodule
`nounconnected_drive
module floating(.p({a, b}));
  input [1:0] a;
  input b;
  initial #2 $display("floating %b %b", a, b);
endmodule
module top;
  pulled u1(.p());
  floating u2(.p());
endmodule
''', ["pulled 11 1", "floating zz z"]),
    ("module_path", "module paths start and end at the signals of ports of several signals",
     "23.2.2.1, 30.4.1, 30.5", '''\
`timescale 1ns / 1ns
module gates(.i({a, b}), .o({y, z}));
  input a, b;
  output y, z;
  reg z;
  assign y = a & b;
  always @(a, b) z = a | b;
  specify
    (a => y) = 3;
    (b => y) = 5;
    (a, b *> z) = 7;
  endspecify
endmodule
module top;
  reg [1:0] i;
  wire [1:0] o;
  gates u(i, o);
  initial begin
    $monitor("%0t %b %b", $time, i, o);
    i = 0;
    #20 i = 3;
    #20 i = 1;
    #20 $finish(0);
  end
endmodule
''', ["0 00 xx", "3 00 0x", "7 00 00", "20 11 00", "23 11 10", "27 11 11", "40 01 11",
      "43 01 01"]),
    ("levels", "a signal of one port of several signals is divided again among those of another",
     "23.2.2.1, 23.3.3", '''\
module leaf(.p({a, b}));
  input [1:0] a;
  input b;
  initial #1 $display("%b %b", a, b);
endmodule
module middle({c, d});
  input [1:0] c;
  input d;
  leaf u({d, c});
endmodule
module top;
  reg [2:0] x = 3'b1z0;
  middle m(x);
endmodule
''', ["01 z"]),
    ("call", "a function without side effects can give the bits of several signals, and one that "
     "counts its calls those of one signal", "13.4, 23.3.3", '''\
module leaf({a, b});
  input [3:0] a;
  input b;
  initial #1 $display("%b %b", a, b);
endmodule
module top;
  reg [4:0] x = 5'b10110;
  int calls;
  function automatic [4:0] next(input [4:0] v);
    return v + 1;
  endfunction
  function [3:0] counted(input [3:0] v);
    calls = calls + 1;
    return v;
  endfunction
  leaf u1(next(x));
  if (1) begin : g
    leaf u2({counted(x[4:1]), x[0]});
  end
  initial begin
    #2 calls = 0;
    x[4:1] = 4'b0011;
    #1 $display("%0d %b", calls, g.u2.a);
  end
endmodule
''', ["1011 1", "1011 0", "1 0011"]),
]


def neighbour(name, description, clauses, source, expected):
    name = "multi_port_" + name
    head = ["/*", f":name: {name}", f":description: {description}", ":tags: ports",
            ":type: simulation", f":lrm: 1800-2023 {clauses}", ":oracle: spec", ":spec_check: ai",
            ":fourstate: yes", ":nondeterministic: no",
            f":generator: gen_multi_port_matrix.py@{VERSION}", ":top_module: top",
            f":expected_stdout: @{name}.expected", "*/",
            "// Generated by tools/gen_multi_port_matrix.py; change the generator, not this file."]
    return {f"{name}.sv": "\n".join(head) + "\n" + source,
            f"{name}.expected": "\n".join(expected) + "\n"}


def files():
    out = {}
    for case in NEIGHBOURS:
        out |= neighbour(*case)
    for direction, size, place in itertools.product(DIRECTIONS, SHAPES, PLACES):
        out |= Test(direction, size, place).files()
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    bad = 0
    for name, text in files().items():
        path = OUT / name
        if args.check:
            if not path.exists() or path.read_text(encoding="utf-8") != text:
                print(f"gen_multi_port_matrix: {path.relative_to(OUT.parent.parent.parent)} is "
                      "out of date; run tools/gen_multi_port_matrix.py", file=sys.stderr)
                bad += 1
        else:
            path.write_text(text, encoding="utf-8")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
