#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of the casts and typed assignment patterns whose type
has a bounded queue (6.24.1, 7.10.5, 10.9; VALUE_SEMANTICS.md 7.4).

  tools/gen_bounded_cast_matrix.py           # writes the files
  tools/gen_bounded_cast_matrix.py --check   # exit 1 if a file differs

The rule: the value of such an expression is the one that a variable of its
type would hold after the assignment. Every queue in it, at any depth, has
lost the elements beyond its own bound, wherever the value is used. An
implicit conversion has no bound of its own: the variable assigned to
applies its own.

The parts:
- element: the element type x the number of elements x the form;
- source: the kind of the operand x the bound;
- use: what is done with the value x the form;
- place: the code or declaration that holds the expression;
- nested: where the bounded queue is inside the type x the use;
- initial: initial values of fixed-size arrays of queues x the form;
- record: queues of unpacked structures x the use;
- untyped: patterns and conversions without a type of their own, which keep
  every element that the target can hold;
- twice: a cast of a cast, where each type counts;
- constant: constant expressions and functions, where a variable or parameter
  has the bound of its own type, whatever its value comes from.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SUITE = ROOT / "tests" / "suite" / "arrays"
PREFIX = "bounded_cast_"
# The version of the rules above (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1


def pattern(values):
    """What %p prints: numbers and texts, and arrays of them."""
    return "'{" + ", ".join(pattern(v) if isinstance(v, list) else str(v) for v in values) + "}"


def held(values, *bounds):
    """The value that a variable holds: a bound for each level, or None."""
    if not bounds:
        return values
    kept = values if bounds[0] is None else values[:bounds[0] + 1]
    return [held(v, *bounds[1:]) for v in kept]


class Design:
    def __init__(self, name, title):
        self.name, self.title = name, title
        self.before, self.decls, self.code, self.expected = [], [], [], []

    def declare(self, *lines):
        self.decls += [line for line in lines if line not in self.decls]

    def add(self, *lines):
        self.code += lines

    def show(self, label, value, expected):
        self.add(f'$display("{label}: %p", {value});')
        self.expected.append(f"{label}: "
                             + (pattern(expected) if isinstance(expected, list) else str(expected)))

    def body(self):
        return [*self.before, "module top;", *(f"  {d}" for d in self.decls), "  initial begin",
                *(f"    {c}" for c in self.code), "  end", "endmodule"]


# --- The element types ----------------------------------------------------------

# name, the type, its values, as %p prints them if that differs.
ELEMENTS = [
    ("int", "int", ["1", "-2", "3", "4"], None),
    ("byte", "byte", ["1", "-2", "127", "4"], None),
    ("wide", "bit [99:0]", ["100'd1", "100'd2", "100'd3", "100'd4"], ["1", "2", "3", "4"]),
    ("logic", "logic [3:0]", ["4'd1", "4'bx", "4'bz", "4'd4"], ["1", "x", "z", "4"]),
    ("real", "real", ["1.5", "2.5", "-3.5", "4.5"], None),
    ("string", "string", ['"a"', '"b"', '"c"', '"d"'], None),
    ("enum", "e_t", ["A", "B", "C", "D"], None),
]


def elements():
    for name, kind, values, shown in ELEMENTS:
        d = Design(f"element_{name}", f"bounded queues of {kind}")
        if kind == "e_t":
            d.declare("typedef enum {A, B, C, D} e_t;")
        d.declare(f"typedef {kind} element_t;", "typedef element_t b_t[$:1];",
                  "element_t q[$], r[$];")
        texts = shown or values
        for count in range(5):
            # Each count on each side of the bound, which keeps two elements.
            listed = "{" + ", ".join(values[:count]) + "}"
            expected = held(texts[:count], 1)
            d.add(f"q = {listed};", "r = b_t'(q);")
            d.show(f"cast {count}", "r", expected)
            if count:
                d.add(f"r = b_t'{listed};")
                d.show(f"pattern {count}", "r", expected)
            d.add("r = {b_t'(q), b_t'(q)};")
            d.show(f"items {count}", "r", expected * 2)
        yield d


