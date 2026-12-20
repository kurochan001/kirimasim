#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix tests of writes through virtual methods in
always_comb, always_latch and always_ff (TEST_SUITE.md, "Mechanism matrix")
in tests/suite/proc/.

  tools/gen_virtual_writer_matrix.py           # writes the files
  tools/gen_virtual_writer_matrix.py --check   # exit 1 if a file differs

The rules (1800-2023 8.20, 9.2.2.2, 9.2.2.2.1, 9.2.2.4; SCHEDULER_SPEC.md 6.3
and 6.4, #327): no other process writes a variable on the left side of these
procedures. Which override a call of a virtual method runs depends on the
object that the handle holds when it runs, so a process that writes what only
another override writes breaks no rule. A variable that the block reads by
its name is in the sensitivity of always_comb and always_latch, also when an
override writes it.

One file for each procedure and each way the other process writes (OTHERS).
In it one module for each call (CALLS) x whether the block reads by its name
the variable of the other override. Each module takes these steps and prints
both variables after each, and what the block has read:

1. the block calls the method of the base class, which writes a + 1 to p, and
   the other process writes 7 to q;
2. the handle changes to an object of the derived class and a changes: the
   block writes to q;
3. the other process writes 3 to q: an ordinary write, which wakes a block
   that reads q by its name, and the block writes its own value again;
4. the handle changes back.

The model in steps() gives the expected output.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SUITE = ROOT / "tests" / "suite" / "proc"
PREFIX = "virtual_writer_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

PROCEDURES = {"comb": "always_comb begin {body} end",
              "latch": "always_latch if (on) begin {body} end",
              "ff": "always_ff @(posedge clk) begin {body} end"}

# name: the declarations, the call that writes X, and how the handle changes
# to the object {o}.
CALLS = {"handle": ("base h = one;", "h.put(X);", "h = {o};"),
         "element": ("base h[2] = '{two, one};", "h[1].put(X);", "h[1] = {o};"),
         "property": ("user u = new(one);", "u.h.put(X);", "u.h = {o};"),
         "abstract class": ("root h = one;", "h.put(X);", "h = {o};"),
         "method of the same object": ("base h = one;", "h.pass(X);", "h = {o};"),
         "method of another object": ("user u = new(one);", "u.go(X);", "u.h = {o};"),
         "function": ("base h = one; function automatic void f(int v); h.put(v); endfunction",
                      "f(X);", "h = {o};"),
         "function that returns a value": ("base h = one;", "r = h.put_and_get(X);", "h = {o};"),
         "nonblocking": ("base h = one;", "h.put_later(X);", "h = {o};")}

# name: what the other process is, its declarations, and the statement that
# makes it write N to q.
OTHERS = {"name": ("names the variable", "", "q = N;"),
          "method": ("calls the method of an object of the derived class", "", "two.put(N);"),
          "function": ("calls a function", "function void low(int n); q = n; endfunction",
                       "low(N);"),
          "task": ("calls a task", "task low(int n); q = n; endtask", "low(N);"),
          "comb": ("is an always_comb", "always_comb q = c;", "c = N;")}

# A class for each variable, with the same methods. The derived class
# inherits pass().
CLASSES = ["  virtual class root;", "    pure virtual function void put(int v);", "  endclass",
           "  class base extends root;",
           "    virtual function void put(int v); p = v; endfunction",
           "    virtual function void put_later(int v); p <= v; endfunction",
           "    virtual function int put_and_get(int v); p = v; return v; endfunction",
           "    function void pass(int v); put(v); endfunction", "  endclass",
           "  class derived extends base;",
           "    virtual function void put(int v); q = v; endfunction",
           "    virtual function void put_later(int v); q <= v; endfunction",
           "    virtual function int put_and_get(int v); q = v; return v; endfunction",
           "  endclass",
           "  class user;", "    base h;", "    function new(base x); h = x; endfunction",
           "    function void go(int v); h.put(v); endfunction", "  endclass"]


def steps(named):
    """p, q and what the block has read, after each step."""
    return [f"{p} {q}" + (f" {q}" if named else "")
            for p, q in ((5, 7), (5, 9), (5, 9 if named else 3), (11, 9 if named else 3))]


def module(name, procedure, other, call, named):
    declared, write, change = CALLS[call]
    _, items, act = OTHERS[other]
    body = write.replace("X", "a + 1") + (" seen = q;" if named else "")
    clock = " #1 clk = 1; #1 clk = 0;" if procedure == "ff" else ""
    label = call + (", named" if named else "")
    show = f'#1 $display("%0d %0d{" %0d" if named else ""}", p, q{", seen" if named else ""});'
    lines = [f"module {name}(input bit go);", "  int p, q, a, c, r, seen;", "  bit clk, on = 1;",
             *CLASSES, "  base one = new;", "  derived two = new;", f"  {declared}"]
    if items:
        lines.append("  " + items)
    lines += ["  " + PROCEDURES[procedure].format(body=body),
              "  initial begin", "    wait (go);", f'    $display("{label}");',
              f"    a = 4; {act.replace('N', '7')}{clock} {show}",
              f"    {change.format(o='two')} a = 8;{clock} {show}",
              f"    {act.replace('N', '3')} {show}",
              f"    {change.format(o='one')} a = 10;{clock} {show}", "  end", "endmodule"]
    return lines, [label, *steps(named)]


def design(procedure, other):
    modules, places, expected = [], [], []
    for call in CALLS:
        for named in (False, True) if procedure != "ff" else (False,):
            k = len(places)
            lines, out = module(f"m{k}", procedure, other, call, named)
            modules += lines
            places.append(f"  m{k} u{k}(go[{k}]);")
            expected += out
    top = ["module top;", f"  bit [{len(places) - 1}:0] go;", *places,
           f"  initial for (int i = 0; i < {len(places)}; i++) begin go[i] = 1; #20; end",
           "endmodule"]
    return modules + top, expected


def files():
    out = {}
    for procedure in PROCEDURES:
        for other, (what, _, _) in OTHERS.items():
            lines, expected = design(procedure, other)
            name = f"{PREFIX}{procedure}_{other}"
            header = ["/*", f":name: {name}",
                      f":description: always_{procedure} calls a virtual method, and another "
                      f"process, which {what}, writes what only an override writes",
                      ":tags: proc class", ":type: simulation",
                      ":lrm: 1800-2023 8.20 9.2.2.2 9.2.2.2.1 9.2.2.4", ":issue: 327",
                      ":oracle: spec", ":spec_check: ai", ":fourstate: no",
                      ":nondeterministic: no",
                      f":generator: gen_virtual_writer_matrix.py@{VERSION}", ":top_module: top",
                      f":expected_stdout: @{name}.expected", "*/",
                      "// Generated by tools/gen_virtual_writer_matrix.py; change the generator, "
                      "not this file."]
            out[f"{name}.sv"] = "\n".join(header + lines) + "\n"
            out[f"{name}.expected"] = "\n".join(expected) + "\n"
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
