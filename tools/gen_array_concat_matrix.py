#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of the unpacked array concatenation (10.10) and of
the copy of a queue or dynamic array into a fixed-size array (7.6;
VALUE_SEMANTICS.md 3.13; SCHEDULER_SPEC.md 16.2; TEST_SUITE.md, "P17 M2
matrix").

  tools/gen_array_concat_matrix.py           # writes the files
  tools/gen_array_concat_matrix.py --check   # exit 1 if a file differs

The rules, which a small model computes here:
- an item gives one element, or the elements of its array from the left; an
  associative array gives them in the order of its keys;
- the items are evaluated once each, from the left, and all of them before
  anything is written;
- element k of the source goes to element k of the target, from the left;
- an element of a slice outside its array has the default value;
- when the number of elements differs from that of a fixed-size target, one
  error is reported and the whole assignment is skipped; a variable that is
  being made gets the default values.

The parts, each covering pairs of axes:
- item: the kind of item x its position x the target;
- element: the element type x the kind of item x the target;
- convert: items whose elements have another type than the target's;
- target: what is assigned x a number of elements known at compile time or
  only at run time;
- form: the kind of assignment x the same;
- place: the code or declaration that holds the assignment;
- size: sources that are empty, too short, right and too long x the form;
- order: items that write to an earlier one, and the target as an item;
- range: slices that lie outside their array, wholly or in part;
- record: arrays and queues of unpacked structures x the kind of item;
- illegal: the neighbours that 10.10 to 10.10.3 and 7.6 do not allow.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SUITE = ROOT / "tests" / "suite" / "arrays"
PREFIX = "array_concat_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

MESSAGE = "the source array has not as many elements as its fixed-size target"


def pattern(values):
    """What %p prints for an array of int."""
    return "'{" + ", ".join(map(str, values)) + "}"


class Design:
    """One test: its declarations and statements, what it prints, and the
    errors that it reports."""

    def __init__(self, name, title, clauses):
        self.name, self.title, self.clauses = name, title, clauses
        self.before, self.decls, self.code = [], [], []
        self.expected, self.errors = [], []
        self.sized = set()

    def declare(self, *lines):
        self.decls += [line for line in lines if line not in self.decls]

    def add(self, *lines):
        self.code += lines

    def show(self, label, name, values):
        self.add(f'$display("{label}: %p", {name});')
        self.expected.append(f"{label}: {pattern(values)}")

    def each(self, label, name, show, texts):
        """Elements that %p would print in another way, from the left."""
        self.add(f'$write("{label}:");', f"foreach ({name}[i]) $write({show});", '$display("");')
        self.expected.append(f"{label}:" + "".join(f" {t}" for t in texts))

    def error(self, mark, scope="top", time=0):
        """The statement with «mark» reports a size that differs."""
        self.errors.append((mark, scope, time))

    def body(self):
        return [*self.before, "module top;", *(f"  {d}" for d in self.decls), "  initial begin",
                *(f"    {c}" for c in self.code), "  end", "endmodule"]


# --- The items ------------------------------------------------------------------

# name, declarations, the item, its elements, whether it stands alone as the
# source of an array (7.6).
ITEMS = [
    ("literal", [], "5", [5], False),
    ("variable", ["byte x = -3;"], "x", [-3], False),
    ("expression", ["int x1 = 3;"], "x1 * 2 + 1", [7], False),
    ("call", ["function automatic int twice(int v); return 2 * v; endfunction"], "twice(21)", [42],
     False),
    ("element", ["int a3[3] = '{1, 2, 3};"], "a3[1]", [2], False),
    ("fixed_up", ["int a3[3] = '{1, 2, 3};"], "a3", [1, 2, 3], True),
    ("fixed_down", ["int b3[2:0] = '{4, 5, 6};"], "b3", [4, 5, 6], True),
    ("fixed_negative", ["int n3[-1:1] = '{7, 8, 9};"], "n3", [7, 8, 9], True),
    ("fixed_one", ["int o1[5:5] = '{17};"], "o1", [17], True),
    ("row", ["int m[2][3:2] = '{'{1, 2}, '{3, 4}};"], "m[1]", [3, 4], True),
    ("row_run", ["int m[2][3:2] = '{'{1, 2}, '{3, 4}};", "int i1 = 1;"], "m[i1]", [3, 4], True),
    ("member", ["struct { int n; int x[2]; } s = '{9, '{1, 2}};"], "s.x", [1, 2], True),
    ("member_run", ["struct { int n; int x[2]; } sa[2] = '{'{9, '{1, 2}}, '{8, '{3, 4}}};",
                    "int i1 = 1;"], "sa[i1].x", [3, 4], True),
    ("parameter", ["localparam int P[2] = '{31, 32};"], "P", [31, 32], True),
    ("constant", ["const int K[2] = '{33, 34};"], "K", [33, 34], True),
    ("slice_up", ["int a3[3] = '{1, 2, 3};"], "a3[1:2]", [2, 3], True),
    ("slice_down", ["int b3[2:0] = '{4, 5, 6};"], "b3[1:0]", [5, 6], True),
    ("slice_from", ["int a3[3] = '{1, 2, 3};", "int i1 = 1;"], "a3[i1 +: 2]", [2, 3], True),
    ("slice_to", ["int a3[3] = '{1, 2, 3};", "int i1 = 1;"], "a3[i1 -: 2]", [1, 2], True),
    ("slice_from_down", ["int b3[2:0] = '{4, 5, 6};", "int i1 = 1;"], "b3[i1 +: 2]", [4, 5], True),
    ("slice_to_down", ["int b3[2:0] = '{4, 5, 6};", "int i1 = 1;"], "b3[i1 -: 2]", [5, 6], True),
    ("function_fixed", ["typedef int two_t[2];",
                        "function automatic two_t pair(int v); return '{v, v + 1}; endfunction"],
     "pair(50)", [50, 51], True),
    ("pattern_fixed", ["typedef int two_t[2];"], "two_t'{61, 62}", [61, 62], True),
    ("conditional_fixed", ["int a3[3] = '{1, 2, 3};", "int b3[2:0] = '{4, 5, 6};", "bit no;"],
     "(no ? a3 : b3)", [4, 5, 6], True),
    ("map_fixed", ["int a3[3] = '{1, 2, 3};"], "a3.map with (item * 10)", [10, 20, 30], True),
    ("queue", ["int q[$] = '{7, 8};"], "q", [7, 8], True),
    ("dynamic", ["int d[] = '{10, 11, 12};"], "d", [10, 11, 12], True),
    ("queue_empty", ["int e[$];"], "e", [], True),
    ("dynamic_empty", ["int de[];"], "de", [], True),
    ("bounded", ["int bq[$:4] = '{13, 14};"], "bq", [13, 14], True),
    ("queue_member", ["struct { int n; int y[$]; } sq = '{9, '{15, 16}};"], "sq.y", [15, 16], True),
    ("queue_property", ["class box_c; int y[$] = '{17, 18}; endclass", "box_c box = new;"],
     "box.y", [17, 18], True),
    ("queue_of_queue", ["typedef int list_t[$];", "list_t qq[$] = '{'{1}, '{19, 20}};"], "qq[1]",
     [19, 20], True),
    ("queue_of_fixed", ["typedef int list_t[$];", "list_t fq[2] = '{'{1}, '{21, 22}};",
                        "int i1 = 1;"], "fq[i1]", [21, 22], True),
    ("queue_slice", ["int r3[$] = '{7, 8, 9};"], "r3[1:$]", [8, 9], True),
    ("dynamic_slice", ["int d[] = '{10, 11, 12};"], "d[0:1]", [10, 11], True),
    ("dynamic_from", ["int d[] = '{10, 11, 12};", "int i1 = 1;"], "d[i1 +: 2]", [11, 12], True),
    ("dynamic_to", ["int d[] = '{10, 11, 12};", "int i1 = 1;"], "d[i1 -: 2]", [10, 11], True),
    ("function_queue", ["typedef int list_t[$];",
                        "function automatic list_t upto(int n);",
                        "  for (int k = 0; k < n; k++) upto.push_back(k);", "endfunction"],
     "upto(3)", [0, 1, 2], True),
    ("pattern_queue", ["typedef int list_t[$];"], "list_t'{63, 64}", [63, 64], True),
    ("conditional_queue", ["int q[$] = '{7, 8};", "int r3[$] = '{7, 8, 9};", "bit no;"],
     "(no ? q : r3)", [7, 8, 9], True),
    ("find", ["int d[] = '{10, 11, 12};"], "d.find with (item != 11)", [10, 12], True),
    ("map_queue", ["int q[$] = '{7, 8};"], "q.map with (-item)", [-7, -8], True),
    ("associative_int", ["int ai[int];"], "ai", [10, 20, 50], False),
    ("associative_string", ["int as[string];"], "as", [1, 3, 2], False),
    ("associative_empty", ["int ae[byte];"], "ae", [], False),
]


# Not in the order of the keys.
ITEM_SETUP = {"associative_int": ["ai[5] = 50;", "ai[-1] = 10;", "ai[0] = 20;"],
              "associative_string": ['as["b"] = 2;', 'as["a"] = 1;', 'as["ab"] = 3;']}


def fixed_target(d, kind, count):
    """A fixed-size target of the given size, declared on its first use."""
    dim = {"up": f"[{count}]", "down": f"[{count - 1}:0]", "offset": f"[-2:{count - 3}]"}[kind]
    d.declare(f"int {kind}{count}{dim};")
    return f"{kind}{count}"


def item_files():
    for name, decls, text, values, alone in ITEMS:
        d = Design(f"item_{name}", f"an item of the kind {name.replace('_', ' ')}", "10.10 7.6")
        d.declare(*decls, "int qt[$], dt[], bt[$:9];")
        d.add(*ITEM_SETUP.get(name, []))
        sources = [("only", f"{{{text}}}", values), ("first", f"{{{text}, 90}}", [*values, 90]),
                   ("last", f"{{90, {text}}}", [90, *values]),
                   ("middle", f"{{90, {text}, 91}}", [90, *values, 91]),
                   ("twice", f"{{{text}, {text}}}", values * 2)]
        if alone:
            sources.append(("alone", text, values))
        for position, source, given in sources:
            # An associative array alone is an item, not the whole array.
            targets = [fixed_target(d, kind, len(given)) for kind in ("up", "down", "offset")
                       if given]
            for target in (*targets, "qt", "dt", "bt"):
                d.add(f"{target} = {source};")
                d.show(f"{position} {target}", target, given)
        yield d


# --- Element types ----------------------------------------------------------------

# name, type, declarations, four values as written, the text that prints one
# and what it prints for each, a fifth value's print: the default.
ELEMENTS = [
    ("bit", "bit", [], ["0", "1", "1", "0"], '" %b", {}', ["0", "1", "1", "0"], "0"),
    ("logic", "logic [3:0]", [], ["4'b01x0", "4'b0011", "4'bz011", "4'b1111"], '" %b", {}',
     ["01x0", "0011", "z011", "1111"], "xxxx"),
    ("wide", "logic signed [95:0]", [],
     ["-96'sd5", "96'sh1_0000_0000_0000_0000", "96'sd7", "-96'sd1"], '" %0d", {}',
     ["-5", "18446744073709551616", "7", "-1"], "x"),
    ("byte", "byte", [], ["-5", "100", "-128", "127"], '" %0d", {}', ["-5", "100", "-128", "127"],
     "0"),
    ("real", "real", [], ["1.5", "-2.25", "8.5", "0.125"], '" %0.3f", {}',
     ["1.500", "-2.250", "8.500", "0.125"], "0.000"),
    ("shortreal", "shortreal", [], ["0.5", "-4.0", "3.25", "1.0"], '" %0.2f", {}',
     ["0.50", "-4.00", "3.25", "1.00"], "0.00"),
    ("string", "string", [], ['"pq"', '"a"', '""', '"xyz"'], '" <%s>", {}',
     ["<pq>", "<a>", "<>", "<xyz>"], "<>"),
    ("enum", "state_t", ["typedef enum logic [1:0] {IDLE, RUN, STOP} state_t;"],
     ["RUN", "IDLE", "STOP", "RUN"], '" %s", {}.name()', ["RUN", "IDLE", "STOP", "RUN"], None),
    ("packed_struct", "word_t", ["typedef struct packed { logic [3:0] n; logic f; } word_t;"],
     ["word_t'{4'h9, 1'bx}", "word_t'{4'h1, 1'b1}", "word_t'{4'h0, 1'b0}", "word_t'{4'hf, 1'b0}"],
     '" %b", {}', ["1001x", "00011", "00000", "11110"], "xxxxx"),
    ("class", "node_c", ["class node_c;", "  int id;",
                         "  function new(int i); id = i; endfunction", "endclass",
                         "node_c n1 = new(10), n2 = new(20), n3 = new(30);",
                         "function automatic int id_of(node_c c);",
                         "  return c == null ? -1 : c.id;", "endfunction"],
     ["n1", "n2", "n3", "n1"], '" %0d", id_of({})', ["10", "20", "30", "10"], "-1"),
    ("event", "event", ["event e1, e2, e3;", "function automatic int which(event e);",
                        "  return e == e1 ? 1 : e == e2 ? 2 : e == e3 ? 3 : 0;", "endfunction"],
     ["e1", "e2", "e3", "e1"], '" %0d", which({})', ["1", "2", "3", "1"], None),
    ("queue", "list_t", ["typedef int list_t[$];", "list_t l1 = '{1}, l2 = '{1, 2}, l3;"],
     ["l1", "l2", "l3", "l2"], '" %p", {}', ["'{1}", "'{1, 2}", "'{}", "'{1, 2}"], "'{}"),
    ("row", "row_t", ["typedef int row_t[2];", "row_t w1 = '{1, 2}, w2 = '{3, 4}, w3, w4 = '{5, 6};"],
     ["w1", "w2", "w3", "w4"], '" %0d/%0d", {0}[0], {0}[1]', ["1/2", "3/4", "0/0", "5/6"], None),
]


def element_files():
    for name, kind, decls, values, show, shown, default in ELEMENTS:
        d = Design(f"element_{name}", f"elements of type {name.replace('_', ' ')}", "10.10 7.6")
        # Queues of events and of fixed-size arrays are not supported yet.
        queues = name not in ("event", "row")
        d.declare(*decls, f"{kind} one, two[2], down[1:0], three[3], five[5], six[6];", "int i1 = 1;")
        d.add(f"one = {values[0]};", f"two[0] = {values[1]};", f"two[1] = {values[2]};",
              f"down[1] = {values[2]};", f"down[0] = {values[3]};")

        def each(label, target, order, d=d, show=show, shown=shown, default=default):
            d.each(label, target, show.format(f"{target}[i]"),
                   [default if p is None else shown[p] for p in order])

        d.add("three = {one, two};")
        each("single and array", "three", [0, 1, 2])
        d.add("five = {two, one, down};")
        each("array first", "five", [1, 2, 0, 2, 3])
        d.add("five = {five[3:4], five[0:2]};")
        each("rotated", "five", [2, 3, 1, 2, 0])
        if name in ("class", "event"):
            # null is an item for handles and events (10.10).
            d.add("three = {null, two};")
            d.each("null first", "three", show.format("three[i]"),
                   ["-1" if name == "class" else "0", shown[1], shown[2]])
            d.add("three = {two[0], null, one};")
            d.each("null between", "three", show.format("three[i]"),
                   [shown[1], "-1" if name == "class" else "0", shown[0]])
            d.add("three = {one, two};")
        if default is not None:
            d.add("two = {three[i1 + 1 +: 2]};")
            each("partly outside", "two", [2, None])
            d.add(f"two[0] = {values[1]};", f"two[1] = {values[2]};")
        if queues:
            d.declare(f"{kind} q[$], e[$], dyn[], qt[$], dt[];")
            d.add("q = {one, two};")
            each("into a queue", "q", [0, 1, 2])
            d.add("dyn = {q, q[1:$], e};")
            each("into a dynamic array", "dyn", [0, 1, 2, 1, 2])
            d.add("five = dyn;")
            each("from a dynamic array", "five", [0, 1, 2, 1, 2])
            d.add("three = q;")
            each("from a queue", "three", [0, 1, 2])
            d.add("six = {down, q, one};")
            each("mixed", "six", [2, 3, 0, 1, 2, 0])
            d.add("five = {dyn[i1 +: 2], q};")
            each("slice and queue", "five", [1, 2, 0, 1, 2])
            d.add("qt = {dyn[0:1], q, down[1:0]};", "dt = qt;")
            each("all into a queue", "dt", [0, 1, 0, 1, 2, 2, 3])
            d.add("qt = two;")
            each("queue from an array", "qt", [1, 2])
            d.add("qt = {qt, qt};")
            each("queue from itself", "qt", [1, 2, 1, 2])
        yield d


CONVERSIONS = [
    # The items' type, its values, the target's type, how it prints, what.
    ("byte_to_int", "byte", ["-1", "2"], "int", "%0d", ["-1", "2"]),
    ("int_to_byte", "int", ["258", "-1"], "byte", "%0d", ["2", "-1"]),
    ("unsigned_to_int", "byte unsigned", ["255", "1"], "int", "%0d", ["255", "1"]),
    ("signed_to_wide", "int", ["-2", "3"], "logic signed [69:0]", "%0d", ["-2", "3"]),
    ("four_to_two", "logic [3:0]", ["4'b1x0z", "4'b0011"], "bit [3:0]", "%b", ["1000", "0011"]),
    ("two_to_four", "bit [3:0]", ["4'b1010", "4'b0011"], "logic [5:0]", "%b", ["001010", "000011"]),
    ("real_to_int", "real", ["1.5", "-2.4"], "int", "%0d", ["2", "-2"]),
    ("int_to_real", "int", ["3", "-4"], "real", "%0.1f", ["3.0", "-4.0"]),
    ("shortreal_to_real", "shortreal", ["0.5", "-8.25"], "real", "%0.2f", ["0.50", "-8.25"]),
]


def convert_files():
    for name, source, values, target, show, shown in CONVERSIONS:
        d = Design(f"convert_{name}", f"each element is converted: {name.replace('_', ' ')}",
                   "10.10 7.6 10.7")
        d.declare(f"{source} a[2] = '{{{', '.join(values)}}};",
                  f"{source} q[$] = '{{{', '.join(values)}}};", f"{source} x = {values[0]};",
                  f"{target} three[3], four[4], qt[$];")
        for label, to, text, order in (
                ("array", "three", "{a, x}", [0, 1, 0]), ("slice", "three", "{x, a[0:1]}", [0, 0, 1]),
                ("queue", "three", "{q, x}", [0, 1, 0]), ("both", "four", "{q, a}", [0, 1, 0, 1]),
                ("to queue", "qt", "{a, q, x}", [0, 1, 0, 1, 0])):
            d.add(f"{to} = {text};")
            d.each(label, to, f'" {show}", {to}[i]', [shown[p] for p in order])
        yield d


# --- Targets, forms and places ------------------------------------------------------

SOURCES = [
    # label, declarations, source, elements: three of them.
    ("known", ["int a[2] = '{1, 2};", "int x = 3;"], "{a, x}", [1, 2, 3]),
    ("run", ["int q[$] = '{4, 5};", "int x = 3;"], "{x, q}", [3, 4, 5]),
    ("alone", ["int d[] = '{6, 7, 8};"], "d", [6, 7, 8]),
]

TARGETS = [
    # name, what is declared before the module and in it, the target, what is
    # shown, and what that prints with @ for the elements.
    ("row", [], ["int t[2][3];"], "t[1]", "t", "'{'{0, 0, 0}, '{@}}"),
    ("row_run", [], ["int t[2][2:0];", "int at = 1;"], "t[at]", "t", "'{'{0, 0, 0}, '{@}}"),
    ("slice", [], ["int t[5];"], "t[1:3]", "t", "'{0, @, 0}"),
    ("slice_down", [], ["int t[4:0];"], "t[3:1]", "t", "'{0, @, 0}"),
    ("member", [], ["struct { int x[3]; int n; } s;"], "s.x", "s.x", "'{@}"),
    ("member_run", [], ["struct { int x[3]; int n; } sa[2];", "int at = 1;"], "sa[at].x",
     "sa[1].x", "'{@}"),
    ("hierarchical", ["module leaf;", "  int x[3];", "endmodule", ""], ["leaf u();"], "u.x", "u.x",
     "'{@}"),
    ("queue", [], ["int t[$];"], "t", "t", "'{@}"),
    ("dynamic", [], ["int t[];"], "t", "t", "'{@}"),
    ("queue_member", [], ["struct { int y[$]; int n; } s;"], "s.y", "s.y", "'{@}"),
    ("queue_property", [], ["class box_c; int y[$]; endclass", "box_c box = new;"], "box.y",
     "box.y", "'{@}"),
    ("queue_element", [], ["typedef int list_t[$];", "list_t t[2];", "int at = 1;"], "t[at]",
     "t[1]", "'{@}"),
]


def join(values):
    return ", ".join(map(str, values))


def target_files():
    for name, before, decls, target, shown, form in TARGETS:
        d = Design(f"target_{name}", f"the target is a {name.replace('_', ' ')}", "10.10 7.6")
        d.before = before
        d.declare(*decls)
        for label, more, source, values in SOURCES:
            d.declare(*more)
            d.add(f"{target} = {source};", f'$display("{label}: %p", {shown});')
            d.expected.append(f"{label}: {form.replace('@', join(values))}")
        yield d


FORMS = [
    # name, the statement, what follows it, and whether a write to the
    # source after the statement is seen.
    ("blocking", "t = {};", [], False),
    ("nonblocking", "t <= {};", ["{}", "#1;"], False),
    ("nonblocking_delay", "t <= #2 {};", ["{}", "#3;"], False),
    ("nonblocking_event", "t <= @(go) {};", ["{}", "#1 ->go;", "#1;"], False),
    ("nonblocking_repeat", "t <= repeat (2) @(go) {};", ["{}", "#1 ->go;", "#1 ->go;", "#1;"],
     False),
    ("delay", "t = #2 {};", [], False),
    ("event", "fork #1 ->go; join_none t = @(go) {};", [], False),
]


def form_files():
    for name, statement, after, _ in FORMS:
        d = Design(f"form_{name}", f"the assignment is {name.replace('_', ' ')}",
                   "10.10 7.6 10.4.1 10.4.2 9.4.5")
        d.declare("event go;", "int t[3], tq[$];")
        for label, more, source, values in SOURCES:
            d.declare(*more)
            change = {"known": "a[0] = 99;", "run": "q[0] = 99;", "alone": "d[0] = 99;"}[label]
            back = {"known": "a[0] = 1;", "run": "q[0] = 4;", "alone": "d[0] = 6;"}[label]
            for target in ("t", "tq"):
                d.add(statement.replace("t =", f"{target} =", 1).replace("t <=", f"{target} <=", 1)
                      .format(source), *(line.format(change) for line in after))
                d.show(f"{label} {target}", target, values)
                d.add(back)
        yield d


def place_body(d, indent="", known=True):
    """Assignments of each kind, as they stand in any procedural code."""
    lines = ["f = {a, 3};", 'show("known", f);', "f = {q, a[0]};", 'show("run", f);', "f = d;",
             'show("alone", f);', "r = {f[1:2], q, 9};", '$display("queue: %p", r);']
    d.expected += ["known: '{1, 2, 3}", "run: '{4, 5, 1}", "alone: '{6, 7, 8}",
                   "queue: '{7, 8, 4, 5, 9}"]
    return [indent + line for line in lines]


SHARED = ["typedef int three_t[3];", "int a[2] = '{1, 2};", "int q[$] = '{4, 5};",
          "int d[] = '{6, 7, 8};", "function automatic void show(string n, int v[3]);",
          '  $display("%s: %p", n, v);', "endfunction"]


def place_files():
    local = ["int f[3];", "int r[$];"]

    def design(name, title):
        return Design(f"place_{name}", f"the assignments are in {title}", "10.10 7.6")

    for name, title, opening, closing, call in (
            ("function_automatic", "an automatic function", "function automatic void go();",
             "endfunction", "go();"),
            ("function_static", "a static function", "function void go();", "endfunction", "go();"),
            ("task_automatic", "an automatic task", "task automatic go();", "endtask", "go();"),
            ("task_static", "a static task", "task go();", "endtask", "go();")):
        d = design(name, title)
        d.declare(*SHARED, opening, *(f"  {line}" for line in (*local, *place_body(d))), closing)
        d.add(call)
        yield d
    d = design("method", "a class method")
    d.declare(*SHARED, "class box_c;", "  int r[$];", "  function void go();", "    int f[3];",
              *(f"    {line}" for line in place_body(d)), "  endfunction", "endclass",
              "box_c box = new;")
    d.add("box.go();")
    yield d
    d = design("fork", "a branch of a fork")
    d.declare(*SHARED)
    d.add("fork", "  begin", *(f"    automatic {line}" for line in local), "    #1;",
          *(f"    {line}" for line in place_body(d)), "  end", "join")
    yield d
    d = design("package", "a function of a package")
    d.before = ["package pack;", *(f"  {line}" for line in SHARED), "  function automatic void go();",
                *(f"    {line}" for line in (*local, *place_body(d))), "  endfunction", "endpackage",
                ""]
    d.add("pack::go();")
    yield d
    d = design("interface", "a function of an interface, called through a virtual one")
    d.before = ["interface bus;", *(f"  {line}" for line in SHARED),
                "  function automatic void go();",
                *(f"    {line}" for line in (*local, *place_body(d))), "  endfunction",
                "endinterface", ""]
    d.declare("bus b();", "virtual bus v = b;")
    d.add("v.go();")
    yield d
    d = design("generate", "a generate block")
    d.declare(*SHARED, "event go;", "if (1) begin : g", *(f"  {line}" for line in local),
              "  initial begin", "    @go;", *(f"    {line}" for line in place_body(d)), "  end",
              "end")
    d.add("#1 ->go;")
    yield d
    d = design("final", "a final procedure")
    d.declare(*SHARED, *local, "final begin", *(f"  {line}" for line in place_body(d)), "end")
    yield d

    # Declarations and expressions that take the array.
    d = design("initial_value", "declarations with initial values")
    d.declare(*SHARED, "int fs[3] = {a, 3};", "int fr[3] = {q, 5};", "int fd[2:0] = d;",
              "int fq[$] = {q, a};", "localparam int P[2] = '{1, 2};",
              "localparam int R[3] = {P, 3};")
    d.add('$display("static: %p %p %p %p %p", fs, fr, fd, fq, R);', "begin",
          "  automatic int as[3] = {a, 3};", "  automatic int ar[3] = {q, 5};",
          "  automatic int ad[2:0] = d;", "  automatic int aq[$] = {q, a};",
          '  $display("automatic: %p %p %p %p", as, ar, ad, aq);', "end")
    values = "'{1, 2, 3} '{4, 5, 5} '{6, 7, 8} '{4, 5, 1, 2}"
    d.expected += [f"static: {values} '{{1, 2, 3}}", f"automatic: {values}"]
    yield d
    d = design("argument", "arguments")
    d.declare(*SHARED, "function automatic int total(int v[$]);", "  return v.sum();",
              "endfunction", "task automatic late(int v[3]);", "  #1 show(\"task\", v);", "endtask")
    d.add('show("known", {a, 3});', 'show("run", {q, 5});', 'show("alone", d);', "late({9, q});",
          '$display("queue: %0d", total({a, q, d[0:1]}));')
    d.expected += ["known: '{1, 2, 3}", "run: '{4, 5, 5}", "alone: '{6, 7, 8}", "task: '{9, 4, 5}",
                   "queue: 25"]
    yield d
    d = design("return", "return statements")
    d.declare(*SHARED, "int t[3];", "function automatic three_t known(); return {a, 3}; endfunction",
              "function automatic three_t run(); return {q, 5}; endfunction",
              "function three_t alone(); return d; endfunction",
              "function automatic three_t named(); named = {q, 6}; endfunction")
    for name, values in (("known", [1, 2, 3]), ("run", [4, 5, 5]), ("alone", [6, 7, 8]),
                         ("named", [4, 5, 6])):
        d.add(f"t = {name}();")
        d.show(name, "t", values)
    yield d
    d = design("pattern", "parts of assignment patterns")
    d.declare(*SHARED, "int m[2][3];", "struct { int n; int x[3]; int y[$]; } s;")
    d.add("m = '{{a, 3}, {q, 5}};")
    d.add('$display("rows: %p %p", m[0], m[1]);', "m = '{d, '{7, 8, 9}};",
          '$display("rows alone: %p %p", m[0], m[1]);', "s = '{7, {q, 6}, {a, q}};",
          '$display("members: %0d %p %p", s.n, s.x, s.y);')
    d.expected += ["rows: '{1, 2, 3} '{4, 5, 5}", "rows alone: '{6, 7, 8} '{7, 8, 9}",
                   "members: 7 '{4, 5, 6} '{1, 2, 4, 5}"]
    yield d
    d = design("conditional", "the branches of a conditional operator")
    d.declare(*SHARED, "int t[3];", "bit c;", "logic u = 1'bx;")
    for value, label, values in (("1", "true", [1, 2, 3]), ("0", "false", [4, 5, 5])):
        d.add(f"c = {value};", "t = c ? {a, 3} : {q, 5};")
        d.show(label, "t", values)
    d.add("t = u ? {a, 5} : {1, a[1], 5};")
    d.show("unknown", "t", [1, 2, 5])
    yield d
    d = design("cast", "casts")
    d.declare(*SHARED, "int t[3], r[$];")
    d.add("t = three_t'({a, 3});")
    d.show("known", "t", [1, 2, 3])
    d.add("t = three_t'({q, 5});")
    d.show("run", "t", [4, 5, 5])
    d.add("r = {three_t'(d), a};")
    d.show("item", "r", [6, 7, 8, 1, 2])
    yield d
    d = design("port", "port connections")
    d.before = ["module leaf(input int x[3], input int y[2:0]);", "  always_comb",
                '    if ($time > 0) $display("port: %p %p", x, y);', "endmodule", ""]
    d.declare("int a[2] = '{1, 2};", "int q[$] = '{4, 5};", "leaf u(.x({a, 3}), .y({q, a[0]}));")
    d.add("#1 a[1] = 7;", "#1 q = '{8, 9};", "#1;")
    d.expected += ["port: '{1, 7, 3} '{4, 5, 1}", "port: '{1, 7, 3} '{8, 9, 1}"]
    yield d
    for name, title, text in (("continuous", "continuous assignments", "assign {} = {};"),
                              ("always_comb", "always_comb procedures", "always_comb {} = {};"),
                              ("net", "continuous assignments to nets", "assign {} = {};")):
        d = design(name, title)
        kind = "wire integer" if name == "net" else "int"
        source = kind.split()[-1]
        d.declare(f"{kind} known[3], run[3], alone[2:0];", f"{source} a[2] = '{{1, 2}};",
                  f"{source} q[$] = '{{4, 5}};", f"{source} d[] = '{{6, 7, 8}};", text.format("known", "{a, 3}"),
                  text.format("run", "{q, a[0]}"), text.format("alone", "d"))
        for change, one, two, three in (
                (None, [1, 2, 3], [4, 5, 1], [6, 7, 8]), ("a[0] = 9;", [9, 2, 3], [4, 5, 9], [6, 7, 8]),
                ("q = '{7, 6};", [9, 2, 3], [7, 6, 9], [6, 7, 8]),
                ("d[2] = 5;", [9, 2, 3], [7, 6, 9], [6, 7, 5])):
            d.add(*([change] if change else []), "#1;",
                  f'$display("{change or "start"} %p %p %p", known, run, alone);')
            d.expected.append(f"{change or 'start'} {pattern(one)} {pattern(two)} {pattern(three)}")
        yield d


# --- Sizes that differ -----------------------------------------------------------------

def listed(count):
    return "'{" + join(range(1, count + 1)) + "}"


SIZES = (("empty", 0), ("short", 2), ("right", 3), ("long", 4))


def size_files():
    """Each form with a source of each size; the target holds 71, 72 and 73
    before."""
    old = [71, 72, 73]

    def design(name, title):
        d = Design(f"size_{name}", f"sources of every size: {title}", "7.6 10.10")
        d.declare("int d[], q[$];", "int t[3];")
        return d

    simple = [(name, statement.replace("{}", "{0}"), after, delay)
              for (name, statement, after, _), delay in
              zip(FORMS, (0, 0, 0, 0, 0, 0, 0))]
    waits = {"nonblocking": 1, "nonblocking_delay": 3, "nonblocking_event": 2,
             "nonblocking_repeat": 3, "delay": 2, "event": 1}
    for name, statement, after, _ in simple:
        d = design(name, name.replace("_", " "))
        d.declare("event go;")
        now = 0
        for source, extra in (("d", 0), ("{q, 9}", 1)):
            for label, count in SIZES:
                count -= extra
                if count < 0:
                    continue
                given = list(range(1, count + 1)) + [9] * extra
                container = source.strip("{}").split(",")[0]
                fill = f"{container} = {listed(count)};" if count else f"{container}.delete();"
                mark = f"{name}{source}{label}"
                d.add(fill, f"t = {pattern(old)};", f"«{mark}»" + statement.format(source),
                      *(line.format(f"{container}.delete();") for line in after))
                right = len(given) == 3
                d.show(f"{source} {label}", "t", given if right else old)
                if not right:
                    d.error(mark, time=now)
                now += waits.get(name, 0)
        yield d

    for name, title, decls, reset, statement, shown, kept, taken in (
            ("row", "a row chosen at run time", ["int m[2][3];", "int at = 1;"],
             "m = '{'{1, 2, 3}, '{71, 72, 73}};", "m[at] = d;", "m[0], m[1]",
             ["'{1, 2, 3}", pattern(old)], lambda v: ["'{1, 2, 3}", v]),
            ("slice", "a slice", ["int m[5];"], "m = '{70, 71, 72, 73, 74};", "m[1:3] = {d};", "m",
             ["'{70, 71, 72, 73, 74}"], lambda v: ["'{70, " + v[2:-1] + ", 74}"]),
            ("pattern", "one row of a pattern: no row is written", ["int m[2][3];"],
             "m = '{'{1, 2, 3}, '{71, 72, 73}};", "m = '{{7, 8, 9}, {d}};", "m[0], m[1]",
             ["'{1, 2, 3}", pattern(old)], lambda v: ["'{7, 8, 9}", v]),
            ("structure", "one member of a structure: no member is written",
             ["struct { int n; int x[3]; } s;"], "s = '{5, '{71, 72, 73}};", "s = '{6, d};",
             "s.n, s.x", ["5", pattern(old)], lambda v: ["6", v]),
            ("cast_item", "an item cast to a fixed size: the queue is not written",
             ["typedef int three_t[3];", "int r[$];"], "r = '{71, 72};", "r = {three_t'(d), 9};", "r",
             ["'{71, 72}"], lambda v: [v[:-1] + ", 9}"])):
        d = design(name, title)
        d.declare(*decls)
        for label, count in SIZES:
            d.add(f"d = {listed(count)};" if count else "d.delete();", reset,
                  f"«{name}{label}»{statement}")
            places = " ".join("%0d" if part == "s.n" else "%p" for part in shown.split(", "))
            d.add(f'$display("{label}: {places}", {shown});')
            if count == 3:
                d.expected.append(f"{label}: " + " ".join(taken(pattern([1, 2, 3]))))
            else:
                d.error(f"{name}{label}")
                d.expected.append(f"{label}: " + " ".join(kept))
        yield d

    d = design("cast_forms", "an item cast to a fixed size, in every form of assignment")
    d.declare("typedef int three_t[3];", "event go;", "int r[$];")
    now = 0
    for name, statement, after, _ in FORMS:
        for label, count in SIZES:
            mark = f"{name} {label}"
            d.add(f"d = {listed(count)};" if count else "d.delete();", "r = '{71, 72};",
                  f"«{mark}»" + statement.replace("t =", "r =", 1).replace("t <=", "r <=", 1)
                  .format("{three_t'(d), 9}"), *(line.format("d.delete();") for line in after))
            d.show(mark, "r", [1, 2, 3, 9] if count == 3 else [71, 72])
            if count != 3:
                d.error(mark, time=now)
            now += waits.get(name, 0)
    yield d

    d = design("conditional", "only the branch that is taken counts")
    d.declare("logic c;")
    for value, sizes in (("1", (3, 2)), ("0", (3, 2)), ("1", (2, 3)), ("0", (2, 3)), ("'x", (3, 2))):
        both = value == "'x"
        fits = sizes[0] == 3 if value == "1" else sizes[1] == 3 if value == "0" else False
        label = f"{value.strip(chr(39))} {sizes[0]} {sizes[1]}"
        d.add(f"c = {value};", f"d = {listed(sizes[0])};", f"q = {listed(sizes[1])};",
              f"t = {pattern(old)};", f"«{label}»t = c ? {{d}} : {{q}};")
        d.show(label, "t", [1, 2, 3] if fits else old)
        if not fits or both:
            d.error(label)
    yield d

    d = design("made", "a variable that is being made gets the default values")
    d.declare("typedef int three_t[3];", "function automatic void print(string n, int v[3]);",
              '  $display("%s: %p", n, v);', "endfunction",
              "function automatic three_t back();", "  «return»return d;", "endfunction")
    for label, count in SIZES:
        values = [1, 2, 3] if count == 3 else [0, 0, 0]
        d.add(f"d = {listed(count)};" if count else "d.delete();",
              f'«argument{label}»print("argument {label}", d);', "begin",
              f"  «initial{label}»automatic int v[3] = {{d}};", f'  print("initial {label}", v);',
              "end", f"t = {pattern(old)};", "t = back();", f'print("return {label}", t);')
        d.expected += [f"{what} {label}: {pattern(values)}"
                       for what in ("argument", "initial", "return")]
        if count != 3:
            d.error(f"argument{label}")
            d.error(f"initial{label}")
            d.error("return", "top.back")
    yield d

    d = design("argument_inside", "an argument is no part of the assignment around its call")
    d.declare("function automatic int total(int v[3]);", "  return v.sum();", "endfunction",
              "function automatic int many(int v[$]);", "  return v.size();", "endfunction")
    for label, count in SIZES:
        d.add(f"d = {listed(count)};" if count else "d.delete();", f"t = {pattern(old)};",
              f"«{label}»t = {{total(d), many({{d, 1}}), 9}};")
        d.show(label, "t", [6 if count == 3 else 0, count + 1, 9])
        if count != 3:
            d.error(label)
        # The assignment has a size to check itself, which is right.
        d.add("q = '{8, 9};", f"t = {pattern(old)};", f"«{label} run»t = {{total(d), q}};")
        d.show(f"{label} run", "t", [6 if count == 3 else 0, 8, 9])
        if count != 3:
            d.error(f"{label} run")
    yield d

    for name, title, text in (("continuous", "a continuous assignment", "assign v = q;"),
                              ("always_comb", "an always_comb procedure", "always_comb v = {q};"),
                              ("port", "a port connection", "leaf u({q});")):
        d = Design(f"size_{name}", f"sources of every size: {title}", "7.6 10.10")
        d.declare("int q[$] = '{1, 2, 3};")
        shown = "v"
        if name == "port":
            d.before = ["module leaf(input int x[3]);", "endmodule", ""]
            shown = "u.x"
        else:
            d.declare("int v[3];")
        d.declare(f"«{name}»{text}")
        d.add("#1;")
        d.show("start", shown, [1, 2, 3])
        for step, (label, count, values) in enumerate(
                (("short", 2, [1, 2, 3]), ("right", 3, [4, 5, 6]), ("long", 4, [4, 5, 6]),
                 ("empty", 0, [4, 5, 6])), 1):
            d.add("q = '{4, 5, 6};" if count == 3 else f"q = {listed(count)};" if count
                  else "q.delete();", "#1;")
            d.show(label, shown, values)
            if count != 3:
                d.error(name, time=step)
        yield d


# --- The order of evaluation -------------------------------------------------------------

def order_files():
    d = Design("order_once", "each item is evaluated once, from the left", "10.10")
    d.declare("int n, t[4], r[$];", "int c[3:0] = '{6, 5, 4, 3};", "int q[$] = '{7, 8, 9};",
              "int d[] = '{10, 11, 12};", "function automatic int next(); return ++n; endfunction",
              "typedef int two_t[2];",
              "function automatic two_t both(); n += 10; return '{n, n + 1}; endfunction")
    for label, text, values, after in (
            ("calls", "{next(), next(), next(), next()}", [1, 2, 3, 4], 4),
            ("array call", "{next(), both(), next()}", [1, 11, 12, 12], 12),
            ("run", "{next(), q[0:1], next()}", [1, 7, 8, 2], 2),
            ("slice index", "{c[next() +: 2], next(), n}", [5, 4, 2, 2], 2),
            ("queue slice index", "{q[next():2], next(), n}", [8, 9, 2, 2], 2),
            ("dynamic slice index", "{d[next() +: 2], next(), n}", [11, 12, 2, 2], 2),
            ("assignment", "{(n = 5), n, (n += 1), n}", [5, 5, 6, 6], 6)):
        for target in ("t", "r"):
            d.add("n = 0;", f"{target} = {text};",
                  f'$display("{label} {target}: %p %0d", {target}, n);')
            d.expected.append(f"{label} {target}: {pattern(values)} {after}")
    yield d

    d = Design("order_capture", "an item keeps its value when a later item writes to it", "10.10")
    d.declare("int x, a[2], q[$], d[], m[int], t[4], r[$];",
              "function automatic int spoil();", "  x = 90;", "  a = '{91, 92};", "  q[0] = 93;",
              "  d[1] = 94;", "  m[1] = 95;", "  return 9;", "endfunction")
    reset = ["x = 1;", "a = '{2, 3};", "q = '{4, 5};", "d = '{6, 7, 8};", "m[2] = 11;", "m[1] = 10;"]
    for label, text, values in (
            ("single", "{x, 0, 0, spoil()}", [1, 0, 0, 9]), ("fixed", "{a, 0, spoil()}", [2, 3, 0, 9]),
            ("fixed slice", "{a[0:1], x, spoil()}", [2, 3, 1, 9]),
            ("queue", "{q, 0, spoil()}", [4, 5, 0, 9]), ("dynamic", "{d, spoil()}", [6, 7, 8, 9]),
            ("queue slice", "{q[0:1], x, spoil()}", [4, 5, 1, 9]),
            ("dynamic slice", "{d[1 +: 2], x, spoil()}", [7, 8, 1, 9]),
            ("associative", "{m, x, spoil()}", [10, 11, 1, 9]),
            ("after", "{spoil(), x, a}", [9, 90, 91, 92])):
        for target in ("t", "r"):
            d.add(*reset, f"{target} = {text};")
            d.show(f"{label} {target}", target, values)
    yield d

    d = Design("order_capture_queues", "elements that are queues keep their values too", "10.10")
    d.declare("typedef int list_t[$];", "list_t l, a[2], t[4], r[$];",
              "function automatic list_t spoil();", "  l = '{90};", "  a[0].push_back(91);",
              "  a[1].delete();", "  return '{9};", "endfunction")
    for target in ("t", "r"):
        d.add("l = '{1, 2};", "a[0] = '{3};", "a[1] = '{4, 5};", f"{target} = {{l, a, spoil()}};",
              f'$display("{target}: %p %p %p %p", {", ".join(f"{target}[{k}]" for k in range(4))});')
        d.expected.append(f"{target}: '{{1, 2}} '{{3}} '{{4, 5}} '{{9}}")
    yield d

    d = Design("order_target", "the target may be among the items", "10.10 7.6")
    d.declare("int t[4], down[3:0], q[$], d[], b[$:4], i1 = 1;", "struct { int x[2]; int y[$]; } s;")
    for target, start, text, values in (
            ("t", [1, 2, 3, 4], "{t[2:3], t[0:1]}", [3, 4, 1, 2]),
            ("t", [1, 2, 3, 4], "{t[3], t[0:2]}", [4, 1, 2, 3]),
            ("down", [1, 2, 3, 4], "{down[i1 -: 2], down[3:2]}", [3, 4, 1, 2]),
            ("q", [1, 2, 3], "{q[1:$], q[0]}", [2, 3, 1]),
            ("q", [1, 2], "{q, q, q}", [1, 2, 1, 2, 1, 2]),
            ("d", [1, 2, 3], "{d[1:2], d}", [2, 3, 1, 2, 3]),
            ("b", [1, 2], "{0, b, 9}", [0, 1, 2, 9]),
            ("s.x", [1, 2], "{s.x[1], s.x[0]}", [2, 1]),
            ("s.y", [1, 2], "{s.x, s.y}", [2, 1, 1, 2])):
        d.add(f"{target} = {pattern(start)};", f"{target} = {text};")
        d.show(f"{target} from {text}", target, values)
    d.add("q = '{5, 6, 7, 8};", "t = q;", "q = t;", "q = {t, q[0:0]};")
    d.show("through a queue", "q", [5, 6, 7, 8, 5])
    yield d


# --- Slices outside their array -------------------------------------------------------------

def range_files():
    arrays = {"fixed_up": ("int a[3] = '{10, 11, 12};", [0, 1, 2]),
              "fixed_down": ("int a[2:0] = '{10, 11, 12};", [2, 1, 0]),
              "fixed_offset": ("int a[5:7] = '{10, 11, 12};", [5, 6, 7]),
              "dynamic": ("int a[] = '{10, 11, 12};", [0, 1, 2])}
    starts = [("int signed", "{}", (-2, -1, 0, 1, 2, 3, 6)),
              ("logic [66:0]", "67'd{}", (1, 2, 2 ** 64, 2 ** 64 + 1, 2 ** 66 + 2)),
              ("logic signed [64:0]", "65'sd{}", (2 ** 63, 2 ** 64 - 1)),
              ("byte unsigned", "{}", (0, 5, 6, 7, 255)),
              ("logic [3:0]", "4'b{}", ("x", "z", "1x"))]
    for name, (decl, indices) in arrays.items():
        d = Design(f"range_{name}", f"slices that lie outside a {name.replace('_', ' ')} array",
                   "7.4.6 7.6 10.10 11.5.1")
        d.declare(decl, "int t[2], r[$];", *(f"{kind} s{n};" for n, (kind, _, _) in enumerate(starts)))
        held = dict(zip(indices, (10, 11, 12)))
        falls = indices[0] > indices[-1]
        for n, (_, literal, values) in enumerate(starts):
            for start in values:
                d.add(f"s{n} = {literal.format(start)};")
                for sign in ("+:", "-:"):
                    if isinstance(start, str):
                        given = [0, 0]
                    else:
                        low = start if sign == "+:" else start - 1
                        order = [low + 1, low] if falls else [low, low + 1]
                        given = [held.get(i, 0) for i in order]
                    d.add(f"t = {{a[s{n} {sign} 2]}};", f"r = {{a[s{n} {sign} 2], 1}};",
                          f'$display("{start} {sign} %p %p", t, r);')
                    d.expected.append(f"{start} {sign} {pattern(given)} {pattern([*given, 1])}")
        yield d


# --- Unpacked structures -------------------------------------------------------------------

RECORD = "typedef struct { int n; string s; } rec_t;"
# name, declarations, the item, its records.
RECORD_ITEMS = [
    ("variable", ["rec_t x = '{1, \"a\"};"], "x", [(1, "a")]),
    ("pattern", [], "rec_t'{2, \"b\"}", [(2, "b")]),
    ("call", ["function automatic rec_t make(int n); return '{n, \"c\"}; endfunction"], "make(3)",
     [(3, "c")]),
    ("fixed", ["rec_t a[2] = '{'{4, \"d\"}, '{5, \"e\"}};"], "a", [(4, "d"), (5, "e")]),
    ("slice", ["rec_t b[2:0] = '{'{6, \"f\"}, '{7, \"g\"}, '{8, \"h\"}};"], "b[1:0]",
     [(7, "g"), (8, "h")]),
    ("queue", ["rec_t q[$];"], "q", [(9, "i"), (10, "j")]),
    ("dynamic", ["rec_t d[];"], "d", [(11, "k")]),
    ("empty", ["rec_t e[$];"], "e", []),
]
RECORD_SETUP = {"queue": ["q.push_back('{9, \"i\"});", "q.push_back('{10, \"j\"});"],
                "dynamic": ["d = new[1];", "d[0] = '{11, \"k\"};"]}


def record_files():
    for name, decls, text, records in RECORD_ITEMS:
        d = Design(f"record_{name}", f"structures from a {name} item", "10.10 7.6 7.2")
        d.declare(RECORD, *decls, "rec_t y = '{90, \"y\"};", "rec_t qt[$], dt[], bt[$:7];")
        d.add(*RECORD_SETUP.get(name, []))
        other = [(90, "y")]
        sources = [("only", f"{{{text}}}", records), ("first", f"{{{text}, y}}", records + other),
                   ("last", f"{{y, {text}}}", other + records),
                   ("twice", f"{{{text}, y, {text}}}", records + other + records)]
        if name in ("fixed", "slice", "queue", "dynamic", "empty"):
            sources.append(("alone", text, records))
        for position, source, given in sources:
            targets = ["qt", "dt", "bt"]
            if given:
                d.declare(f"rec_t up{len(given)}[{len(given)}], down{len(given)}[{len(given) - 1}:0];")
                targets += [f"up{len(given)}", f"down{len(given)}"]
            for target in targets:
                d.add(f"{target} = {source};")
                d.each(f"{position} {target}", target, f'" %0d%s", {target}[i].n, {target}[i].s',
                       [f"{n}{s}" for n, s in given])
        yield d

    d = Design("record_self", "containers of structures among their own items", "10.10 7.6 7.2")
    d.declare(RECORD, "rec_t q[$], t[2], x = '{1, \"a\"};")
    show = '" %0d%s", {0}[i].n, {0}[i].s'
    d.add("q = {x};", "x.n = 2;", "q = {q, x, q};")
    d.each("queue", "q", show.format("q"), ["1a", "2a", "1a"])
    d.add("t = '{'{3, \"c\"}, '{4, \"d\"}};", "t = {t[1], t[0]};")
    d.each("fixed", "t", show.format("t"), ["4d", "3c"])
    d.add("t <= {x, t[0]};", "x.s = \"z\";", "#1;")
    d.each("nonblocking", "t", show.format("t"), ["2a", "4d"])
    yield d

    d = Design("record_size", "sources of every size: structures", "7.6 10.10 7.2")
    d.declare(RECORD, "rec_t q[$], t[2], x = '{9, \"x\"};")
    for source, extra in (("q", 0), ("{x, q}", 1)):
        for count in (0, 1, 2, 3):
            given = [f"{k}r" for k in range(count)]
            given = (["9x"] if extra else []) + given
            label = f"{source} {count}"
            d.add("q.delete();", f"for (int k = 0; k < {count}; k++) q.push_back('{{k, \"r\"}});",
                  "t = '{'{71, \"a\"}, '{72, \"b\"}};", f"«{label}»t = {source};")
            d.each(label, "t", show.format("t"), given if len(given) == 2 else ["71a", "72b"])
            if len(given) != 2:
                d.error(label)
    yield d


# --- Illegal neighbours ---------------------------------------------------------------------

ILLEGAL_DECLS = ["int f[4], a[2], q[$], m[2][2];"]
ILLEGAL = [
    # name, why, clauses, more declarations, the statement with «» where the
    # error is, the error.
    ("too_many", "five elements for an array of four (10.10)", "10.10 7.6", [],
     "f = «»{a, a, 1};", "array concatenation for 'int$[4]' requires 4 elements but 5 were provided"),
    ("too_few", "three elements for an array of four (10.10)", "10.10 7.6", [], "f = «»{1, a};",
     "array concatenation for 'int$[4]' requires 4 elements but 3 were provided"),
    ("empty", "no element for an array of four (10.10)", "10.10 7.6", [], "f = «»{};",
     "array concatenation for 'int$[4]' requires 4 elements but 0 were provided"),
    ("conditional_size", "each branch has to fit the target (10.10, 11.4.11)", "10.10 11.4.11",
     ["bit c;"], "f = c ? {a, a} : «»{a, 1};",
     "array concatenation for 'int$[4]' requires 4 elements but 3 were provided"),
    ("replication", "a replication is no unpacked array concatenation (10.10)", "10.10 11.4.12.1",
     [], "f «»= {4{1}};",
     "no implicit conversion from 'bit[127:0]' to 'int$[4]'; explicit conversion exists, are you "
     "missing a cast?"),
    ("pattern_item", "a pattern without a type is no item (10.10.1)", "10.10.1 10.9", [],
     "f = {a, «»'{3, 4}};", "assignment pattern target type cannot be deduced in this context"),
    ("unsized_inner", "braces around an item of type int form a vector, whose parts have a size "
     "(10.10.3, 11.4.12)", "10.10.3 11.4.12", [], "f = {a, 1, {«»3, 4}};",
     "unsized integer in concat; using a width of 32 [-Wunsized-concat]"),
    ("associative_target", "an associative array takes no concatenation (10.10)", "10.10 7.9.9",
     ["int s[int];"], "s = «»{1, 2};",
     "array concatenations cannot be used for associative arrays"),
    ("associative_alone", "an associative array is assigned to associative arrays only (7.9.9)",
     "7.9.9 7.6", ["int s[int];"], "a «»= s;",
     "no implicit conversion from 'int$[int]' to 'int$[2]'; explicit conversion exists, are you "
     "missing a cast?"),
    ("string_item", "a string is no element of an array of int (10.10)", "10.10", ["string t;"],
     "a = {«»t, 1};", "invalid operand type 'string' in concatenation"),
    ("string_array_item", "an array of strings gives no elements of type int (10.10)", "10.10",
     ["string t[2];"], "f = {«»t, a};", "invalid operand type 'string$[2]' in concatenation"),
    ("structure_item", "the structure types are not assignment compatible (10.10, 6.22)",
     "10.10 6.22.2", ["typedef struct { int n; } one_t;", "typedef struct { int n; } two_t;",
                      "one_t x;", "two_t y[2];"], "y = {«»x, x};",
     "invalid operand type 'one_t' in concatenation"),
    ("rows_item", "the elements of the item are rows, not of type int (10.10)", "10.10", [],
     "f = {«»m};", "invalid operand type 'int$[2][2]' in concatenation"),
    ("row_target", "an int is no row of the target (10.10)", "10.10", [], "m = {a, «»1};",
     "invalid operand type 'int' in concatenation"),
    ("target", "an unpacked array concatenation is no target (10.10, 10.10.2)", "10.10 10.10.2", [],
     "{«»a, f[0:1]} = q;", "invalid operand type 'int$[2]' in concatenation"),
    ("ref_argument", "a ref argument is no assignment context (10.10, 13.5.2)", "10.10 13.5.2",
     ["function automatic void g(ref int v[$]); endfunction"], "g({«»a, 1});",
     "invalid operand type 'int$[2]' in concatenation"),
    ("array_size", "the sizes of the fixed arrays differ (7.6)", "7.6", [], "f «»= a;",
     "value of type 'int$[2]' cannot be assigned to type 'int$[4]'"),
    ("slice_size", "the sizes of the slice and the array differ (7.6)", "7.6 7.4.6", ["int d[];"],
     "a «»= d[0 +: 3];", "value of type 'int$[3]' cannot be assigned to type 'int$[2]'"),
    ("element_type", "the element types are not equivalent (7.6)", "7.6 6.22.2", ["byte b[$];"],
     "a «»= b;", "no implicit conversion from 'byte$[$]' to 'int$[2]'; explicit conversion exists, "
     "are you missing a cast?"),
    ("element_type_queue", "the element types are not equivalent (7.6)", "7.6 6.22.2",
     ["byte b[2];"], "q «»= b;", "value of type 'byte$[2]' cannot be assigned to type 'int$[$]'"),
]


def generated():
    yield from item_files()
    yield from element_files()
    yield from convert_files()
    yield from target_files()
    yield from form_files()
    yield from place_files()
    yield from size_files()
    yield from order_files()
    yield from range_files()
    yield from record_files()


def header(name, title, clauses, extra, kind="simulation"):
    return ["/*", f":name: {PREFIX}{name}", f":description: {title}", ":tags: arrays",
            f":type: {kind}", f":lrm: 1800-2023 {clauses}", ":oracle: spec", ":spec_check: ai",
            ":fourstate: no", ":nondeterministic: no",
            f":generator: gen_array_concat_matrix.py@{VERSION}", ":top_module: top", *extra,
            "*/", "// Generated by tools/gen_array_concat_matrix.py; change the generator, "
            "not this file."]


def design_files(d):
    name = PREFIX + d.name
    extra = [f":expected_stdout: @{name}.expected"]
    if d.errors:
        extra.append(f":expected_stderr: @{name}.stderr")
    lines, marks = [], {}
    for number, line in enumerate(header(d.name, d.title, d.clauses, extra) + d.body(), 1):
        if "«" in line:
            start, end = line.index("«"), line.index("»")
            marks[line[start + 1:end]] = number
            line = line[:start] + line[end + 1:]
        lines.append(line)
    yield f"{name}.sv", "\n".join(lines) + "\n"
    yield f"{name}.expected", "\n".join(d.expected) + "\n"
    if d.errors:
        yield f"{name}.stderr", "".join(
            f"{name}.sv:{marks[mark]}: error: {MESSAGE} [{scope} @ {time}ns]\n"
            for mark, scope, time in d.errors)


def files():
    out = {}
    for d in generated():
        for name, text in design_files(d):
            assert name not in out, name
            out[name] = text
    for name, why, clauses, decls, statement, error in ILLEGAL:
        body = ["module top;", *(f"  {d}" for d in (*ILLEGAL_DECLS, *decls)),
                f"  initial {statement}", "endmodule"]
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