# --- The operands ---------------------------------------------------------------

# name, declarations, the operand, its elements.
SOURCES = [
    ("queue", ["int q[$] = '{1, 2, 3, 4};"], "q", [1, 2, 3, 4]),
    ("dynamic", ["int d[] = '{1, 2, 3, 4};"], "d", [1, 2, 3, 4]),
    ("fixed", ["int f[4] = '{1, 2, 3, 4};"], "f", [1, 2, 3, 4]),
    ("fixed_down", ["int g[3:0] = '{1, 2, 3, 4};"], "g", [1, 2, 3, 4]),
    ("row", ["int m[2][4] = '{'{1, 2, 3, 4}, '{5, 6, 7, 8}};"], "m[1]", [5, 6, 7, 8]),
    ("slice", ["int q[$] = '{1, 2, 3, 4};"], "q[1:3]", [2, 3, 4]),
    ("slice_fixed", ["int f[4] = '{1, 2, 3, 4};"], "f[1:3]", [2, 3, 4]),
    ("concatenation", ["int q[$] = '{1, 2, 3, 4};"], "{q, 5}", [1, 2, 3, 4, 5]),
    ("bounded", ["int w[$:3] = '{1, 2, 3, 4};"], "w", [1, 2, 3, 4]),
    ("locator", ["int q[$] = '{1, 2, 3, 4};"], "q.find with (item > 1)", [2, 3, 4]),
    ("map", ["int q[$] = '{1, 2, 3, 4};"], "q.map with (item * 2)", [2, 4, 6, 8]),
    ("function", ["typedef int u_t[$];", "function automatic u_t made(int n);",
                  "  for (int i = 1; i <= n; i++) made.push_back(i);", "endfunction"], "made(4)",
     [1, 2, 3, 4]),
    ("conditional", ["int q[$] = '{1, 2, 3, 4}, p[$] = '{5, 6, 7};", "bit c = 0;"], "c ? q : p",
     [5, 6, 7]),
    ("property", ["class C; int p[$] = '{1, 2, 3, 4}; endclass", "C o = new;"], "o.p",
     [1, 2, 3, 4]),
    ("parentheses", ["int q[$] = '{1, 2, 3, 4};"], "((q))", [1, 2, 3, 4]),
]


def sources():
    for name, decls, operand, values in SOURCES:
        d = Design(f"source_{name}", f"casts of an operand of the kind {name}")
        d.declare("typedef int one_t[$:1];", "typedef int two_t[$:2];", "typedef int wide_t[$:9];",
                  *decls, "int r[$], dr[], fr[2];")
        for kind, bound in (("one_t", 1), ("two_t", 2), ("wide_t", 9)):
            expected = held(values, bound)
            d.add(f"r = {kind}'({operand});")
            d.show(f"{kind} queue", "r", expected)
            d.add(f"dr = {kind}'({operand});")
            d.show(f"{kind} dynamic", "dr", expected)
            d.add(f"r = {{0, {kind}'({operand}), 9}};")
            d.show(f"{kind} item", "r", [0, *expected, 9])
        d.add(f"fr = one_t'({operand});")
        d.show("fixed", "fr", held(values, 1))
        yield d


# --- What is done with the value --------------------------------------------------

# name, the expression.
FORMS = [("cast", "b_t'(q)"), ("pattern", "b_t'{1, 2, 3}"),
         ("replicated", "b_t'{2{1, 2}}"), ("cast_of_pattern", "b_t'('{1, 2, 3})")]


