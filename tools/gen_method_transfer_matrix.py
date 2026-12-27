#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix test of what a call of a method passes, of
TEST_SUITE.md ("Mechanism matrix"), in tests/suite/proc/.

  tools/gen_method_transfer_matrix.py           # writes the files
  tools/gen_method_transfer_matrix.py --check   # exit 1 if a file differs from what it would write

A subroutine gets its inputs when it is called and gives its outputs back when
it returns (13.5.1); a ref argument is the variable itself (13.5.2). It is the
same for every way to name the subroutine: a virtual method runs the method of
the object's own class (8.20), and super names that of the base class (8.15).

The axes: the type of the arguments; the caller, whose variables are the
actuals (an initial procedure with static ones, a method with automatic ones);
and in each file the way of calling (a virtual method, a virtual method whose
arguments are inputs alone, a method, super, a static method, a function
outside a class, a constructor, a virtual task that waits). Each subroutine but
two has an argument of every direction.

Each line shows the way, whether the subroutine saw the expected input, inout,
ref and const ref, and whether the caller then sees the expected output, inout,
ref and const ref. The constructors, the first subroutines of the design, take an event where the
virtual method has its output: the number of a virtual method, taken for that
of a subroutine, names one of them, and an event is kept in another way.
"""

import argparse
import sys
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / "tests" / "suite" / "proc"
PREFIX = "method_transfer_"
VERSION = 1

# (name, the declaration of T, the statements that make va and vb)
TYPES = [
    ("int", "typedef int T;", "va = 5; vb = -7;"),
    ("byte", "typedef byte T;", "va = 8'sh85; vb = 8'sh11;"),
    ("longint", "typedef longint T;", "va = 64'sh7000_0005_0000_0009; vb = -3;"),
    ("logic", "typedef logic [6:0] T;", "va = 7'b10x_01z1; vb = 7'b0;"),
    ("wide", "typedef logic [99:0] T;", "va = {4'bz01x, 96'h1}; vb = {100{1'b1}};"),
    ("enum", "typedef enum {RED, GREEN, BLUE} T;", "va = GREEN; vb = BLUE;"),
    ("packed", "typedef struct packed { logic [3:0] a; bit [2:0] b; } T;",
     "va = '{4'bx, 3'd2}; vb = '{4'd3, 3'd5};"),
    ("real", "typedef real T;", "va = 1.5; vb = -0.25;"),
    ("shortreal", "typedef shortreal T;", "va = 1.5; vb = -0.25;"),
    ("string", "typedef string T;", 'va = "left"; vb = "";'),
    ("event", "typedef event T;", ""),
    ("class", "typedef token T;", "va = new; vb = null;"),
    ("virtual_interface", "typedef virtual bus T;", "va = bus_a; vb = bus_b;"),
    ("queue", "typedef int T[$];", "va = '{1, 2, 3}; vb = '{};"),
    ("dynamic", "typedef int T[];", "va = '{4, 5}; vb = '{6};"),
    ("fixed", "typedef int T[2];", "va = '{7, 8}; vb = '{9, 10};"),
    ("struct", "typedef struct { int n; string s; } T;", "va = '{3, \"x\"}; vb = '{4, \"y\"};"),
]
CALLERS = [("initial", "an initial procedure with static variables"),
           ("method", "a method with automatic variables")]
FORMALS = "input T a, output T b, inout T c, ref T d, const ref T e"
SEES = "{a === va, c === vb, d === va, e === vb}"
WAYS = ["virtual", "inputs", "method", "super", "static", "function", "constructor", "task"]


def body(result):
    return [f"      {result} = {SEES};", "      b = va; c = va; d = vb;"]


def program(declaration, values, caller):
    # A real is compared with ==, as === needs integral operands (11.3.1).
    lines = ["interface bus;", "  int n;", "endinterface", "", "module top;",
             "  bus bus_a();", "  bus bus_b();",
             "  class token;", "  endclass",
             f"  {declaration}", "  T va, vb;",
             f"  function automatic bit [3:0] outside({FORMALS});", *body("outside"),
             "  endfunction",
             "  class base;", "    bit [3:0] seen;",
             "    function new(input T a, event p, input T c, ref T d, const ref T e);",
             f"      seen = {SEES};", "      d = vb;", "    endfunction",
             f"    virtual function bit [3:0] v({FORMALS});", "      return 0;", "    endfunction",
             "    virtual function bit [3:0] only(T a, T c, T d, T e);", "      return 0;",
             "    endfunction",
             f"    function bit [3:0] m({FORMALS});", *body("m"), "    endfunction",
             f"    virtual task t({FORMALS}, output bit [3:0] r);", "      r = 0;", "    endtask",
             "  endclass",
             "  class derived extends base;",
             "    function new(input T a, event p, input T c, ref T d, const ref T e);",
             "      super.new(a, p, c, d, e);", "    endfunction",
             f"    virtual function bit [3:0] v({FORMALS});", *body("v"), "    endfunction",
             "    virtual function bit [3:0] only(T a, T c, T d, T e);", f"      return {SEES};",
             "    endfunction",
             f"    function bit [3:0] up({FORMALS});", "      return super.m(a, b, c, d, e);",
             "    endfunction",
             f"    static function bit [3:0] s({FORMALS});", *body("s"), "    endfunction",
             f"    virtual task t({FORMALS}, output bit [3:0] r);", "      #1;", *body("r"),
             "    endtask",
             "  endclass",
             "  class runner;", "    static function void show(string way, bit [3:0] seen, after);",
             "      $display(\"%s %b %b\", way, seen, after);", "    endfunction",
             "  endclass"]
    actuals = "x, y, z, u, w"
    start = "x = va; y = vb; z = vb; u = va; w = vb;"
    after = "{y === va, z === va, u === vb, w === vb}"
    steps = [values, start, "h = made(x, z, u, w);",
             'runner::show("constructor", h.seen, {y === vb, z === vb, u === vb, w === vb});']
    calls = [("virtual", f"h.v({actuals})"), ("method", f"h.m({actuals})"),
             ("super", f"k.up({actuals})"), ("static", f"derived::s({actuals})"),
             ("function", f"outside({actuals})")]
    steps.append("$cast(k, h);")
    for way, call in calls:
        steps += [start, f"seen = {call};", f'runner::show("{way}", seen, {after});']
    steps += [start, "seen = h.only(x, z, u, w);",
              'runner::show("inputs", seen, {x === va, z === vb, u === va, w === vb});',
              start, f"h.t({actuals}, seen);", f'runner::show("task", seen, {after});']
    variables = ["base h;", "derived k;", "T x, y, z, u, w;", "bit [3:0] seen;"]
    lines += ["  function automatic base made(input T a, input T c, ref T d, const ref T e);",
              "    event p;", "    derived one = new(a, p, c, d, e);", "    return one;",
              "  endfunction"]
    if caller == "initial":
        lines += [f"  {v}" for v in variables]
        lines += ["  initial begin", *[f"    {s}" for s in steps if s], "  end"]
    else:
        lines += ["  class work;", "    function new(int n, event p); endfunction",
                  "    task run();", *[f"      {v}" for v in variables],
                  *[f"      {s}" for s in steps if s], "    endtask", "  endclass",
                  "  event p;", "  work it = new(0, p);", "  initial it.run();"]
    return lines + ["endmodule"]


def case(kind, caller):
    name, declaration, values = kind
    where, described = caller
    lines = program(declaration, values, where)
    if name in ("real", "shortreal", "string", "event", "class", "virtual_interface"):
        lines = [line.replace("===", "==") for line in lines]
    order = ["constructor", "virtual", "method", "super", "static", "function", "inputs", "task"]
    assert sorted(order) == sorted(WAYS)
    test = f"{PREFIX}{name}_{where}"
    header = ["/*", f":name: {test}",
              f":description: arguments of type {name} of methods called from {described}",
              ":tags: proc class function", ":type: simulation",
              ":lrm: 1800-2023 8.7 8.15 8.20 13.5.1 13.5.2", ":oracle: spec", ":spec_check: ai",
              f":fourstate: {'yes' if name in ('logic', 'wide', 'packed') else 'no'}",
              ":nondeterministic: no",
              f":generator: gen_method_transfer_matrix.py@{VERSION}", ":top_module: top",
              f":expected_stdout: @{test}.expected", "*/",
              "// Generated by tools/gen_method_transfer_matrix.py; change the generator, "
              "not this file.", "`timescale 1ns/1ns"]
    yield f"{test}.sv", "\n".join(header + lines) + "\n"
    yield f"{test}.expected", "".join(f"{way} 1111 1111\n" for way in order)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--check", action="store_true")
    check = parser.parse_args().check
    files = dict(f for kind in TYPES for caller in CALLERS for f in case(kind, caller))
    known = {p.name for p in OUT.glob(PREFIX + "*")}
    wrong = sorted(known - files.keys())
    for name, text in files.items():
        path = OUT / name
        if path.exists() and path.read_text(encoding="utf-8") == text:
            continue
        if check:
            wrong.append(name)
        else:
            path.write_text(text, encoding="utf-8")
    if not wrong:
        return 0
    print("gen_method_transfer_matrix: these differ from what the generator writes: "
          + ", ".join(wrong) + "; run tools/gen_method_transfer_matrix.py", file=sys.stderr)
    return 1


if __name__ == "__main__":
    sys.exit(main())
