#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of assignment patterns as targets (10.9, A.8.5;
VALUE_SEMANTICS.md 3.13; TEST_SUITE.md, "P17 M3 matrix").

  tools/gen_pattern_target_matrix.py           # writes the files
  tools/gen_pattern_target_matrix.py --check   # exit 1 if a file differs

The rules, which a small model computes here:
- element k of the pattern takes element k of the value, from the left bound
  of an array and in the order of declaration of a structure;
- every value is read first, then the selects in the pattern are evaluated
  once each, from the left, and then the elements are written, from the left;
- so the last of two elements that name one variable wins;
- an element whose select is invalid is not written, and the others are;
- a pattern of a packed type is assigned like the concatenation of its
  elements;
- a source whose size is known only at run time and differs assigns nothing.

The parts, each covering pairs of axes:
- type: the type of the elements x the type of the pattern x the source;
- element: the kind of variable in the pattern x its type x the use;
- convert: elements that differ from the source in sign or number of states x
  the use;
- shape: the type of the pattern, with and without a type in front;
- packed: patterns of packed types, and elements that are parts of vectors;
- source: the kind of source x the type in front;
- size: queues and dynamic arrays of every size x the form;
- form: the kind of assignment x what changes after it;
- place: the code or declaration that holds the assignment;
- argument, port: output and inout arguments, and output ports;
- order: targets among the sources, a variable twice, selects with side
  effects, and invalid selects;
- illegal: what 10.9 and its neighbours do not allow.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SUITE = ROOT / "tests" / "suite" / "arrays"
PREFIX = "pattern_target_"
# The version of the rules above (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

SIZE_MESSAGE = "the source array has not as many elements as its fixed-size target"
TYPE_MESSAGE = ("an element of an assignment pattern that is assigned to must have a "
                "bit-stream type")


def join(values):
    return ", ".join(map(str, values))


class Design:
    """One test: its declarations and statements, what it prints, and the
    messages that it gives."""

    def __init__(self, name, title, clauses="10.9"):
        self.name, self.title, self.clauses = name, title, clauses
        self.before, self.decls, self.code = [], [], []
        # The messages: the mark of the line and the text.
        self.expected, self.messages = [], []

    def declare(self, *lines):
        self.decls += [line for line in lines if line not in self.decls]

    def add(self, *lines):
        self.code += lines

    def show(self, label, formats, names, values):
        """Prints each name in its own format."""
        self.add(shown(label, formats, names))
        self.expected.append(printed(label, values))

    def numbers(self, label, names, values):
        self.show(label, "%0d", names, values)

    def body(self):
        code = ["  initial begin", *(f"    {c}" for c in self.code), "  end"] if self.code else []
        return [*self.before, "module top;", *(f"  {d}" for d in self.decls), *code, "endmodule"]


def shown(label, form, names):
    return f'$display("{label}:{f" {form}" * len(names)}", {join(names)});'


def printed(label, values):
    return f"{label}: " + " ".join(map(str, values))


# --- The types of the elements -------------------------------------------------------