def uses():
    for name, value in FORMS:
        d = Design(f"use_{name}", f"every use of {value}")
        d.declare("typedef int b_t[$:1];", "typedef int u_t[$];", "int q[$] = '{1, 2, 3}, r[$];",
                  "int f2[2], f3[3], n;", "int rows[$][$], fixed[2][$];", "b_t b = '{1, 2};",
                  "class C; int p[$]; function new(int a[$]); p = a; endfunction endclass", "C o;",
                  "function automatic int size(int a[$]); return a.size(); endfunction",
                  "function automatic u_t back(); return " + value + "; endfunction",
                  "task automatic later(int a[$]); #1 r = a; endtask")
        for label, code in (("blocking", "r = {};"), ("nonblocking", "r <= {}; #1;"),
                            ("delayed", "r = #1 {};"), ("property", "o = new(r); o.p = {}; r = o.p;"),
                            ("constructor", "o = new({}); r = o.p;"), ("task", "later({});"),
                            ("new", "begin int d[]; d = new[2]({}); r = d; end")):
            d.add("r = '{7};", code.replace("{}", value))
            d.show(label, "r", [1, 2])
        d.add("r = back();")
        d.show("returned", "r", [1, 2])
        d.add(f"f2 = {value};")
        d.show("fixed target", "f2", [1, 2])
        d.add(f"f3 = {{{value}, 9}};")
        d.show("fixed item", "f3", [1, 2, 9])
        d.add(f"rows = '{{{value}, q}};")
        d.show("pattern element", "rows", [[1, 2], [1, 2, 3]])
        d.add(f"rows = {{{value}, q}};")
        d.show("row item", "rows", [[1, 2], [1, 2, 3]])
        d.add("rows.delete();", f"rows.push_back({value});")
        d.show("method argument", "rows", [[1, 2]])
        d.add(f"fixed = '{{{value}, q}};")
        d.show("fixed element", "fixed", [[1, 2], [1, 2, 3]])
        d.show("argument", f"size({value})", 2)
        d.show("printed", value, [1, 2])
        d.show("size", f"$size({value})", 2)
        d.show("inside", f"int'(3 inside {{{value}}})", 0)
        d.show("equal", f"int'({value} == b)", 1)
        if name.startswith("cast"):
            # A pattern is no primary that a method can follow (A.8.4).
            d.show("method size", f"{value}.size()", 2)
            d.show("method sum", f"{value}.sum()", 3)
            d.add(f"r = {value}.find with (item > 1);")
            d.show("method find", "r", [2])
        yield d


# --- The code around it -----------------------------------------------------------

def places():
    common = ["typedef int b_t[$:1];", "int q[$] = '{1, 2, 3};"]
    for name, value in (("cast", "b_t'(q)"), ("pattern", "b_t'{1, 2, 3}")):
        d = Design(f"place_{name}", f"{value} in every kind of code")
        d.before = ["package pkg;", *(f"  {c}" for c in common),
                    f"  function automatic int size(); int r[$] = {value}; return r.size(); "
                    "endfunction", "endpackage", "interface bus;", *(f"  {c}" for c in common),
                    "  int r[$];", f"  initial r = {value};", "endinterface",
                    "module child(input int r[$]);", "endmodule"]
        d.declare(*common, f"int first[$] = {value};", "int combined[$], edged[$], made[$];",
                  "bit clock;", "bus b();", f"always_comb combined = {value};",
                  f"always @(posedge clock) edged <= {value};",
                  f"for (genvar g = 0; g < 1; g++) begin : gen initial made = {value}; end",
                  f"class C; int p[$] = {value}; static int s[$] = {value};",
                  f"  function int size(); int r[$] = {value}; return r.size(); endfunction",
                  "endclass", "C o;", "int forked[$];")
        d.add("o = new;", "#1 clock = 1;", "#1;")
        d.show("declaration", "first", [1, 2])
        d.show("always_comb", "combined", [1, 2])
        d.show("always", "edged", [1, 2])
        d.show("generate", "made", [1, 2])
        d.show("interface", "b.r", [1, 2])
        d.show("property", "o.p", [1, 2])
        d.show("static property", "C::s", [1, 2])
        d.show("method", "o.size()", 2)
        d.show("package", "pkg::size()", 2)
        d.add(f"fork begin automatic int r[$] = {value}; #1 forked = r; end join")
        d.show("fork", "forked", [1, 2])
        d.before = d.before[:-2]
        yield d


