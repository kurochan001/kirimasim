#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix tests of let of TEST_SUITE.md ("P16 M2 matrices") in
tests/suite/syntax/.

  tools/gen_let_matrix.py           # writes the files
  tools/gen_let_matrix.py --check   # exit 1 if a file differs

A use of a let is its body with the actual arguments in place of the formals
(11.12): in parentheses, with a cast for each typed formal, with the names of
the body looked up from the declaration, and with the clock of the place of
use for the sampled value functions. The declaration does nothing itself.

let_matrix. The axes: the place of the declaration (PLACES); the use (a
continuous assignment, a procedure, a function, an immediate and a concurrent
assertion); the arguments and the body (KINDS). At every use a variable
hides the k that the bodies read. Each line gives the value of the let, that
of the expression written in place, and the two are the same; x and y have
other values in the second round.

let_sampled_matrix. The place of the declaration; the sampled value function;
its use in a clocked procedure and in a concurrent assertion. Each line gives
the values of one function at each clock.

let_clocking_matrix. A let declared in a clocking block, among its signals;
and one of the enclosing scope, where the expression of a clocking input
looks its names up (14.3), used in such an expression.

let_illegal_*. What 11.12 and 16.6 do not allow.

The expected outputs come from the Python expressions below, not from a run.
A person checks them once for all the tests made from them (TEST_SUITE.md,
"Sampling by people").
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / "tests" / "suite" / "syntax"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1
MARK = "<^>"
ROUNDS = [(15, 15), (3, 9)]  # The values of x and y.


def byte(v):
    return (v + 128) % 256 - 128