def vector(width, signed):
    """A type of a given width, whose values use the top bit and cross every
    word boundary."""
    ones = (1 << width) - 1
    values = [(1 << (width - 1)) | 5, ones ^ 2, ones // 3]
    digits = (width + 3) // 4
    sign = " signed" if signed else ""
    return (f"{'signed' if signed else 'bits'}_{width}", f"logic{sign} [{width - 1}:0]", [],
            [f"{width}'h{v:x}" for v in values], "%h", "{}", [f"{v:0{digits}x}" for v in values])


# name, type, declarations, three values, the format, the argument that
# prints a variable, and what that prints.
TYPES = [
    ("bit", "bit", [], ["1", "0", "1"], "%b", "{}", ["1", "0", "1"]),
    ("byte", "byte", [], ["-5", "100", "-128"], "%0d", "{}", ["-5", "100", "-128"]),
    ("int", "int", [], ["7", "-8", "9"], "%0d", "{}", ["7", "-8", "9"]),
    ("logic", "logic [3:0]", [], ["4'b01x0", "4'bz011", "4'b1111"], "%b", "{}",
     ["01x0", "z011", "1111"]),
    *(vector(width, width % 2 == 0) for width in (31, 32, 33, 63, 64, 65, 127, 128, 129)),
    ("enum", "state_t", ["typedef enum logic [1:0] {IDLE, RUN, STOP} state_t;"],
     ["RUN", "STOP", "IDLE"], "%s", "{}.name()", ["RUN", "STOP", "IDLE"]),
    ("string", "string", [], ['"pq"', '""', '"xyz"'], "<%s>", "{}", ["<pq>", "<>", "<xyz>"]),
    ("packed_struct", "word_t", ["typedef struct packed { logic [3:0] n; logic f; } word_t;"],
     ["word_t'{4'h9, 1'bx}", "word_t'{4'h1, 1'b1}", "word_t'{4'h6, 1'b0}"], "%b", "{}",
     ["1001x", "00011", "01100"]),
    ("packed_array", "pair_t", ["typedef logic [1:0][3:0] pair_t;"],
     ["8'h5a", "8'hx3", "8'hff"], "%h", "{}", ["5a", "x3", "ff"]),
    ("record", "record_t", ["typedef struct { int n; string s; } record_t;",
                            'record_t r1 = \'{1, "p"}, r2 = \'{2, ""}, r3 = \'{3, "q"};',
                            "function automatic string text(record_t r);",
                            '  return $sformatf("%0d/%s", r.n, r.s);', "endfunction"],
     ["r1", "r2", "r3"], "%s", "text({})", ["1/p", "2/", "3/q"]),
    ("row", "row_t", ["typedef int row_t[2:1];", "row_t w1 = '{1, 2}, w2 = '{3, 4}, w3 = '{5, 6};"],
     ["w1", "w2", "w3"], "%p", "{}", ["'{1, 2}", "'{3, 4}", "'{5, 6}"]),
    ("class", "node_c", ["class node_c;", "  int id;",
                         "  function new(int i); id = i; endfunction", "endclass",
                         "node_c n1 = new(10), n2 = new(20);",
                         "function automatic int id_of(node_c c);",
                         "  return c == null ? -1 : c.id;", "endfunction"],
     ["n1", "n2", "null"], "%0d", "id_of({})", ["10", "20", "-1"]),
    ("queue", "list_t", ["typedef int list_t[$];", "list_t l1 = '{1}, l2 = '{1, 2}, l3;"],
     ["l1", "l2", "l3"], "%p", "{}", ["'{1}", "'{1, 2}", "'{}"]),
    ("dynamic", "some_t", ["typedef int some_t[];", "some_t d1 = '{1}, d2 = '{1, 2}, d3;"],
     ["d1", "d2", "d3"], "%p", "{}", ["'{1}", "'{1, 2}", "'{}"]),
]


def type_files():
    for name, kind, decls, values, form, argument, texts in TYPES:
        d = Design(f"type_{name}", f"elements of type {name.replace('_', ' ')}",
                   "10.9 6.24.3")
        d.declare(*decls, f"typedef {kind} three_t[3];",
                  f"typedef struct {{ {kind} p; {kind} q; }} both_t;",
                  f"{kind} a, b, c;", "three_t up;", f"{kind} down[2:0];", "both_t s;", "bit no;",
                  "function automatic three_t made(); return up; endfunction")
        if name not in ("queue", "dynamic"):
            d.declare(f"function automatic void give(output {kind} z[3]); z = up; endfunction",
                      "function automatic void turn(inout three_t z); z = '{z[1], z[2], z[0]}; "
                      "endfunction")
        d.add(*(f"up[{k}] = {v};" for k, v in enumerate(values)),
              # From the left: the third, the first and the second value.
              *(f"down[{k}] = {values[p]};" for k, p in ((2, 2), (1, 0), (0, 1))),
              f"s.p = {values[1]};", f"s.q = {values[2]};")

        held = {}

        def step(label, statement, names, given, d=d, held=held, form=form, argument=argument,
                 texts=texts):
            """The variables take the values, by position; a name stands for
            what that variable holds before the statement."""
            values = [held[g] if g in held else g for g in given]
            held.update(zip(names, values))
            d.add(*statement)
            d.show(label, form, [argument.format(n) for n in "abc"], [texts[held[n]] for n in "abc"])

        up, down, both = (0, 1, 2), (2, 0, 1), (1, 2)
        step("array", ["'{a, b, c} = up;"], "abc", up)
        step("descending", ["three_t'{c, a, b} = down;"], "cab", down)
        step("structure", ["'{a, b} = s;"], "ab", both)
        step("rotated", ["three_t'{a, b, c} = '{c, a, b};"], "abc", "cab")
        step("call", ["'{b, a, c} = made();"], "bac", up)
        if name not in ("queue", "dynamic"):
            # Neither a conditional nor an output argument takes a fixed-size
            # array of containers yet.
            step("conditional", ["'{a, b, c} = no ? up : down;"], "abc", down)
            step("output", ["give('{c, b, a});"], "cba", up)
            step("inout", ["turn('{a, b, c});"], "abc", "bca")
        if name not in ("queue", "dynamic", "class", "record"):
            step("nonblocking", ["both_t'{b, c} <= s;", "#1;"], "bc", both)
            step("delayed", ["'{a, b, c} = #1 up;"], "abc", up)
        yield d


# --- The variables in the pattern --------------------------------------------------------

# The types that each kind of variable takes: name, type, three values, the
# format and what it prints.
ELEMENT_TYPES = [
    ("int", "int", ["7", "-8", "9"], "%0d", ["7", "-8", "9"]),
    ("wide", "logic signed [64:0]", ["-65'sd3", "65'h1_0000_0000_0000_0000", "65'sd5"], "%h",
     ["1fffffffffffffffd", "10000000000000000", "00000000000000005"]),
    ("narrow", "bit [2:0]", ["3'd5", "3'd2", "3'd7"], "%0d", ["5", "2", "7"]),
    ("string", "string", ['"pq"', '"r"', '"xyz"'], "<%s>", ["<pq>", "<r>", "<xyz>"]),
]

# name, what is declared before the module, in it, and in the procedure, with
# @ for the type; the variable; whether an NBA may write it.
ELEMENTS = [
    ("variable", [], ["@ v;"], [], "v", True),
    ("element", [], ["@ v[3];"], [], "v[1]", True),
    ("element_down", [], ["@ v[3:1];"], [], "v[3]", True),
    ("element_rows", [], ["@ v[2][2];"], [], "v[1][0]", True),
    ("element_run", [], ["@ v[3];"], [], "v[i1]", True),
    ("element_rows_run", [], ["@ v[2][3];"], [], "v[i1][i1 + 1]", True),
    ("member", [], ["struct { int n; @ m; } v;"], [], "v.m", True),
    ("member_run", [], ["struct { int n; @ m; } v[3];"], [], "v[i1].m", True),
    ("member_element", [], ["struct { int n; @ m[2]; } v;"], [], "v.m[i1]", True),
    ("property", [], ["class box_c; @ m; endclass", "box_c v = new;"], [], "v.m", False),
    ("property_element", [], ["class box_c; @ m[3]; endclass", "box_c v = new;"], [], "v.m[i1]",
     False),
    ("property_static", [], ["class box_c; static @ m; endclass"], [], "box_c::m", False),
    ("queue_element", [], ["@ v[$];"], [], "v[1]", False),
    ("dynamic_element", [], ["@ v[];"], [], "v[i1]", False),
    ("associative_element", [], ["@ v[string];"], [], 'v["k"]', False),
    ("hierarchical", ["module leaf; @ m; endmodule"], ["leaf v();"], [], "v.m", True),
    ("package", ["package pack; @ m; endpackage"], [], [], "pack::m", True),
    ("interface", ["interface bus; @ m; endinterface"], ["bus v();"], [], "v.m", True),
    ("virtual", ["interface bus; @ m; endinterface"], ["bus b();", "virtual bus v = b;"], [],
     "v.m", True),
    ("automatic", [], [], ["automatic @ v;"], "v", False),
    ("automatic_element", [], [], ["automatic @ v[3];"], "v[i1]", False),
    ("automatic_member", [], [], ["automatic struct { int n; @ m; } v;"], "v.m", False),
]

ELEMENT_SETUP = {"queue_element": ["v.push_back(v[0]);", "v.push_back(v[0]);"],
                 "dynamic_element": ["v = new[3];"]}


def element_files():
    for number, (name, before, decls, local, variable, nba) in enumerate(ELEMENTS):
        for kind, (kind_name, type_name, values, form, texts) in enumerate(ELEMENT_TYPES):
            # Each kind of variable with two types; each type at every place
            # of the pattern.
            if kind not in (number % 4, (number + 1 + number // 4) % 4):
                continue
            d = Design(f"element_{name}_{kind_name}",
                       f"a pattern with a variable of the kind {name.replace('_', ' ')}, "
                       f"type {type_name}", "10.9 10.4.1 10.4.2 13.5")

            def typed(lines, type_name=type_name):
                return [line.replace("@", type_name) for line in lines]

            d.before = [*typed(before), *([""] if before else [])]
            d.declare("int i1 = 1;", *typed(decls), f"{type_name} x, y, s[3];",
                      f"typedef {type_name} three_t[3];",
                      f"function automatic void give(output {type_name} z[3]);", "  z = s;",
                      "endfunction", "function automatic void turn(inout three_t z);",
                      "  z = '{z[1], z[2], z[0]};", "endfunction")
            d.add("begin", *(f"  {line}" for line in typed(local)),
                  *(f"  {line}" for line in ELEMENT_SETUP.get(name, [])),
                  f"  s = '{{{join(values)}}};")
            names = [variable, "x", "y"]

            def step(label, statement, order, d=d, names=names, form=form, texts=texts):
                d.add(f"  {statement}", "  " + shown(label, form, names))
                d.expected.append(printed(label, [texts[p] for p in order]))

            step("first", f"'{{{variable}, x, y}} = s;", [0, 1, 2])
            step("middle", f"three_t'{{y, {variable}, x}} = s;", [1, 2, 0])
            step("last", f"'{{x, y, {variable}}} = s;", [2, 0, 1])
            step("output", f"give('{{y, {variable}, x}});", [1, 2, 0])
            # The formal starts as the values of x, the variable and y.
            step("inout", f"turn('{{x, {variable}, y}});", [0, 1, 2])
            if nba:
                step("nonblocking", f"'{{y, x, {variable}}} <= s; #1;", [2, 1, 0])
            d.add("end")
            yield d


# --- The type of the pattern ----------------------------------------------------------------

# name, the type with # for its name, the source value, the pattern, the
# variables in its order, their values.
SHAPES = [
    ("up", "typedef int #[4];", "'{1, 2, 3, 4}", "'{a, b, c, e}", "abce", [1, 2, 3, 4]),
    ("down", "typedef int #[3:0];", "'{1, 2, 3, 4}", "'{a, b, c, e}", "abce", [1, 2, 3, 4]),
    ("negative", "typedef int #[-2:1];", "'{1, 2, 3, 4}", "'{a, b, c, e}", "abce", [1, 2, 3, 4]),
    ("one", "typedef int #[5:5];", "'{17}", "'{a}", "a", [17]),
    ("rows", "typedef int #[2][2];", "'{'{1, 2}, '{3, 4}}", "'{'{a, b}, '{c, e}}", "abce",
     [1, 2, 3, 4]),
    ("rows_down", "typedef int #[1:0][2:1];", "'{'{1, 2}, '{3, 4}}", "'{'{a, b}, '{c, e}}", "abce",
     [1, 2, 3, 4]),
    ("cube", "typedef int #[2][1][2];", "'{'{'{1, 2}}, '{'{3, 4}}}",
     "'{'{'{a, b}}, '{'{c, e}}}", "abce", [1, 2, 3, 4]),
    ("structure", "typedef struct { int p; byte q; int r; } #;", "'{1, 2, 3}", "'{a, x, b}", "axb",
     [1, 2, 3]),
    ("structure_rows", "typedef struct { int p[2]; byte q; int r[0:0]; } #;",
     "'{'{1, 2}, 3, '{4}}", "'{'{a, b}, x, '{c}}", "abxc", [1, 2, 3, 4]),
    ("structures", "typedef struct { struct { int p; byte q; } s; int r; } #;",
     "'{'{1, 2}, 3}", "'{'{a, x}, b}", "axb", [1, 2, 3]),
    ("array_of_structures", "typedef struct { int p; byte q; } one_t; typedef one_t #[2];",
     "'{'{1, 2}, '{3, 4}}", "'{'{a, x}, '{b, y}}", "axby", [1, 2, 3, 4]),
    ("packed_inside", "typedef struct packed { byte p; byte q; } one_t; "
     "typedef struct { one_t s; int r; } #;", "'{'{1, 2}, 3}", "'{'{x, y}, a}", "xya", [1, 2, 3]),
]


def shape_files():
    for name, declared, value, text, names, values in SHAPES:
        d = Design(f"shape_{name}", f"the type of the pattern: {name.replace('_', ' ')}", "10.9 10.10.1")
        *first, last = declared.replace("#", "t").split("; typedef ")
        d.declare(*(f"{line};" for line in first), ("typedef " if first else "") + last,
                  f"t s = {value};", "int a, b, c, e;", "byte x, y;",
                  "function automatic void clear();",
                  "  a = -1; b = -1; c = -1; e = -1; x = -1; y = -1;", "endfunction",
                  "function automatic void give(output t z);", "  z = s;", "endfunction")
        for label, statement in (
                ("untyped", f"{text} = s;"), ("typed", f"t{text} = s;"),
                ("literal", f"t{text} = {value};"), ("nonblocking", f"{text} <= s; #1;"),
                ("delayed", f"{text} = #1 s;"), ("output", f"give({text});")):
            d.add("clear();", statement)
            d.numbers(label, names, values)
        yield d
    d = Design("shape_whole", "elements that are whole arrays and structures", "10.9 7.6")
    d.declare("typedef int pair_t[2];", "typedef struct { int n; byte b; } one_t;",
              "typedef struct { pair_t p; one_t o; int r; } all_t;",
              "all_t s = '{'{1, 2}, '{3, 4}, 5}, t;", "int m[2][2] = '{'{6, 7}, '{8, 9}};",
              "int f[2], g[1:0], v[5], w[2:0][2], a, b;", "one_t o, os[2];", "byte x;")
    d.add("'{f, o, a} = s;")
    d.numbers("members", ["f[0]", "f[1]", "o.n", "o.b", "a"], [1, 2, 3, 4, 5])
    d.add("'{f, g} = m;")
    d.numbers("rows", ["f[0]", "f[1]", "g[1]", "g[0]"], [6, 7, 8, 9])
    d.add("'{v[3:4], v[0:1]} = m;")
    d.numbers("slices", ["v[0]", "v[1]", "v[2]", "v[3]", "v[4]"], [8, 9, 0, 6, 7])
    d.add("a = 1;", "'{v[a +: 2], '{a, v[0]}} = m;")
    d.numbers("slice and pattern", ["a", "v[0]", "v[1]", "v[2]", "v[3]"], [8, 9, 6, 7, 6])
    d.add("'{w[2], w[0]} = m;")
    d.numbers("rows of an array", ["w[2][0]", "w[2][1]", "w[1][0]", "w[0][0]", "w[0][1]"],
              [6, 7, 0, 8, 9])
    d.add("a = 1;", "'{w[a], os[a], b} = s;")
    d.numbers("chosen at run time", ["w[1][0]", "w[1][1]", "os[1].n", "os[1].b", "b", "os[0].n"],
              [1, 2, 3, 4, 5, 0])
    d.add("'{'{a, b}, '{o.n, x}, t.r} <= s;", "#1;")
    d.numbers("parts", ["a", "b", "o.n", "x", "t.r"], [1, 2, 3, 4, 5])
    yield d


# --- Packed patterns and parts of vectors ------------------------------------------------------

def packed_files():
    d = Design("packed_types", "patterns of packed types are written like concatenations",
               "10.9 10.9.2 11.4.12")
    d.declare("typedef struct packed { byte h; logic [7:0] l; } word_t;",
              "typedef logic [1:0][7:0] bytes_t;", "typedef struct packed { word_t w; byte b; } big_t;",
              "typedef logic [2:0][32:0] wide_t;", "word_t s;", "bytes_t p;", "big_t g;", "wide_t w;",
              "byte x, z;", "logic [7:0] y;", "logic [32:0] u[3];",
              "function automatic void give(output word_t v);", "  v = 16'h1x2z;", "endfunction",
              "function automatic void turn(inout word_t v);", "  v = {v.l, v.h};", "endfunction")
    d.add("s = 16'hfe03;", "'{x, y} = s;")
    d.numbers("structure", "xy", [-2, 3])
    d.add("p = 16'h04fb;", "'{y, x} = p;")
    d.numbers("array", "yx", [4, -5])
    d.add("word_t'{x, y} = 16'h0xz7;")
    d.show("unknown bits", "%b", "xy", ["00000000", "zzzz0111"])
    d.add("g = 24'h010203;", "'{'{x, y}, z} = g;")
    d.numbers("nested", "xyz", [1, 2, 3])
    d.add("w = {33'h1_0000_0001, 33'h0_ffff_fffe, 33'h1_2345_6789};", "'{u[2], u[0], u[1]} = w;")
    d.show("across words", "%h", ["u[2]", "u[0]", "u[1]"], ["100000001", "0fffffffe", "123456789"])
    d.add("{word_t'{x, y}, z} = 24'h0a0b0c;")
    d.numbers("in a concatenation", "xyz", [10, 11, 12])
    d.add("word_t'{x, y} <= 16'h0506;", "#1;")
    d.numbers("nonblocking", "xy", [5, 6])
    d.add("word_t'{x, y} = #1 16'h0708;")
    d.numbers("delayed", "xy", [7, 8])
    d.add("word_t'{x, y} += 16'h01ff;")
    d.numbers("compound", "xy", [9, 7])
    d.add("word_t'{x, y}++;")
    d.numbers("increment", "xy", [9, 8])
    d.add("if ((word_t'{x, y} = 16'h0203) == 16'h0203) z = 77;")
    d.numbers("as an expression", "xyz", [2, 3, 77])
    d.add("give('{x, y});")
    d.show("output", "%b", "xy", ["00010000", "0010zzzz"])
    d.add("x = 1; y = 2;", "turn('{x, y});")
    d.numbers("inout", "xy", [2, 1])
    yield d

    d = Design("packed_parts", "elements that are parts of vectors", "10.9 11.5.1 11.4.12")
    d.declare("typedef logic [3:0] two_t[2];", "typedef logic bits_t[3];",
              "typedef struct packed { logic [3:0] h; logic [3:0] l; } word_t;",
              "two_t s = '{4'h5, 4'ha};", "bits_t t = '{1, 0, 1};", "logic [7:0] w;",
              "logic [95:0] v;", "word_t p;", "logic [1:0][3:0] q;", "logic [1:0] m, n;",
              "logic [3:0] z;", "int k;")

    def part(label, reset, statement, names, texts, form="%h"):
        d.add(reset, statement)
        d.show(label, form, names, texts)

    part("part selects", "w = 0;", "'{w[3:0], w[7:4]} = s;", "w", ["a5"])
    part("indexed up", "w = 0; k = 3;", "'{w[k +: 4], z} = s;", "wz", ["28", "a"])
    part("indexed down", "w = 0; k = 6;", "'{z, w[k -: 4]} = s;", "wz", ["50", "5"])
    part("bits", "w = 0; k = 6;", "'{w[k], w[0], w[k + 1]} = t;", "w", ["c0"])
    part("across a word", "v = 0; k = 62;", "'{v[k +: 4], v[33:30]} = s;", "v",
         [f"{(5 << 62) | (10 << 30):024x}"])
    part("packed members", "p = 0;", "'{p.l, p.h} = s;", "p", ["a5"])
    part("packed elements", "q = 0; k = 1;", "'{q[k], q[0]} = s;", "q", ["5a"])
    part("concatenation", "z = 0;", "'{{m, n}, z} = s;", "mnz", ["01", "01", "1010"], "%b")
    part("bits of an element", "w = 0;", "'{{w[0], w[1], w[2], w[7]}, w[6:3]} = s;", "w", ["d2"])
    d.add("w = 0; k = 3;", "two_t'{w[k +: 4], z} <= s;", "k = 0;", "#1;")
    d.show("nonblocking", "%h", "wz", ["28", "a"])
    yield d


# --- The sources --------------------------------------------------------------------------------

SOURCES = [
    # name, declarations, the source, its values, whether a pattern without
    # a type may take it.
    ("variable", ["int s3[3] = '{1, 2, 3};"], "s3", [1, 2, 3], True),
    ("row", ["int m[2][3] = '{'{1, 2, 3}, '{4, 5, 6}};"], "m[1]", [4, 5, 6], True),
    ("row_run", ["int m[2][3] = '{'{1, 2, 3}, '{4, 5, 6}};", "int i1 = 1;"], "m[i1]", [4, 5, 6],
     True),
    ("slice", ["int s5[4:0] = '{1, 2, 3, 4, 5};"], "s5[3:1]", [2, 3, 4], True),
    ("slice_run", ["int s5[4:0] = '{1, 2, 3, 4, 5};", "int i1 = 1;"], "s5[i1 +: 3]", [2, 3, 4], True),
    ("member", ["struct { int n; int x[3]; } r = '{9, '{1, 2, 3}};"], "r.x", [1, 2, 3], True),
    ("pattern", [], "'{7, 8, 9}", [7, 8, 9], False),
    ("pattern_typed", [], "three_t'{7, 8, 9}", [7, 8, 9], True),
    ("pattern_default", [], "'{1: 5, default: 4}", [4, 5, 4], False),
    ("call", ["function automatic three_t made(int n); return '{n, n + 1, n + 2}; endfunction"],
     "made(20)", [20, 21, 22], True),
    ("conditional", ["int s3[3] = '{1, 2, 3};", "int d3[2:0] = '{4, 5, 6};", "bit no;"],
     "no ? s3 : d3", [4, 5, 6], True),
    ("parameter", ["localparam int P[3] = '{31, 32, 33};"], "P", [31, 32, 33], True),
    ("queue", ["int q[$] = '{1, 2, 3};"], "q", [1, 2, 3], False),
    ("dynamic", ["int d[] = '{4, 5, 6};"], "d", [4, 5, 6], False),
    ("queue_slice", ["int q4[$] = '{1, 2, 3, 4};"], "q4[1:$]", [2, 3, 4], False),
    ("concatenation", ["int s2[2] = '{1, 2};"], "{s2, 9}", [1, 2, 9], False),
    ("concatenation_queue", ["int q2[$] = '{1, 2};"], "{9, q2}", [9, 1, 2], False),
    ("map", ["int s3[3] = '{1, 2, 3};"], "s3.map with (item * 10)", [10, 20, 30], True),
    ("cast", ["int q[$] = '{1, 2, 3};"], "three_t'(q)", [1, 2, 3], True),
]


def source_files():
    for name, decls, source, values, untyped in SOURCES:
        d = Design(f"source_{name}", f"the source is a {name.replace('_', ' ')}", "10.9 7.6 10.10")
        d.declare("typedef int three_t[3];", *decls, "int a, b, c, v[3];", "int k;")
        for label, statement, names in (
                ("typed", "three_t'{a, b, c} = {};", "abc"),
                ("untyped", "'{c, b, a} = {};", "cba"),
                ("nonblocking", "three_t'{b, c, a} <= {}; #1;", "bca"),
                ("delayed", "three_t'{c, a, b} = #1 {};", "cab"),
                ("elements", "k = 2; three_t'{v[k], v[k - 1], v[0]} = {};",
                 ["v[2]", "v[1]", "v[0]"])):
            if label == "untyped" and not untyped:
                continue
            d.add("a = -1; b = -1; c = -1;", statement.replace("{};", f"{source};"))
            d.numbers(label, names, values)
        yield d


FORMS = [
    # name, the statement with # for the target and {} for the source, what
    # follows it, the time that it takes.
    ("blocking", "# = {};", [], 0),
    ("nonblocking", "# <= {};", ["#1;"], 1),
    ("nonblocking_delay", "# <= #2 {};", ["#3;"], 3),
    ("nonblocking_event", "# <= @(go) {};", ["#1 ->go;", "#1;"], 2),
    ("nonblocking_repeat", "# <= repeat (2) @(go) {};", ["#1 ->go;", "#1 ->go;", "#1;"], 3),
    ("delay", "# = #2 {};", [], 2),
    ("event", "fork #2 ->go; join_none # = @(go) {};", [], 2),
    ("repeat", "fork repeat (2) #1 ->go; join_none # = repeat (2) @(go) {};", [], 2),
]


def size_files():
    """A source of another size assigns nothing, in every form."""
    for name, statement, after, time in FORMS:
        d = Design(f"size_{name}", f"sources of every size: {name.replace('_', ' ')}",
                   "10.9 7.6 10.10")
        d.declare("typedef int three_t[3];", "int d[], q[$];", "int a, b, v[2], k;", "event go;")
        now = 0
        for source, extra in (("d", []), ("{q, 9}", [9])):
            for label, count in (("empty", 0), ("short", 2), ("right", 3), ("long", 4)):
                count -= len(extra)
                if count < 0:
                    continue
                container = source.strip("{}").split(",")[0]
                given = list(range(1, count + 1)) + extra
                fill = f"{container} = '{{{join(given[:count])}}};" if count else \
                    f"{container}.delete();"
                right = len(given) == 3
                mark = f"{source}{label}"
                d.add(fill, "a = 71; b = 72; v = '{73, 74}; k = 1;",
                      f"«{mark}»" + statement.replace("#", "three_t'{a, v[k], b}", 1)
                      .replace("{};", f"{source};") if name not in ("event", "repeat") else
                      f"«{mark}»" + statement.replace("# =", "three_t'{a, v[k], b} =")
                      .replace("{};", f"{source};"), *after)
                d.numbers(f"{source} {label}", ["a", "v[0]", "v[1]", "b"],
                          [given[0], 73, given[1], given[2]] if right else [71, 73, 74, 72])
                if not right:
                    d.messages.append((mark, f"error: {SIZE_MESSAGE} [top @ {now}ns]"))
                # An assignment that does nothing still waits for its control.
                now += time
        yield d


# --- The forms and places ---------------------------------------------------------------------------

def form_files():
    """The values are read when the statement starts. The selects are
    evaluated then too for a nonblocking assignment, and after the control
    for a blocking one (10.4.1, 10.4.2, 9.4.5)."""
    for name, statement, after, time in FORMS:
        d = Design(f"form_{name}", f"the assignment is {name.replace('_', ' ')}",
                   "10.9 10.4.1 10.4.2 9.4.5")
        d.declare("typedef int three_t[3];", "int s[3], v[4], a, b, k;", "event go;")
        late = time and not name.startswith("nonblocking")
        for label, kind in (("untyped", ""), ("typed", "three_t")):
            target = f"{kind}'{{v[k], a, v[k + 1]}}"
            text = statement.replace("# =", f"{target} =").replace("# <=", f"{target} <=")
            d.add("s = '{1, 2, 3}; v = '{0, 0, 0, 0}; a = 0; k = 0;")
            if late:
                d.add("fork", "  #1 begin s = '{91, 92, 93}; k = 2; end",
                      f"  begin {text.replace('{};', 's;')} end", "join")
            else:
                d.add(text.replace("{};", "s;"))
                if time:
                    d.add("s = '{91, 92, 93}; k = 2;", *after)
            d.numbers(label, ["v[0]", "v[1]", "v[2]", "v[3]", "a"],
                      [0, 0, 1, 3, 2] if late else [1, 3, 0, 0, 2])
        yield d


SHARED = ["typedef int three_t[3];", "typedef struct { int n; byte b; } one_t;",
          "int s[3] = '{1, 2, 3};", "one_t o = '{4, 5};",
          "function automatic void show(string n, int x, int y, int z);",
          '  $display("%s: %0d %0d %0d", n, x, y, z);', "endfunction"]


def place_body(d):
    """Assignments to patterns, as they stand in any procedural code."""
    d.expected += ["array: 1 2 3", "swapped: 3 1 2", "structure: 4 5 2", "element: 8 1 9"]
    return ["'{a, b, c} = s;", 'show("array", a, b, c);', "three_t'{b, c, a} = '{a, b, c};",
            'show("swapped", a, b, c);', "'{a, x} = o;", 'show("structure", a, x, c);', "k = 1;",
            "three_t'{v[k - 1], k, v[1]} = '{8, 1, 9};", 'show("element", v[0], k, v[1]);']


def place_files():
    local = ["int a, b, c, k;", "int v[2];", "byte x;"]

    def design(name, title):
        return Design(f"place_{name}", f"the assignments are in {title}")

    for name, title, opening, closing, call in (
            ("function_automatic", "an automatic function", "function automatic void run();",
             "endfunction", "run();"),
            ("function_static", "a static function", "function void run();", "endfunction", "run();"),
            ("task_automatic", "an automatic task", "task automatic run();", "endtask", "run();"),
            ("task_static", "a static task", "task run();", "endtask", "run();")):
        d = design(name, title)
        d.declare(*SHARED, opening, *(f"  {line}" for line in (*local, *place_body(d))), closing)
        d.add(call)
        yield d
    d = design("method", "a class method")
    d.declare(*SHARED, "class box_c;", "  int a, b;", "  function void run();",
              "    int c, k, v[2];", "    byte x;", *(f"    {line}" for line in place_body(d)),
              "  endfunction", "endclass", "box_c box = new;")
    d.add("box.run();")
    yield d
    d = design("fork", "a branch of a fork")
    d.declare(*SHARED)
    d.add("fork", "  begin", *(f"    automatic {line}" for line in local), "    #1;",
          *(f"    {line}" for line in place_body(d)), "  end", "join")
    yield d
    d = design("package", "a function of a package")
    d.before = ["package pack;", *(f"  {line}" for line in SHARED),
                "  function automatic void run();",
                *(f"    {line}" for line in (*local, *place_body(d))), "  endfunction", "endpackage",
                ""]
    d.add("pack::run();")
    yield d
    d = design("interface", "a function of an interface, called through a virtual one")
    d.before = ["interface bus;", *(f"  {line}" for line in (*SHARED, *local)),
                "  function automatic void run();", *(f"    {line}" for line in place_body(d)),
                "  endfunction", "endinterface", ""]
    d.declare("bus b();", "virtual bus v = b;")
    d.add("v.run();")
    yield d
    d = design("program", "a program")
    d.before = ["program other;", *(f"  {line}" for line in (*SHARED, *local)), "  initial begin",
                *(f"    {line}" for line in place_body(d)), "  end", "endprogram", ""]
    d.declare("other p();")
    yield d
    d = design("generate", "a generate block")
    d.declare(*SHARED, "for (genvar i = 1; i < 2; i++) begin : g", *(f"  {line}" for line in local),
              "  initial begin", *(f"    {line}" for line in place_body(d)), "  end", "end")
    yield d
    d = design("final", "a final procedure")
    d.declare(*SHARED, *local, "final begin", *(f"  {line}" for line in place_body(d)), "end")
    yield d
    d = design("for", "the head of a for loop")
    d.declare(*SHARED, "int a, b, c;")
    d.add("for ('{a, b, c} = s; a < 3; three_t'{b, c, a} = '{c, b, a + 1})",
          '  show("loop", a, b, c);', 'show("after", a, b, c);')
    d.expected += ["loop: 1 2 3", "loop: 2 3 2", "after: 3 2 3"]
    yield d
    d = design("reference", "a subroutine, on its ref arguments")
    d.declare(*SHARED, "int a, b, v[3];", "function automatic void run(ref int r, ref int z[3]);",
              "  '{r, z[2], z[0]} = s;", "endfunction")
    d.add("run(a, v);", 'show("reference", a, v[2], v[0]);')
    # A ref static argument names a static variable, so it takes a
    # nonblocking assignment (10.4.2, 13.5.2).
    d.declare("task automatic later(ref static int r);", "  '{v[1], r, b} <= s;", "endtask")
    d.add("later(a);", "#1;", 'show("static", v[1], a, b);')
    d.expected += ["reference: 1 2 3", "static: 1 2 3"]
    yield d
    d = design("virtual_packed", "a packed pattern of members behind a virtual interface")
    d.before = ["interface bus;", "  byte u, w;", "endinterface", ""]
    d.declare("typedef struct packed { byte h; byte l; } word_t;", "bus b();", "virtual bus v = b;",
              "byte seen;", "always_comb seen = b.u + b.w;")
    d.add("word_t'{v.u, v.w} = 16'h0506;", "#0;")
    d.numbers("packed", ["b.u", "b.w", "seen"], [5, 6, 11])
    d.add("word_t'{v.w, v.u} = #1 16'h0708;", "#0;")
    d.numbers("delayed", ["b.u", "b.w", "seen"], [8, 7, 15])
    yield d

    # The sensitivity of always_comb and always @* has what a select in the
    # pattern reads, but not what is written.
    for name, title, opening in (("always_comb", "always_comb", "always_comb"),
                                 ("always_star", "always @*", "always @*"),
                                 ("always_latch", "always_latch", "always_latch")):
        d = design(name, f"{title} procedures")
        d.declare("typedef logic [7:0] two_t[2];", "two_t s = '{1, 2};", "logic [7:0] u, v[3];",
                  "int k, n;", f"{opening} begin", "  two_t'{v[k], u} = s;", "  n++;", "end")
        start = 1 if name != "always_star" else 0
        d.add("#1 s = '{3, 4};", "#1;")
        d.numbers("source", ["v[0]", "u", "n"], [3, 4, start + 1])
        d.add("k = 2;", "#1;")
        d.numbers("select", ["v[0]", "v[2]", "u", "n"], [3, 3, 4, start + 2])
        d.add("force u = 9;", "#1;")
        d.numbers("target", ["u", "n"], [9, start + 2])
        yield d
    d = design("always_ff", "always_ff procedures")
    d.declare("typedef logic [7:0] two_t[2];", "two_t s = '{1, 2};", "logic [7:0] u, v;",
              "bit clk;", "always_ff @(posedge clk) begin", "  '{u, v} <= two_t'{v, u};",
              "  if (s[0] != 0) '{u, v} <= s;", "end")
    for label, change, values in (("load", "", [1, 2]), ("swap", "s[0] = 0;", [2, 1]),
                                  ("again", "", [1, 2])):
        d.add(*([change] if change else []), "#1 clk = 1;", "#1 clk = 0;")
        d.numbers(label, "uv", values)
    yield d
    d = design("continuous", "continuous assignments")
    d.declare("typedef logic [7:0] two_t[2];", "typedef struct { shortint h; byte l; } mixed_t;",
              "two_t s = '{1, 2};", "mixed_t m = '{16'h0304, 5};", "logic [7:0] a, b, z[2];",
              "wire [7:0] u, v, p, q, r, t, x, y;", "wire [7:0] w[2];", "assign '{a, z[1]} = s;",
              "assign '{u, v} = s;", "assign '{{p, q}, r} = m;", "assign #2 two_t'{t, w[1]} = s;",
              "assign (strong0, weak1) '{x, y} = s;", "assign x = 8'h0f;", "assign z[0] = 7;")
    d.add("#3;")
    d.numbers("variables", ["a", "z[0]", "z[1]"], [1, 7, 2])
    d.numbers("nets", "uv", [1, 2])
    d.numbers("concatenation", "pqr", [3, 4, 5])
    d.numbers("delay", ["t", "w[1]"], [1, 2])
    # Bit 0 is 1 from both; bits 1 to 3 are a strong 0 against a strong 1.
    d.show("strength", "%b", "xy", ["0000xxx1", "00000010"])
    d.add("s = '{6, 8};", "#1;")
    d.numbers("after 1", ["a", "z[1]", "u", "v", "t", "w[1]"], [6, 8, 6, 8, 1, 2])
    d.add("#2;")
    d.numbers("after 3", ["t", "w[1]"], [6, 8])
    yield d


# --- Arguments and ports --------------------------------------------------------------------------------

def argument_files():
    for direction in ("output", "inout"):
        d = Design(f"argument_{direction}", f"{direction} arguments", "10.9 10.8 13.5")
        first = "a = 1; b = 2; c = 3;"
        # An inout formal starts as the actual, an output one as 0.
        change = "z = '{z[0] + 10, z[1] + 20, z[2] + 30};"
        values = [11, 22, 33] if direction == "inout" else [10, 20, 30]
        d.declare("typedef int three_t[3];", "typedef struct { int p; int q[2]; } mixed_t;",
                  "int a, b, c, v[5], k, calls;",
                  f"function automatic void fa({direction} three_t z); {change} endfunction",
                  f"function void fs({direction} three_t z); if (calls++ < 9) {change} endfunction"
                  if direction == "inout" else f"function void fs({direction} three_t z); "
                  "z = '{10, 20, 30}; endfunction",
                  f"function automatic int fr({direction} three_t z); {change} return 5; endfunction",
                  f"task automatic ta({direction} three_t z); #1 {change} endtask",
                  f"function automatic void fm({direction} mixed_t z);",
                  "  z = '{z.p + 10, '{z.q[0] + 20, z.q[1] + 30}};", "endfunction",
                  f"function automatic void two({direction} three_t y, {direction} int z[2:0]);",
                  "  y = '{z[2] + 1, z[1] + 1, z[0] + 1};", "  z = '{7, 8, 9};", "endfunction",
                  "class box_c;", f"  function new({direction} three_t z); {change} endfunction",
                  f"  virtual function void m({direction} three_t z); {change} endfunction",
                  f"  static function void st({direction} three_t z); {change} endfunction",
                  "endclass", "box_c box;", "function automatic int next(); k++; return k; endfunction")
        for label, call in (("function", "fa('{a, b, c});"), ("typed", "fa(three_t'{a, b, c});"),
                            ("static function", "fs('{a, b, c});"),
                            ("result", "k = fr('{a, b, c});"), ("task", "ta('{a, b, c});"),
                            ("by name", "fa(.z('{a, b, c}));"),
                            ("constructor", "box = new('{a, b, c});"),
                            ("method", "box.m('{a, b, c});"),
                            ("static method", "box_c::st('{a, b, c});"),
                            ("mixed", "fm('{a, '{b, c}});"), ("slice", "fm('{a, v[1:2]});")):
            if label == "slice":
                d.add("a = 1; v = '{0, 2, 3, 0, 0};", call)
                d.numbers(label, ["a", "v[0]", "v[1]", "v[2]", "v[3]"], [values[0], 0, *values[1:], 0])
                continue
            d.add(first, call)
            d.numbers(label, "abc", values)
        # The copies return from the left, so the second argument wins.
        d.add(first, "two('{a, b, c}, '{c, a, b});")
        d.numbers("two arguments", "abc", [8, 9, 7])
        # The selects of an inout argument are evaluated at the call and
        # again when it returns (SIR_SPEC.md 8).
        d.add("v = '{5, 6, 7, 8, 9}; k = 0;", "fa('{v[next()], a, v[next()]});")
        d.numbers("selects", ["v[0]", "v[1]", "v[2]", "v[3]", "v[4]", "k"],
                  [5, 6, 7, 16, 37, 4] if direction == "inout" else [5, 10, 30, 8, 9, 2])
        yield d


# name, the type of the values, the type of the variables, the declarations,
# and two values in binary. Each has as many bits as the other.
CONVERSIONS = [
    ("two_state", "logic [31:0]", "int", [], ["1" + "x" * 15 + "0" * 14 + "z1", "z" * 32]),
    ("four_state", "bit [7:0]", "logic signed [7:0]", [], ["10000001", "01111110"]),
    ("unsigned", "byte", "bit [7:0]", [], ["11111011", "00000101"]),
    ("signed", "logic [64:0]", "bit signed [64:0]", [], ["1x" + "01" * 31 + "z", "x" + "1" * 64]),
    ("from_enum", "state_t", "logic [1:0]",
     ["typedef enum bit [1:0] {IDLE, RUN, STOP} state_t;"], ["01", "10"]),
    ("to_packed", "logic [8:0]", "word_t",
     ["typedef struct packed { bit [3:0] h; bit [4:0] l; } word_t;"], ["1x0z11111", "00001x0x1"]),
]


def convert_files():
    """A value takes the type of the variable: the bits stay, and a 2-state
    variable has 0 for x and z (6.3.1)."""
    for name, source, target, types, values in CONVERSIONS:
        d = Design(f"convert_{name}", f"{source} to {target}", "10.9 6.3.1 10.7 13.5 23.3.3")
        width = len(values[0])
        literals = [f"{source}'({width}'b{v})" if name == "from_enum" else f"{width}'b{v}"
                    for v in values]
        two_state = not target.startswith("logic")
        bits = [v.replace("x", "0").replace("z", "0") if two_state else v for v in values]
        d.before = [*types, f"module leaf(output {source} o[2]);",
                    f"  initial #1 o = '{{{join(literals)}}};", "endmodule", ""]
        d.declare(f"typedef {source} pair_t[2];",
                  f"typedef struct {{ {source} p; {source} q; }} both_t;",
                  f"pair_t s = '{{{join(literals)}}};", f"both_t r = '{{{join(literals)}}};",
                  f"{target} a, b, c, e, pa, pb;", "leaf u('{pa, pb});", "assign '{c, e} = s;",
                  "function automatic void give(output pair_t o); o = s; endfunction",
                  "function automatic void swap(inout pair_t o); o = '{o[1], o[0]}; endfunction",
                  "task automatic later(output pair_t o); #1 o = s; endtask")
        for label, code, expected in (
                ("blocking", "'{a, b} = s;", bits), ("typed", "pair_t'{b, a} = s;", bits[::-1]),
                ("structure", "both_t'{a, b} = r;", bits),
                ("nonblocking", "'{b, a} <= s; #1;", bits[::-1]),
                ("delayed", "'{a, b} = #1 s;", bits), ("output", "give('{b, a});", bits[::-1]),
                ("inout", "swap('{b, a});", bits), ("task", "later('{b, a});", bits[::-1])):
            d.add(code)
            d.show(label, "%b", "ab", expected)
        d.show("continuous", "%b", "ce", bits)
        d.show("port", "%b", ["pa", "pb"], bits)
        yield d


def port_files():
    d = Design("port_variables", "output ports connected to variables", "10.9 10.8 23.3.3.2")
    d.before = ["typedef struct { int n; byte b; } one_t;",
                "typedef struct packed { byte h; byte l; } word_t;",
                "module leaf(output int x[3], output one_t s, output word_t w);",
                "  int k = 1;", "  assign x = '{k, k + 1, k + 2};", "  always_comb s = '{k + 3, 5};",
                "  initial begin", "    w = 16'h0607;", "    #1 k = 11;", "    #1 w = 16'h0809;",
                "  end", "endmodule", ""]
    for name in ("p", "n"):
        d.declare(f"int {name}a, {name}b[3];", f"one_t {name}s;", f"byte {name}h, {name}l;")
    d.declare("leaf u('{pa, pb[2], pb[0]}, '{ps.n, ps.b}, '{ph, pl});",
              "typedef int three_t[3];",
              "leaf v(.w(word_t'{nh, nl}), .x(three_t'{nb[1], na, nb[0]}), .s('{ns.n, ns.b}));")
    for label, wait, x, s, w in (("start", "#0.5;", (1, 2, 3), 4, (6, 7)),
                                 ("array", "#1;", (11, 12, 13), 14, (6, 7)),
                                 ("word", "#1;", (11, 12, 13), 14, (8, 9))):
        d.add(wait)
        d.numbers(f"{label} by position", ["pa", "pb[2]", "pb[0]", "ps.n", "ps.b", "ph", "pl"],
                  [*x, s, 5, *w])
        d.numbers(f"{label} by name", ["nb[1]", "na", "nb[0]", "ns.n", "ns.b", "nh", "nl"],
                  [*x, s, 5, *w])
    yield d
    d = Design("port_nets", "output ports connected to nets, and slices", "10.9 10.8 23.3.3")
    d.before = ["module leaf(output logic [7:0] x[2]);", "  initial begin", "    x = '{1, 2};",
                "    #1 x = '{3, 4};", "  end", "endmodule", ""]
    d.declare("typedef logic [7:0] two_t[2];", "wire [7:0] u, v, w[3];", "logic [7:0] s[4:0];",
              "logic [15:0] h;", "leaf a('{u, v});", "leaf b(two_t'{w[2], w[0]});", "leaf c(s[3:2]);",
              "leaf e('{h[7:0], h[15:8]});", "assign u = 8'h03;")
    for label, wait, one, two in (("start", "#0.5;", 1, 2), ("later", "#1;", 3, 4)):
        d.add(wait)
        d.show(f"{label} nets", "%b", "uv",
               ["000000x1" if one == 1 else "00000011", f"{two:08b}"])
        d.numbers(f"{label} elements", ["w[2]", "w[0]"], [one, two])
        d.show(f"{label} slice", "%h", ["s[4]", "s[3]", "s[2]", "s[1]"],
               ["xx", f"{one:02x}", f"{two:02x}", "xx"])
        d.show(f"{label} parts", "%h", "h", [f"{two:02x}{one:02x}"])
    yield d


# --- The order ----------------------------------------------------------------------------------------------

class Memory:
    """The model of an array of int that a pattern writes."""

    def __init__(self, values):
        self.values = list(values)

    def write(self, places, values):
        for place, value in zip(places, values):
            if place is not None and 0 <= place < len(self.values):
                self.values[place] = value


def order_files():
    d = Design("order_aliases", "targets among the sources", "10.9 10.4.1")
    d.declare("typedef int four_t[4];", "int v[4];", "int a, b, c, e;", "bit no;",
              "function automatic four_t same(); return v; endfunction")
    for label, places in (("reversed", (3, 2, 1, 0)), ("rotated", (1, 2, 3, 0)),
                          ("crossed", (2, 3, 0, 1))):
        target = "'{" + join(f"v[{p}]" for p in places) + "}"
        for source in ("v", "same()", "no ? same() : v"):
            m = Memory((1, 2, 3, 4))
            m.write(places, (1, 2, 3, 4))
            d.add("v = '{1, 2, 3, 4};", f"{target} = {source};")
            d.show(f"{label} from {source.replace('?', 'or')}", "%0d",
                   [f"v[{k}]" for k in range(4)], m.values)
    for label, source, values in (("permuted", "'{b, c, e, a}", (2, 3, 4, 1)),
                                  ("sums", "'{a + b, b + c, c + e, e + a}", (3, 5, 7, 5))):
        for form in ("=", "<=", "= #1"):
            d.add("a = 1; b = 2; c = 3; e = 4;",
                  f"four_t'{{a, b, c, e}} {form} {source};" + (" #1;" if form == "<=" else ""))
            d.numbers(f"{label} {form}", "abce", values)
    yield d

    d = Design("order_twice", "the last element that names a variable wins", "10.9 10.4.2")
    d.declare("typedef int three_t[3];", "typedef logic [3:0] parts_t[3];",
              "int s[3] = '{1, 2, 3}, a, b, v[3], k;", "parts_t p = '{4'h1, 4'h2, 4'h3};",
              "logic [7:0] w;", "function automatic void give(output three_t z); z = s; endfunction")
    for label, statement, names, values in (
            ("first two", "'{a, a, b} = s;", "ab", (2, 3)),
            ("last two", "'{b, a, a} = s;", "ab", (3, 1)),
            ("all", "'{a, a, a} = s;", "a", (3,)),
            ("nonblocking", "'{a, b, a} <= s; #1;", "ab", (3, 2)),
            ("delayed", "'{a, b, a} = #1 s;", "ab", (3, 2)),
            ("output", "give('{a, b, a});", "ab", (3, 2)),
            ("same select", "k = 1; '{v[k], b, v[1]} = s;", ["v[1]", "b"], (3, 2)),
            ("overlapping parts", "w = 0; '{w[3:0], w[5:2], w[7:4]} = p;", "w", (0x39,))):
        d.add("a = 0; b = 0;", statement)
        d.numbers(label, names, values)
    yield d

    d = Design("order_selects", "each value, then each select, then each write", "10.9 10.4.1 10.4.2")
    d.declare("typedef int three_t[3];", "int v[8], a, b, k;", "string log;",
              "function automatic int f(string n, int r); log = {log, \" \", n}; return r; endfunction",
              "function automatic int at(string n); log = {log, \" \", n}; return k; endfunction")
    source = '\'{f("s0", 5), f("s1", 6), f("s2", 7)}'
    calls = "s0 s1 s2 t0 t1 t2"

    def step(label, statements, names, values, log, d=d):
        d.add('log = "";', *statements, f'$display("{label}:%s:{" %0d" * len(names)}", log, '
                                        f"{join(names)});")
        d.expected.append(f"{label}: {log}: " + " ".join(map(str, values)))

    step("blocking", [f'three_t\'{{v[f("t0", 2)], v[f("t1", 0)], v[f("t2", 1)]}} = {source};'],
         ["v[0]", "v[1]", "v[2]"], [6, 7, 5], calls)
    step("nonblocking", ["k = 3;", f'three_t\'{{v[at("t0")], a, b}} <= #2 {source};', "k = 4;",
                         "#3;"], ["v[3]", "v[4]", "a", "b"], [5, 0, 6, 7], "s0 s1 s2 t0")
    step("delayed", ["k = 5;", f'fork three_t\'{{v[at("t0")], a, b}} = #2 {source};', "  #1 k = 6;",
                     "join"], ["v[5]", "v[6]", "a", "b"], [0, 5, 6, 7], "s0 s1 s2 t0")
    # No select sees a write of its own assignment.
    d.add("k = 0;", "three_t'{k, v[k], v[k + 1]} = '{4, 31, 32};")
    d.numbers("select of a target", ["k", "v[0]", "v[1]", "v[4]"], [4, 31, 32, 0])
    d.add("k = 7;", "three_t'{v[k], k, v[k - 1]} <= '{33, 0, 34};", "#1;")
    d.numbers("and nonblocking", ["k", "v[7]", "v[6]", "v[0]"], [0, 33, 34, 31])
    yield d

    d = Design("order_invalid", "an element with an invalid select is not written",
               "10.9 7.4.6 11.5.1")
    d.declare("typedef int three_t[3];", "int s[3] = '{1, 2, 3}, v[3], a, b;",
              "logic [7:0] w;", "logic [3:0] p[3] = '{4'h1, 4'h2, 4'h3}, z;", "integer k;",
              "function automatic void give(output three_t o); o = s; endfunction")
    for label, index, place in (("below", "-1", None), ("above", "3", None), ("far", "1 << 30", None),
                                ("unknown", "'x", None), ("inside", "1", 1)):
        for form, statement in (("", "'{a, v[k], b} = s;"), (" nonblocking", "'{a, v[k], b} <= s; #1;"),
                                (" delayed", "'{a, v[k], b} = #1 s;"),
                                (" output", "give('{a, v[k], b});")):
            m = Memory((71, 72, 73))
            m.write((place,), (2,))
            d.add(f"v = '{{71, 72, 73}}; a = 0; b = 0; k = {index};", statement)
            d.numbers(label + form, ["a", "b", "v[0]", "v[1]", "v[2]"], [1, 3, *m.values])
    d.add("w = 0; k = 'x;", "'{w[k +: 4], z, w[3:0]} = p;")
    d.show("part select", "%h", "wz", ["03", "2"])
    d.add("w = 0; k = 6;", "'{w[k +: 4], z, w[3:0]} = p;")
    d.show("part outside", "%h", "wz", ["43", "2"])
    yield d

    d = Design("order_invalid_containers", "an element of a queue or an associative array with an "
               "invalid index is not written", "10.9 7.8.6 7.10.1")
    d.declare("int s[3] = '{1, 2, 3}, a, q[$], am[int];", "integer k;")
    for label, index in (("far", "5"), ("unknown", "'x")):
        d.add(f"q = '{{8, 9}}; a = 0; k = {index};", f"«queue {label}»'{{q[k], a, q[0]}} = s;")
        d.show(f"queue {label}", "%p", "q", ["'{3, 9}"])
        d.numbers("and the next", "a", [2])
        d.messages.append((f"queue {label}", "warning: write to an invalid queue index is ignored"))
    d.add("k = 'x;", "«associative»'{am[k], a, am[4]} = s;")
    d.numbers("associative", ["am.num()", "am[4]", "a"], [1, 3, 2])
    d.messages.append(("associative", "warning: associative array index contains X or Z"))
    yield d


# --- What is illegal ---------------------------------------------------------------------------------------------

ILLEGAL_DECLS = ["typedef int two_t[2];", "typedef struct packed { byte h; byte l; } word_t;",
                 "two_t s = '{1, 2};", "int i, j;", "byte x, y;"]

ILLEGAL = [
    # name, why, clauses, more declarations, the statement or the module item
    # with «» at the position of the error, the error.
    ("real", "a real is not of a bit-stream type (10.9, 6.24.3)", "10.9 6.24.3",
     ["struct { real r; int n; } t;", "real r;"], "'{«»r, i} = t;", TYPE_MESSAGE),
    ("real_typed", "a real is not of a bit-stream type (10.9, 6.24.3)", "10.9 6.24.3",
     ["typedef real reals_t[2];", "reals_t t;", "real r, q;"], "reals_t'{«»r, q} = t;", TYPE_MESSAGE),
    ("real_nested", "a real is not of a bit-stream type (10.9, 6.24.3)", "10.9 6.24.3",
     ["struct { int n; struct { int m; shortreal r; } in; } t;", "shortreal r;"],
     "'{i, '{j, «»r}} <= t;", TYPE_MESSAGE),
    ("real_row", "an array of reals is not of a bit-stream type (10.9, 6.24.3)", "10.9 6.24.3",
     ["real m[2][2];", "real r[2], q[2];"], "'{«»r, q} = m;", TYPE_MESSAGE),
    ("real_argument", "a real is not of a bit-stream type (10.9, 6.24.3)", "10.9 6.24.3 13.5",
     ["real r, q;", "function automatic void f(output real o[2]); endfunction"], "f('{«»r, q});",
     TYPE_MESSAGE),
    ("event", "an event is not of a bit-stream type (10.9, 6.24.3)", "10.9 6.24.3",
     ["event t[2], e, f;"], "'{«»e, f} = t;", TYPE_MESSAGE),
    ("chandle", "a chandle is not of a bit-stream type (10.9, 6.24.3)", "10.9 6.24.3",
     ["chandle t[2], e, f;"], "'{«»e, f} = t;", TYPE_MESSAGE),
    ("too_few", "every element of the array has its variable (10.9)", "10.9 7.6", ["int t[3];"],
     "«»'{i, j} = t;", "assignment pattern for 'int$[3]' requires 3 elements but 2 were provided"),
    ("too_many", "every variable has its element of the array (10.9)", "10.9 7.6", [],
     "«»'{i, j, x} = s;", "assignment pattern for 'two_t' (aka 'int$[2]') requires 2 elements but 3 were provided"),
    ("members", "every member of the structure has its variable (10.9)", "10.9.2",
     ["struct { int a; int b; int c; } t;"], "«»'{i, j} = t;", "assignment pattern for 'struct{int a, int b, int c}' requires 3 elements but 2 were "
     "provided"),
    ("width", "the variables have as many bits as the elements (10.9)", "10.9", [],
     "'{«»x, j} = s;", "left-hand assignment pattern element of type 'byte' should be a bit-stream type with the "
     "same number of bits as 'int'"),
    ("width_member", "the variables have as many bits as the members (10.9)", "10.9",
     ["struct { int a; byte b; } t;"], "'{i, «»j} = t;", "left-hand assignment pattern element of type 'int' should be a bit-stream type with the "
     "same number of bits as 'byte'"),
    ("width_packed", "the variables have as many bits as the members (10.9)", "10.9", [],
     "word_t'{x, «»j} = 16'h1;", "left-hand assignment pattern element of type 'int' should be a bit-stream type with the "
     "same number of bits as 'byte'"),
    ("width_value", "the value has as many bits as the packed pattern (10.9)", "10.9", [],
     "word_t'{x, y} = «»24'h1;", "right-hand side of type 'bit[23:0]' should have the same number of "
     "bits as the left-hand assignment pattern type 'word_t'"),
    ("keys", "the pattern is positional (10.9)", "10.9", ["struct { int a; int b; } t;"],
     "«»'{a: i, b: j} = t;", "expression is not assignable"),
    ("default", "the pattern is positional (10.9)", "10.9", [], "«»'{default: i} = s;", "expression is not assignable"),
    ("replication", "the pattern is positional, without replication (10.9)", "10.9", [],
     "«»'{2{i}} = s;", "expression is not assignable"),
    ("literal", "a literal is not a variable (10.9, 10.4)", "10.9 10.4", [], "'{i, «»3} = s;", "expression is not assignable"),
    ("sum", "a sum is not a variable (10.9, 10.4)", "10.9 10.4", [], "'{i, «»i + j} = s;", "expression is not assignable"),
    ("parameter", "a parameter is not a variable (10.9, 6.20)", "10.9 6.20", ["localparam int P = 1;"],
     "'{i, «»P} = s;", "constant 'P' is not modifiable"),
    ("constant", "a const variable is not written (10.9, 6.20.6)", "10.9 6.20.6",
     ["const int K = 1;"], "'{i, «»K} = s;", "cannot assign to read-only variable 'K'"),
    ("net", "a net is not written in a procedure (10.9, 10.4)", "10.9 10.4", ["wire [31:0] n;"],
     "'{i, «»n} = s;", "cannot assign to a net within a procedural context"),
    ("enumeration", "an int is not assigned to an enumeration (10.9, 6.19.3)", "10.9 6.19.3",
     ["enum int {A, B} e;"], "'{i, «»e} = s;", "value of type 'int' cannot be assigned to type 'enum{A, B}'"),
    ("automatic", "an automatic variable takes no nonblocking assignment (10.4.2)", "10.9 10.4.2",
     [], "begin automatic int k; '{i, «»k} <= s; end", "nonblocking assignment to automatic variable 'k' is not allowed"),
    ("automatic_element", "an automatic variable takes no nonblocking assignment (10.4.2)",
     "10.9 10.4.2", [], "begin automatic struct { int n[2]; } k; '{i, «»k.n[j]} <= s; end",
     "nonblocking assignment to automatic variable 'k' is not allowed"),
    ("automatic_nested", "an automatic variable takes no nonblocking assignment (10.4.2)",
     "10.9 10.4.2", ["int m[2][2];"], "begin automatic int k; '{s, '{i, «»k}} <= m; end",
     "nonblocking assignment to automatic variable 'k' is not allowed"),
    ("automatic_packed", "an automatic variable takes no nonblocking assignment (10.4.2)",
     "10.9 10.4.2", [], "begin automatic byte k; word_t'{x, «»k} <= 16'h1; end",
     "nonblocking assignment to automatic variable 'k' is not allowed"),
    ("automatic_concatenation", "an automatic variable takes no nonblocking assignment (10.4.2)",
     "10.9 10.4.2 11.4.12", ["logic [15:0] h;"],
     "begin automatic logic [15:0] k; '{i, {h, «»k}} <= s; end",
     "nonblocking assignment to automatic variable 'k' is not allowed"),
    ("automatic_ref", "a ref argument takes no nonblocking assignment (10.4.2, 13.5.2)",
     "10.9 10.4.2 13.5.2", ["task automatic w(ref int k); '{i, «»k} <= s; endtask"], "w(j);",
     "nonblocking assignment to automatic variable 'k' is not allowed"),
    ("compound", "an unpacked array has no += (11.4.1)", "10.9 11.4.1", [], "'{i, j} «»+= s;", "invalid operands to binary expression ('top.two_t' (aka 'int$[2]') and 'int$[2]')"),
    ("queue", "the source sets the type of the pattern, and a queue has no size (10.9)", "10.9 7.10",
     ["int q[$] = '{1, 2};"], "«»'{i, j} = q;", "lvalue assignment patterns cannot be assigned from dynamic arrays"),
    ("both_untyped", "one of the two patterns has a type (10.9)", "10.9", [],
     "'{i, j} = «»'{j, i};", "assignment pattern target type cannot be deduced in this context"),
    ("force", "a pattern is not a target of force (10.6.2)", "10.9 10.6.2", [],
     "force «»word_t'{x, y} = 16'h1;", "lvalue of force/release must be a net, a variable, a constant select of a net, or a "
     "concatenation of these"),
    ("procedural", "a pattern is not a target of a procedural continuous assignment (10.6.1)",
     "10.9 10.6.1", [], "assign «»word_t'{x, y} = 16'h1;", "lvalue of procedural assign/deassign must be a variable or concatenation of variables"),
    ("ref", "a pattern is not a variable to refer to (13.5.2)", "10.9 13.5.2",
     ["function automatic void f(ref two_t r); endfunction"], "f(«»two_t'{i, j});", "invalid expression for pass by reference; only variables, class properties, and members of "
     "unpacked structs and arrays are allowed"),
    ("drivers", "a variable has one continuous driver (10.3.2)", "10.9 10.3.2",
     ["assign '{i, j} = s;"], "assign «»i = 1;", "cannot have multiple continuous assignments to variable 'i'"),
    ("real_port", "a real is not of a bit-stream type (10.9, 6.24.3)", "10.9 6.24.3 23.3.3",
     ["real r, q;"], "leaf u('{«»r, q});", TYPE_MESSAGE),
]

# The items of a module, not statements.
ITEMS = {"drivers", "real_port"}
ILLEGAL_BEFORE = {"real_port": ["module leaf(output real o[2]);", "endmodule", ""]}


def generated():
    yield from type_files()
    yield from element_files()
    yield from shape_files()
    yield from packed_files()
    yield from source_files()
    yield from size_files()
    yield from form_files()
    yield from place_files()
    yield from argument_files()
    yield from convert_files()
    yield from port_files()
    yield from order_files()


def header(name, title, clauses, extra, kind="simulation"):
    return ["/*", f":name: {PREFIX}{name}", f":description: {title}", ":tags: arrays",
            f":type: {kind}", f":lrm: 1800-2023 {clauses}", ":oracle: spec", ":spec_check: ai",
            ":fourstate: no", ":nondeterministic: no",
            f":generator: gen_pattern_target_matrix.py@{VERSION}", ":top_module: top", *extra,
            "*/", "// Generated by tools/gen_pattern_target_matrix.py; change the generator, "
            "not this file."]


def design_files(d):
    name = PREFIX + d.name
    extra = [f":expected_stdout: @{name}.expected"]
    if d.messages:
        extra.append(f":expected_stderr: @{name}.stderr")
    lines, marks = [], {}
    for number, line in enumerate(header(d.name, d.title, d.clauses, extra) + d.body(), 1):
        if "«" in line:
            start, end = line.index("«"), line.index("»")
            marks[line[start + 1:end]] = number, start + 1
            line = line[:start] + line[end + 1:]
        lines.append(line)
    yield f"{name}.sv", "\n".join(lines) + "\n"
    yield f"{name}.expected", "\n".join(d.expected) + "\n"
    if d.messages:
        # An error of the run names its line, a warning its column too.
        yield f"{name}.stderr", "".join(
            f"{name}.sv:{line}{'' if message.startswith('error') else f':{column}'}: {message}\n"
            for (line, column), message in ((marks[m], text) for m, text in d.messages))


def files():
    out = {}
    for d in generated():
        for name, text in design_files(d):
            assert name not in out, name
            out[name] = text
    for name, why, clauses, decls, statement, error in ILLEGAL:
        body = [*ILLEGAL_BEFORE.get(name, []), "module top;",
                *(f"  {d}" for d in (*ILLEGAL_DECLS, *decls)),
                f"  {statement}" if name in ITEMS else f"  initial {statement}", "endmodule"]
        extra = [f":should_fail_because: {why}", ":expected_error: @"]
        text = header(f"illegal_{name}", f"illegal: {why}", clauses, extra, "elaboration") + body
        line = next(n for n, t in enumerate(text, 1) if "«»" in t)
        column = text[line - 1].index("«»") + 1
        text[line - 1] = text[line - 1].replace("«»", "")
        text[text.index(":expected_error: @")] = f":expected_error: {line}:{column}: error: {error}"
        out[f"{PREFIX}illegal_{name}.sv"] = "\n".join(text) + "\n"
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    wanted = files()
    present = {p.name for p in SUITE.glob(PREFIX + "*")} if SUITE.exists() else set()
    stale = []
    for name, text in wanted.items():
        path = SUITE / name
        if not path.exists() or path.read_text() != text:
            stale.append(path)
            if not args.check:
                path.write_text(text)
    for name in sorted(present - set(wanted)):
        stale.append(SUITE / name)
        if not args.check:
            (SUITE / name).unlink()
    if args.check and stale:
        for path in stale:
            print(f"out of date: {path.relative_to(ROOT)}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