# --- A bounded queue inside the type ------------------------------------------------

ROWS = [[1, 2, 3], [4, 5, 6, 7], [8]]
# name, the type's declaration, the operand, its value, the bounds by level,
# the target.
NESTED = [
    ("queue", "typedef b_t n_t[$];", "int s[$][$] = '{'{1, 2, 3}, '{4, 5, 6, 7}, '{8}};",
     (None, 1), "int r[$][$];"),
    ("bounded_queue", "typedef b_t n_t[$:1];",
     "int s[$][$] = '{'{1, 2, 3}, '{4, 5, 6, 7}, '{8}};", (1, 1), "int r[$][$];"),
    ("outer", "typedef int u_t[$]; typedef u_t n_t[$:1];",
     "int s[$][$] = '{'{1, 2, 3}, '{4, 5, 6, 7}, '{8}};", (1, None), "int r[$][$];"),
    ("dynamic", "typedef b_t n_t[];", "int s[$][$] = '{'{1, 2, 3}, '{4, 5, 6, 7}, '{8}};",
     (None, 1), "int r[][$];"),
    ("fixed", "typedef b_t n_t[3];", "int s[3][$] = '{'{1, 2, 3}, '{4, 5, 6, 7}, '{8}};",
     (None, 1), "int r[3][$];"),
    ("fixed_down", "typedef b_t n_t[2:0];", "int s[3][$] = '{'{1, 2, 3}, '{4, 5, 6, 7}, '{8}};",
     (None, 1), "int r[0:2][$];"),
]


def nested():
    for name, kind, source, bounds, target in NESTED:
        d = Design(f"nested_{name}", f"a bounded queue inside another array ({name})")
        d.declare("typedef int b_t[$:1];", kind, source, target, "int all[$][$], q[$] = '{9, 9, 9};")
        listed = pattern(ROWS)
        expected = held(ROWS, *bounds)
        for label, value in (("cast", "n_t'(s)"), ("pattern", f"n_t{listed}")):
            d.add(f"r = {value};")
            d.show(f"{label} blocking", "r", expected)
            d.add("foreach (r[i]) r[i] = '{0};", f"r <= {value};", "#1;")
            d.show(f"{label} nonblocking", "r", expected)
            d.add(f"r = #1 {value};")
            d.show(f"{label} delayed", "r", expected)
            d.add(f"all = {{{value}, q}};")
            d.show(f"{label} item", "all", [*expected, [9, 9, 9]])
            d.show(f"{label} printed", value, expected)
        yield d
    d = Design("nested_deep", "bounds at three levels")
    d.declare("typedef int b_t[$:1];", "typedef b_t n_t[$:2];", "typedef n_t t_t[$:1];",
              "int s[$][$][$], r[$][$][$];")
    cube = [[[1, 2, 3], [4], [5, 6], [7]], [[8, 9, 10]], [[11]]]
    d.add(f"s = {pattern(cube)};", "r = t_t'(s);")
    d.show("cast", "r", held(cube, 1, 2, 1))
    d.show("source", "s", cube)
    yield d


# --- Initial values -----------------------------------------------------------------