# (name, the declarations with {n} for a prefix, the use, the expression in
# place, its value). In place, held is a second variable with the value of k.
# x and y are 4 bits wide and r, the target, is an int.
KINDS = [
    ("none", ["let {n}none = k + x;"], "{n}none", "(held + x)", lambda k, x, y: k + x),
    ("paren", ["let {n}paren() = k - 1;"], "{n}paren() * 2", "(held - 1) * 2",
     lambda k, x, y: (k - 1) * 2),
    ("untyped", ["let {n}untyped(p) = p * k;"], "{n}untyped(y + 1)", "((y + 1) * held)",
     lambda k, x, y: (y + 1) * k),
    ("typed", ["let {n}typed(logic [1:0] p, int q) = p * q;"], "{n}typed(y, 3)",
     "(2'(y) * int'(3))", lambda k, x, y: (y & 3) * 3),
    ("signed", ["let {n}signed(byte p) = p;"], "{n}signed(k_use + x)", "(byte'(k_use + x))",
     lambda k, x, y: byte(200 + x)),
    ("real", ["let {n}real(real p) = p / 2;"], "{n}real(y)", "(real'(y) / 2)",
     lambda k, x, y: (y + 1) // 2),
    ("default", ["let {n}default(p, q = k) = p * 100 + q;"], "{n}default(y)", "(y * 100 + held)",
     lambda k, x, y: y * 100 + k),
    ("named", ["let {n}named(p, q = k) = p * 100 + q;"], "{n}named(.q(x), .p(y))",
     "(y * 100 + x)", lambda k, x, y: y * 100 + x),
    ("nested", ["let {n}inc(p) = p + k;", "let {n}dbl(p) = p * 2;",
                "let {n}nested(q) = {n}dbl({n}inc(q));"], "{n}nested(x - 1)",
     "(((x - 1) + held) * 2)", lambda k, x, y: (x - 1 + k) * 2),
    # The width of the context reaches into the body; in braces there is none.
    ("context", ["let {n}add(p, q) = p + q;"], "{n}add(x, y)", "(x + y)", lambda k, x, y: x + y),
    ("self", [], "{{{n}add(x, y)}}", "{{(x + y)}}", lambda k, x, y: (x + y) & 15),
    ("bits", [], "$bits({n}add(x, y))", "$bits((x + y))", lambda k, x, y: 4),
]
# A concurrent assertion does not take these operands, also written in place.
NOT_SAMPLED = ("real", "bits")
# An actual with a side effect, in procedures only.
CALL = ("call", ["let {n}twice(p) = p + p;"], "{n}twice(next())", "(next() + next())")

# The places, with the value of k in each.
PLACES = {"package": 10, "unit": 11, "module": 12, "interface": 13, "program": 14, "generate0": 15,
          "generate1": 16, "block": 17, "named_block": 18, "fork": 19, "function": 20, "task": 21,
          "method": 22, "static_method": 23}


def lets(n, kinds=KINDS + [CALL]):
    return [d.format(n=n) for kind in kinds for d in kind[1]]


class Page:
    """The body of the test and its expected output."""

    def __init__(self):
        self.exp = []
        self.time = 0

    def slot(self):
        self.time += 1
        return self.time

    def uses(self, place, n, k, ways):
        """Statements that print every kind used in place, for one round each."""
        out = []
        for i, (x, y) in enumerate(ROUNDS):
            at = []
            for name, _, use, form, value in KINDS:
                use, form, v = use.format(n=n), form.format(n=n), value(k, x, y)
                at += [f"a = {use}; b = {form};",
                       f'$display("{place} {name} {i}: procedure %0d %0d", a, b);',
                       f"assert (int'({use}) == {v}) passed++;"
                       if name not in ("self", "bits") else f"assert ({use} == {v}) passed++;"]
                self.exp.append(f"{place} {name} {i}: procedure {v} {v}")
                if "wire" in ways:
                    at.append(f'$display("{place} {name} {i}: wire %0d %0d", w_{name}, v_{name});')
                    self.exp.append(f"{place} {name} {i}: wire {v} {v}")
                if "function" in ways:
                    at.append(f'$display("{place} {name} {i}: function %0d", f_{name}(99));')
                    self.exp.append(f"{place} {name} {i}: function {v}")
            at += ["calls = 0;", f"a = {CALL[2].format(n=n)}; b = {CALL[3]};",
                   f'$display("{place} call {i}: %0d %0d calls %0d", a, b, calls);',
                   f'$display("{place} assert {i}: %0d", passed); passed = 0;']
            self.exp += [f"{place} call {i}: 3 7 calls 4", f"{place} assert {i}: {len(KINDS)}"]
            out += [f"#({self.slot()} * 10 - $time);", f"x = {x}; y = {y}; #1;", *at]
            if "property" in ways:
                out += ["hits = 0; clk = 1; #1 clk = 0; #1;",
                        f'$display("{place} property {i}: %0d", hits);']
                self.exp.append(f"{place} property {i}: {len(KINDS) - len(NOT_SAMPLED)}")
        return out

    def scope(self, place, n, k, declare=True, ways=("wire", "function", "property"), own=None):
        """The items of a scope where continuous assignments can stand."""
        out = ["int hits;"] if "property" in ways else []
        if declare:
            out += [f"int k = {k}, held = {k};", *lets(n)]
        for name, _, use, form, value in KINDS:
            use, form = use.format(n=n), form.format(n=n)
            if "wire" in ways:
                out += [f"wire integer w_{name} = {use}, v_{name} = {form};"]
            if "function" in ways:
                out += [f"function automatic int f_{name}(int k); return {use}; endfunction"]
            if "property" in ways and name not in NOT_SAMPLED:
                out += [f"p_{name}: assert property (@(posedge clk) int'({use}) == int'({form})) "
                        "hits++;"]
        out += ["initial begin", "  automatic int k = 99;", "  automatic int a, b;",
                *["  " + s for s in self.uses(place, n, k, ways)], *(own or []), "end"]
        return ["  " + line for line in out]

    def local(self, place, n, k):
        """Declarations and statements of a procedural scope."""
        return [*lets(n), f"begin", "  automatic int k = 99;", "  automatic int a, b;",
                *["  " + s for s in self.uses(place, n, k, ())], "end"]


# The variables that the uses share. Nothing reads them where k is declared.
SHARED = ["package shared;", "  logic [3:0] x, y;", "  logic clk = 0;", "  int k_use = 200;",
          "  int calls, passed;", "  function automatic int next();",
          "    calls++;", "    return calls;", "  endfunction", "endpackage"]


def let_matrix():
    page = Page()
    out = [*SHARED, "package declared;", "  import shared::*;",
           f"  int k = {PLACES['package']}, held = {PLACES['package']};",
           *["  " + d for d in lets("pk_")], "endpackage",
           "import shared::*;",
           f"int k = {PLACES['unit']}, held = {PLACES['unit']};", *lets("un_"),
           "module user_package;", "  import declared::*;", "  int k = 98;", *page.scope("package", "pk_", PLACES["package"], False), "endmodule",
           "module user_unit;", "  int k = 98;",
           *page.scope("unit", "un_", PLACES["unit"], False), "endmodule",
           "module user_module;", *page.scope("module", "l_", PLACES["module"]), "endmodule",
           "interface user_interface;", *page.scope("interface", "l_", PLACES["interface"]),
           "endinterface", "module user_generate;", "  for (genvar i = 0; i < 2; i++) begin : g"]
    # The two iterations declare the same lets over another k.
    both = [page.scope(f"generate{i}", "l_", PLACES[f"generate{i}"]) for i in range(2)]
    out += ["    if (i == 0) begin : first", *["    " + s for s in both[0]], "    end else begin : "
            "second", *["    " + s for s in both[1]], "    end", "  end", "endmodule",
            "module user_block;", "  initial begin",
            f"    automatic int k = {PLACES['block']}, held = {PLACES['block']};",
            *["    " + s for s in page.local("block", "l_", PLACES["block"])], "  end",
            "  initial begin : named", f"    static int k = {PLACES['named_block']};",
            f"    static int held = {PLACES['named_block']};",
            *["    " + s for s in page.local("named_block", "l_", PLACES["named_block"])], "  end",
            "  initial fork", "    begin", f"      automatic int k = {PLACES['fork']}, held = "
            f"{PLACES['fork']};", *["      " + s for s in page.local("fork", "l_", PLACES["fork"])],
            "    end", "  join"]
    for place, head, tail, call in (
            ("function", "function automatic void in_function(int k, int held, int round);",
             "endfunction", None),
            ("task", "task automatic in_task(int k, int held);", "endtask", None)):
        if place == "task":
            out += ["  " + head, *["    " + s for s in page.local(place, "l_", PLACES[place])],
                    "  " + tail, f"  initial in_task({PLACES[place]}, {PLACES[place]});"]
            continue
        out += function(page, place, head, tail)
    out += ["endmodule", *method(page), "program user_program;",
            *page.scope("program", "l_", PLACES["program"],
                        own=["  $finish;"]), "endprogram", "module top;",
            *[f"  {m} u_{m}();" for m in ("user_package", "user_unit", "user_module",
                                          "user_interface", "user_generate", "user_block",
                                          "user_method", "user_program")], "endmodule"]
    return test("let_matrix", "let declared in every scope that allows it and used in continuous "
                "assignments, procedures, functions and assertions: names of the declaration "
                "hidden at the use, arguments without and with a type, defaults, actuals with "
                "side effects, a let within a let and the width of the context",
                out, page.exp, "11.12 23.9", "292 293")


def timeless(page, place, n, k):
    """The uses without a delay: the caller sets x and y and the round."""
    out = []
    for i, (x, y) in enumerate(ROUNDS):
        out.append(f"if (round == {i}) begin")
        for name, _, use, form, value in KINDS:
            use, form, v = use.format(n=n), form.format(n=n), value(k, x, y)
            out += [f"  a = {use}; b = {form};",
                    f'  $display("{place} {name} {i}: procedure %0d %0d", a, b);']
            page.exp.append(f"{place} {name} {i}: procedure {v} {v}")
        out += ["  calls = 0;", f"  a = {CALL[2].format(n=n)}; b = {CALL[3]};",
                f'  $display("{place} call {i}: %0d %0d calls %0d", a, b, calls);', "end"]
        page.exp.append(f"{place} call {i}: 3 7 calls 4")
    return out


def rounds(page, call):
    out = ["  initial begin"]
    for i, (x, y) in enumerate(ROUNDS):
        out.append(f"    #({page.slot()} * 10 - $time); x = {x}; y = {y}; {call.format(i=i)}")
    return [*out, "  end"]


def function(page, place, head, tail):
    k = PLACES[place]
    return ["  " + head, *["    " + d for d in lets("l_")], "    begin",
            "      automatic int k = 99;", "      automatic int a, b;",
            *["      " + s for s in timeless(page, place, "l_", k)], "    end", "  " + tail,
            *rounds(page, f"in_function({k}, {k}, {{i}});")]


def method(page):
    """Methods: the lets read the properties of the class."""
    k, s = PLACES["method"], PLACES["static_method"]
    out = ["class holder;", f"  int k = {k}, held = {k};",
           f"  static int s_k = {s}, s_held = {s};", "  function void run(int round);",
           *["    " + d for d in lets("l_")], "    let through_this(p) = this.k * p;", "    begin",
           "      automatic int k = 99;", "      automatic int a, b;",
           *["      " + t for t in timeless(page, "method", "l_", k)],
           "      a = through_this(round + 2); b = (this.k * (round + 2));",
           '      $display("method this %0d: procedure %0d %0d", round, a, b);', "    end",
           "  endfunction", "  static function void run_static(int round);",
           "    let scaled(p) = s_k * p;", "    begin", "      automatic int s_k = 99;",
           '      $display("static_method untyped %0d: procedure %0d %0d", round, scaled(x), '
           "(s_held * x));", "    end", "  endfunction", "endclass", "module user_method;",
           "  holder h = new;"]
    # The lines of this come after those of their round.
    at = len(page.exp) // 1
    half = [i for i, line in enumerate(page.exp) if line.startswith("method call 0")][0]
    page.exp.insert(half + 1, f"method this 0: procedure {k * 2} {k * 2}")
    page.exp.append(f"method this 1: procedure {k * 3} {k * 3}")
    assert at == half + 1 + len(KINDS) + 1
    out += rounds(page, "h.run({i});")
    for i, (x, _) in enumerate(ROUNDS):
        page.exp.append(f"static_method untyped {i}: procedure {s * x} {s * x}")
    out += rounds(page, "holder::run_static({i});")
    return [*out, "endmodule"]


# --- Sampled value functions -------------------------------------------------

# The value of s at each clock; it changes between the clocks.
S = [0, 1, 1, 0, 1, 0, 0, 1]


def past(i, n=1):
    return S[i - n] if i >= n else 0


FUNCTIONS = [
    ("rose", "let {n}rose(p) = $rose(p);", "{n}rose(s)", "($rose(s))",
     lambda i: S[i] and not past(i)),
    ("fell", "let {n}fell(p) = $fell(p);", "{n}fell(s)", "($fell(s))",
     lambda i: not S[i] and past(i)),
    ("stable", "let {n}stable(p) = $stable(p);", "{n}stable(s)", "($stable(s))",
     lambda i: S[i] == past(i)),
    ("changed", "let {n}changed = $changed(s);", "{n}changed", "($changed(s))",
     lambda i: S[i] != past(i)),
    ("past", "let {n}past(p) = $past(p);", "{n}past(s)", "($past(s))", past),
    ("past2", "let {n}past2(p, q = 2) = $past(p, q);", "{n}past2(s)", "($past(s, 2))",
     lambda i: past(i, 2)),
    ("sampled", "let {n}sampled(p) = $sampled(p);", "{n}sampled(s)", "($sampled(s))",
     lambda i: S[i]),
    ("nested", "let {n}same(p) = p; let {n}both(p) = {n}rose(p) || {n}fell({n}same(p));",
     "{n}both(s)", "($rose(s) || $fell(s))", lambda i: S[i] != past(i)),
    ("event", "let {n}event(p, event e) = $rose(p, @(e));", "{n}event(s, posedge clk)",
     "($rose(s, @(posedge clk)))", lambda i: S[i] and not past(i)),
]


def sampled_matrix():
    exp, out = [], ["package timing;", "  logic clk = 0, s = 0;", "endpackage", "package declared;",
                    "  import timing::*;", *["  " + f[1].format(n="pk_") for f in FUNCTIONS],
                    "endpackage", "import timing::*;", *[f[1].format(n="un_") for f in FUNCTIONS]]
    count = len(S)

    def scope(place, n, declare):
        body = [f[1].format(n=n) for f in FUNCTIONS] if declare else []
        for name, _, use, form, value in FUNCTIONS:
            use, form = use.format(n=n), form.format(n=n)
            bits = "".join(str(int(bool(value(i)))) for i in range(count))
            body += [f"string a_{name}, b_{name}, c_{name};",
                     f"always @(posedge clk) a_{name} = {{a_{name}, {use} ? \"1\" : \"0\"}};",
                     f"always @(posedge clk) b_{name} = {{b_{name}, {form} ? \"1\" : \"0\"}};",
                     f"assert property (@(posedge clk) {use}) c_{name} = {{c_{name}, \"1\"}}; "
                     f"else c_{name} = {{c_{name}, \"0\"}};"]
            exp.append(f"{place} {name}: {bits} {bits} {bits}")
        return ["  " + s for s in body]

    def report(order):
        return [f"  initial #{200 + order} begin",
                *[f'    $display("{{place}} {name}: %s %s %s", a_{name}, b_{name}, c_{name});'
                  for name, *_ in FUNCTIONS], "  end"]

    def add(head, tail, place, n, order, extra=(), declare=True):
        rows = [head, *extra, *scope(place, n, declare),
                *[r.replace("{place}", place) for r in report(order)]]
        return [*rows, tail]

    out += add("module user_package;", "endmodule", "package", "pk_", 0,
               ["  import declared::*;"], False)
    out += add("module user_unit;", "endmodule", "unit", "un_", 1, (), False)
    out += add("module user_module;", "endmodule", "module", "l_", 2)
    out += add("interface user_interface;", "endinterface", "interface", "l_", 3)
    out += ["module user_generate;", "  if (1) begin : g",
            *["  " + r for r in add("", "", "generate", "l_", 4)[1:-1]], "  end", "endmodule",
            "module top;", *[f"  user_{m} u_{m}();" for m in ("package", "unit", "module",
                                                             "interface", "generate")],
            "  initial begin"]
    out += [f"    s = {v}; #5 clk = 1; #5 clk = 0;" for v in S]
    out += ["    #200 $finish;", "  end", "endmodule"]
    return test("let_sampled_matrix", "let whose bodies hold sampled value functions, which take "
                "the clock of the place of use: a clocked procedure and a concurrent assertion, "
                "with the let in a package, the compilation unit, a module, an interface and a "
                "generate block", out, exp, "11.12 16.9.3", "292")


# --- Clocking blocks ---------------------------------------------------------


def clocking_matrix():
    out = ["interface bus(input logic clk);", "  logic [7:0] v = 8'h00;", "  let pick = v[5:2];",
           "  clocking cb @(posedge clk);", "    let double(p) = p * 2;", "    input low = pick;",
           "    input v;", "  endclocking", "endinterface", "module top;",
           "  logic clk = 0;", "  logic [7:0] v = 8'h00;", "  int k = 3;",
           "  let part(p) = p;", "  let high = v[7:4];", "  bus u_bus(clk);",
           "  clocking cb @(posedge clk);", "    let first = k;", "    input all = part(v);",
           "    let between(p = k) = p + first;", "    input top4 = high;", "    let last = v;",
           "  endclocking", "  initial begin"]
    exp = []
    for i, v in enumerate((0x5A, 0xC7, 0x18)):
        w = v ^ 255
        out += [f"    v = 8'h{v:02x}; u_bus.v = 8'h{w:02x}; #5 clk = 1; #1 v = 8'hff;",
                f'    $display("clocking {i}: %h %h %h %h", cb.all, cb.top4, u_bus.cb.low, '
                "u_bus.cb.v); #4 clk = 0;"]
        exp.append(f"clocking {i}: {v:02x} {v >> 4:x} {(w >> 2) & 15:x} {w:02x}")
    out += ["    $finish;", "  end", "endmodule"]
    return test("let_clocking_matrix", "let declared in a clocking block, first, between and last "
                "among its signals, and let of the enclosing scope in the expressions of its "
                "inputs, in a module and in an interface", out, exp, "11.12 14.3", None)


# --- What is not allowed -----------------------------------------------------

ILLEGAL = {
    "chandle_formal": ("a let formal of type chandle", "16.6", "294",
                       ["  let same(chandle <^>p) = p == null;"], None),
    "class_formal": ("a let formal of a class type", "16.6", "294",
                     ["  class box; int n; endclass", "  let same(box <^>p) = p == null;"], None),
    "static_method_property": ("a let in a static method that reads a property", "8.10 11.12",
                               "293", ["  class box;", "    int n;",
                                       "    static function int get();",
                                       "      let value = <^>n;", "      return value;",
                                       "    endfunction", "  endclass",
                                       "  initial $display(\"%0d\", box::get());"], None),
    "hierarchical": ("a let used through a hierarchical name", "11.12", None,
                     ["  if (1) begin : g", "    let one = 1;", "  end",
                      "  initial $display(\"%0d\", <^>g.one);"], None),
    "recursive": ("a let that uses itself", "11.12", None, ["  let again(p) = <^>again(p) + 1;"],
                  None),
}
TYPE = ("expression of type '{}' is not valid in concurrent assertions; type must "
        "be cast compatible with an integral type")
MESSAGES = {
    "chandle_formal": TYPE.format("chandle"),
    "class_formal": TYPE.format("box"),
    "static_method_property": "invalid use of non-static class property 'n'",
    "hierarchical": "hierarchical references to let declarations are not allowed",
    "recursive": "let declaration 'again' is recursive",
}


def header(name, text, lrm, issue, top="top", error=None):
    lines = ["/*", f":name: {name}", f":description: {text}", ":tags: syntax let",
             ":type: simulation", f":lrm: 1800-2023 {lrm}", ":oracle: spec", ":spec_check: ai",
             ":fourstate: no", ":nondeterministic: no", f":generator: gen_let_matrix.py@{VERSION}"]
    if issue:
        lines.append(f":issue: {issue}")
    lines.append(f":top_module: {top}")
    if error:
        lines += [f":should_fail_because: {text}", f":expected_error: {error}"]
    else:
        lines.append(f":expected_stdout: @{name}.expected")
    return [*lines, "*/", "// Generated by tools/gen_let_matrix.py; change the generator, not this "
            "file."]


def test(name, text, rows, exp, lrm, issue):
    sv = header(name, text, lrm, issue) + ["`timescale 1ns/1ns", *rows, ""]
    return {f"{name}.sv": "\n".join(sv), f"{name}.expected": "\n".join(exp) + "\n"}


def illegal():
    out = {}
    for tag, (text, lrm, issue, rows, _) in ILLEGAL.items():
        name = f"let_illegal_{tag}"
        rows = ["module top;", *rows, "endmodule"]
        head = len(header(name, text, lrm, issue, error="?"))
        line = next(i for i, r in enumerate(rows) if MARK in r)
        where = f"{head + line + 1}:{rows[line].index(MARK) + 1}: error: {MESSAGES[tag]}"
        sv = header(name, text, lrm, issue, error=where)
        out[f"{name}.sv"] = "\n".join(sv + [r.replace(MARK, "") for r in rows] + [""])
    return out


def files():
    return let_matrix() | sampled_matrix() | clocking_matrix() | illegal()


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    bad = 0
    for name, text in files().items():
        path = OUT / name
        if args.check:
            if not path.exists() or path.read_text(encoding="utf-8") != text:
                print(f"gen_let_matrix: {path.relative_to(OUT.parent.parent.parent)} is out of "
                      "date; run tools/gen_let_matrix.py", file=sys.stderr)
                bad += 1
        else:
            path.write_text(text, encoding="utf-8")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