def initials():
    d = Design("initial", "initial values of fixed-size arrays of queues")
    d.declare("typedef int b_t[$:1];", "typedef b_t f_t[2];", "typedef int u_t[2][$];",
              "int s[2][$] = '{'{1, 2, 3}, '{4, 5, 6}}, q[$] = '{7, 8, 9};",
              "int later[2][$];")
    first, second, third = [1, 2, 3], [4, 5, 6], [7, 8, 9]
    cut = [held(first, 1), held(second, 1)]
    # name, the type before and after the name, the value, its elements.
    cases = [("cast", "[2][$]", "f_t'(s)", cut),
             ("pattern", "[2][$]", "f_t'{q, s[0]}", [held(third, 1), held(first, 1)]),
             ("element", "[2][$]", "'{b_t'(q), q}", [held(third, 1), third]),
             ("rows_cast", "[2][2][$]", "'{f_t'(s), s}", [cut, [first, second]]),
             ("rows_pattern", "[2][2][$]", "'{f_t'{q, q}, s}",
              [[held(third, 1)] * 2, [first, second]]),
             ("unbounded", "[2][$]", "u_t'(s)", [first, second])]
    for name, dims, value, _ in cases:
        d.declare(f"int m_{name}{dims} = {value};")
        d.declare(f"class C_{name}; int p{dims} = {value}; static int z{dims} = {value}; endclass",
                  f"C_{name} o_{name} = new;")
    d.declare("function automatic int total(int a[2][$]); return a[0].size() + a[1].size(); "
              "endfunction")
    for name, _, _, expected in cases:
        d.show(f"{name} module", f"m_{name}", expected)
        for k, row in enumerate(expected):
            # Row by row: %p of a whole property of this type is unsupported.
            parts = ([(f"[{k}][{j}]", v) for j, v in enumerate(row)] if name.startswith("rows")
                     else [(f"[{k}]", row)])
            for index, value in parts:
                d.show(f"{name} property{index}", f"o_{name}.p{index}", value)
                d.show(f"{name} static property{index}", f"C_{name}::z{index}", value)
    for name, dims, value, expected in cases:
        d.add("begin", f"  static int x{dims} = {value};", f"  automatic int y{dims} = {value};")
        d.show(f"{name} static", "x", expected)
        d.show(f"{name} automatic", "y", expected)
        d.add("end")
    d.show("argument cast", "total(f_t'(s))", 4)
    d.show("argument pattern", "total(f_t'{q, q})", 4)
    d.show("argument element", "total('{b_t'(q), q})", 5)
    d.add("fork begin automatic int y[2][$] = f_t'(s); #1 later = y; end join")
    d.show("fork", "later", cut)
    yield d


# --- Unpacked structures --------------------------------------------------------------

def records():
    d = Design("record", "bounded queues of unpacked structures")
    d.declare("typedef struct { int n; string s; } s_t;", "typedef s_t b_t[$:1];",
              "s_t q[$], r[$], dr[], f[2];", "b_t b;")
    for k, text in enumerate("abc"):
        d.add(f"q.push_back('{{{k + 1}, \"{text}\"}});")
    texts = ['\'{n:1, s:"a"}', '\'{n:2, s:"b"}', '\'{n:3, s:"c"}']
    for label, code, name, expected in (
            ("variable", "b = q;", "b", texts[:2]), ("queue", "r = b_t'(q);", "r", texts[:2]),
            ("dynamic", "dr = b_t'(q);", "dr", texts[:2]),
            ("fixed target", "f = b_t'(q);", "f", texts[:2]),
            ("item", "r = {b_t'(q), q[2]};", "r", texts),
            ("concatenation", "r = b_t'({q[2], q});", "r", [texts[2], texts[0]]),
            ("twice", "r = {b_t'(q), b_t'(q)};", "r", texts[:2] * 2),
            ("source", "", "q", texts)):
        if code:
            d.add(code)
        d.show(label, name, expected)
    yield d


# --- What has no type of its own ---------------------------------------------------------

def untyped():
    d = Design("untyped", "patterns and conversions without a type of their own")
    d.declare("typedef int b_t[$:1];", "typedef int w_t[$:2];", "typedef int u_t[$];",
              "int q[$] = '{1, 2, 3}, r[$];", "w_t w;", "b_t b;",
              "function automatic void set(ref w_t a); a = '{4, 5, 6}; endfunction",
              "function automatic void wide(ref w_t a); a = '{4, 5, 6, 7}; endfunction",
              "function automatic void copy(ref w_t a); a = q; endfunction",
              "function automatic int size(b_t a); return a.size(); endfunction",
              "function automatic b_t back(); return q; endfunction")
    for label, code, name, expected in (
            ("pattern", "w = '{1, 2, 3, 4};", "w", [1, 2, 3]), ("copy", "w = q;", "w", [1, 2, 3]),
            ("pattern by reference", "set(w);", "w", [4, 5, 6]),
            ("copy by reference", "copy(w);", "w", [1, 2, 3]),
            ("pattern for an unbounded actual", "wide(r);", "r", [4, 5, 6, 7]),
            ("copy for an unbounded actual", "q = '{1, 2, 3, 4}; copy(r);", "r", [1, 2, 3, 4]),
            ("unbounded cast", "q = '{1, 2, 3}; r = u_t'(q);", "r", [1, 2, 3]),
            ("unbounded pattern", "r = u_t'{1, 2, 3};", "r", [1, 2, 3]),
            ("returned", "r = back();", "r", [1, 2]),
            ("smaller bound", "b = w_t'(q);", "b", [1, 2]),
            ("larger bound", "w = b_t'(q);", "w", [1, 2]),
            ("the operand", "r = b_t'(q);", "q", [1, 2, 3])):
        d.add(code)
        d.show(label, name, expected)
    d.show("argument", "size(q)", 2)
    yield d


# --- Casts of casts and constant expressions ---------------------------------------------

BOUNDS = {"u_t": None, "b_t": 1, "w_t": 2}
BOUNDED_TYPES = ["typedef int u_t[$];", "typedef int b_t[$:1];", "typedef int w_t[$:2];",
                 "typedef int a_t[];"]
VALUES = [1, 2, 3, 4]


def twice():
    d = Design("twice", "a cast of a cast to queues with other bounds")
    d.declare(*BOUNDED_TYPES, "typedef u_t uf_t[2];", "typedef b_t f_t[2];",
              "typedef u_t uq_t[$];", "typedef b_t q_t[$:1];", "u_t q = '{1, 2, 3, 4}, r;",
              "a_t dyn;", "uf_t s = '{'{1, 2, 3}, '{4, 5, 6}}, t;",
              "uq_t m = '{'{1, 2, 3}, '{4}, '{5}}, n;",
              "function automatic int grow(u_t u); u.push_back(8); return u.size(); endfunction")
    for outer, outer_bound in BOUNDS.items():
        for inner, inner_bound in BOUNDS.items():
            kept = held(held(VALUES, inner_bound), outer_bound)
            d.add(f"r = {outer}'({inner}'(q));")
            d.show(f"{outer} of {inner}", "r", kept)
            d.show(f"{outer} of {inner} printed", f"{outer}'({inner}'(q))", kept)
    two = held(VALUES, 1)
    d.add("r = u_t'(b_t'(u_t'(q)));")
    d.show("three casts", "r", two)
    d.add("dyn = a_t'(b_t'(q));")
    d.show("dynamic array", "dyn", two)
    d.add("r = {u_t'(b_t'(q)), 9};")
    d.show("item", "r", [*two, 9])
    d.show("argument", "grow(u_t'(b_t'(q)))", len(two) + 1)
    d.add("t = uf_t'(f_t'(s));")
    d.show("fixed array", "t[0]", [1, 2])
    d.show("its last element", "t[1]", [4, 5])
    d.add("n = uq_t'(q_t'(m));")
    d.show("queue of queues", "n", [[1, 2], [4]])
    yield d


def constants():
    d = Design("constant", "bounded queues in constant expressions")
    d.declare(*BOUNDED_TYPES, "typedef u_t uq_t[$];", "typedef b_t q_t[$:1];",
              "localparam u_t P = '{1, 2, 3, 4};", "localparam b_t B = '{1, 2};",
              "localparam uq_t M = '{'{1, 2, 3}, '{4}, '{5}};")
    two = held(VALUES, 1)
    for name, kind, value, expected in (
            ("plain", "b_t", "P", two), ("cast", "u_t", "b_t'(P)", two),
            ("larger", "u_t", "w_t'(P)", held(VALUES, 2)), ("twice", "u_t", "u_t'(b_t'(P))", two),
            ("inner", "w_t", "w_t'(b_t'(P))", two), ("dynamic", "a_t", "b_t'(P)", two),
            ("item", "u_t", "{b_t'(P), 9}", [*two, 9]), ("chosen", "u_t", "1 ? b_t'(P) : P", two),
            ("other", "b_t", "0 ? B : P", two), ("nested", "uq_t", "q_t'(M)", [[1, 2], [4]]),
            ("element", "q_t", "{P, P, P}", [two, two])):
        d.declare(f"localparam {kind} C_{name} = {value};")
        d.show(f"parameter {name}", f"C_{name}", expected)
    d.declare("localparam int S = $size(b_t'(P));")
    d.show("size", "S", 2)
    # Each function runs as a constant function and during the simulation.
    for name, formal, body, actual, expected in (
            ("grow", "u_t u", "u.push_back(8); return u.size();", "B", 3),
            ("cut", "b_t u", "return u.size();", "P", 2),
            ("stored", "u_t v", "b_t b; u_t u; b = v; u = b; u.push_back(8); return u.size();", "P",
             3),
            ("made", "u_t v", "u_t u = b_t'(v); u.push_back(8); u.push_back(9); return u.size();",
             "P", 4),
            ("full", "u_t v", "b_t b = u_t'(v); b = {b, v}; return b.size();", "P", 2)):
        d.declare(f"function automatic int {name}({formal}); {body} endfunction",
                  f"localparam int F_{name} = {name}({actual});")
        d.show(f"function {name}", f"F_{name}", expected)
        d.show(f"function {name} at run time", f"{name}({actual})", expected)
    d.declare("function automatic b_t back(u_t v); return v; endfunction",
              "localparam u_t F_back = back(P);")
    d.show("returned", "F_back", two)
    yield d


def files():
    out = {}
    for part in (elements, sources, uses, places, nested, initials, records, untyped, twice,
                 constants):
        for d in part():
            test = PREFIX + d.name
            assert f"{test}.sv" not in out, test
            fourstate = "yes" if d.name == "element_logic" else "no"
            out[f"{test}.sv"] = "\n".join([
                "/*", f":name: {test}", f":description: {d.title}", ":tags: arrays",
                ":type: simulation", ":lrm: 1800-2023 6.24.1 7.10.5 10.9 10.10", ":oracle: spec",
                ":spec_check: ai", f":fourstate: {fourstate}", ":nondeterministic: no",
                f":generator: gen_bounded_cast_matrix.py@{VERSION}", ":top_module: top",
                f":expected_stdout: @{test}.expected", "*/",
                "// Generated by tools/gen_bounded_cast_matrix.py; change the generator, not this "
                "file.", *d.body()]) + "\n"
            out[f"{test}.expected"] = "\n".join(d.expected) + "\n"
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    wanted = files()
    present = {p.name for p in SUITE.glob(PREFIX + "*")}
    if args.check:
        wrong = sorted(n for n, text in wanted.items()
                       if not (SUITE / n).exists() or (SUITE / n).read_text() != text)
        wrong += sorted(present - set(wanted))
        for name in wrong:
            print(f"{name}: differs from what the generator writes", file=sys.stderr)
        return 1 if wrong else 0
    for name in present - set(wanted):
        (SUITE / name).unlink()
    for name, text in wanted.items():
        (SUITE / name).write_text(text)
    print(f"{len(wanted)} files")
    return 0


if __name__ == "__main__":
    sys.exit(main())
