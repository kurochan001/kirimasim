#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Accesses through a virtual interface over its binding table, the empty
table included (IEEE 1800-2023 25.9; SIR_SPEC 3.2.3; TEST_SUITE.md).

  tools/gen_virtual_interface_table_matrix.py           # writes the files
  tools/gen_virtual_interface_table_matrix.py --check   # exit 1 if a file differs

The rules: a virtual interface variable that was never assigned is null
(25.9; VALUE_SEMANTICS.md 1.4). An access through a handle goes to the
instance the handle holds when the access starts, and an access through
null is the positioned fatal error of SIR_SPEC 3.2.3, which front lowers
as a branch over the binding table of the interface's type with one arm
per instance. The table may be empty: an interface that a package's class
names need not have an instance in the design. Code that is not executed
is no error, however many instances the table holds; an access through
null that is executed is the same error with or without instances:
standard error gets `<file>:<line>: fatal: null virtual interface
[<scope> @ <time>]` at the access (SYSTEM_TASKS.md 10.1), and the run ends
with exit code 1 (CLI.md 5), as with instances before.

The matrix: where the access is (a module's initial procedure, a fork
branch in it, a task and a function of a package's class, a virtual task
reached through a base-class handle) x the access (read, blocking write,
nonblocking write, `@(posedge h.clk)`, `@(h.clk)`, `wait (h.rdy)`, a read
after a delay, a call of the
interface's task, or of its function in a function, and the interface's
clocking block: wait for its event and drive a clockvar, or only drive in
a function) x the instances of the interface and whether the access runs:
no instance (not executed; executed with the handle null), one (not
executed; executed with the handle null; executed with the handle on it)
and two (executed with the handle on the second). The generator computes
each expected output from those rules; no other simulator's output is
used. All are simulation tests in tests/suite/hier/.

The clock rises at 5, 15, ...; `rdy` rises at 7; the run ends at 40.
"""
import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "hier"
PREFIX = "virtual_interface_table_"
PLACES = ("initial", "fork", "task", "function", "virtual")
ACCESSES = ("read", "write", "nba", "edge", "wait", "call", "clocking", "change", "delayed")
# Accesses with timing controls, which a function cannot hold (13.4).
# The accesses added for the shapes of issue 202; the others came with 226.
ISSUES = {"change": 202, "delayed": 202}
TIMED = ("edge", "wait", "change", "delayed")
# (instances, run): none = no instance; never = the access is lowered but
# not executed; null = executed with the handle null; bound = executed
# with the handle on instance b.
CELLS = (("none", "never"), ("none", "null"), ("one", "never"), ("one", "null"),
         ("one", "bound"), ("two", "bound"))
CLAUSES = {"read": "", "write": "", "nba": " 10.4.2", "edge": " 9.4.2", "wait": " 9.4.3",
           "call": " 25.7", "clocking": " 14.16", "change": " 9.4.2", "delayed": " 9.4.1"}
DESCRIPTIONS = {
    "never": "An access through a virtual interface lowers whether or not the interface has "
             "instances, and is no error when it does not run",
    "null": "An access through a null virtual interface is the fatal error at the access, "
            "with or without instances of the interface",
    "bound": "An access through a virtual interface reaches the instance the handle holds",
}

INTERFACE = """interface ifc(input logic clk);
  logic [7:0] x = 9;
  logic rdy = 0;
  logic [7:0] o = 0;
  clocking cb @(posedge clk);
    output o;
  endclocking
  initial #7 rdy = 1;
  always @(o) $display("%0t %m o=%h", $time, o);
  function automatic logic [7:0] get();
    return x;
  endfunction
  task automatic pulse();
    @(posedge clk);
  endtask
endinterface"""


def access(kind, function):
    """The statement of one access through handle h (one line), the
    statements the initial procedure runs after the place returns when the
    handle is on b, and the lines the place, the return and those print:
    (statement, check, printed while the access runs, time of the return,
    printed after the return)."""
    if kind == "read":
        return '$display("read %0d", h.x);', "", ["read 9"], 0, []
    if kind == "write":
        return "h.x = 8'd42;", '$display("x %0d", b.x);', [], 0, ["x 42"]
    if kind == "nba":
        # The update is in the NBA region: not yet seen when the place
        # returns, seen a time step later (10.4.2).
        return ("h.x <= 8'd42;", '$display("x %0d", b.x); #1 $display("x %0d", b.x);', [], 0,
                ["x 9", "x 42"])
    if kind == "edge":
        return '@(posedge h.clk); $display("edge %0t", $time);', "", ["edge 5"], 5, []
    if kind == "wait":
        return 'wait (h.rdy); $display("wait %0t", $time);', "", ["wait 7"], 7, []
    if kind == "change":
        # clk is 0 from its declaration and first changes at 5.
        return '@(h.clk); $display("change %0t", $time);', "", ["change 5"], 5, []
    if kind == "delayed":
        return '#1 $display("read %0d", h.x);', "", ["read 9"], 1, []
    if kind == "call":
        if function:
            return '$display("call %0d", h.get());', "", ["call 9"], 0, []
        return 'h.pulse(); $display("call %0t", $time);', "", ["call 5"], 5, []
    if kind == "clocking":
        # The drive after the block's event matures in that time step's
        # Re-NBA region; a drive at time 0, before any event, at the first
        # event (14.16; SCHEDULER_SPEC "Approved clocking blocks").
        # instance b prints the change after the place has returned.
        if function:
            return "h.cb.o <= 8'h5a;", "", [], 0, ["5 top.b o=5a"]
        return "@(h.cb); h.cb.o <= 8'h5a;", "", [], 5, ["5 top.b o=5a"]
    raise ValueError(kind)


def design(place, kind, instances, run):
    """The source lines after the header, the expected standard output and
    the statement whose line the fatal error names."""
    function = place == "function"
    statement, check, during, returned, after = access(kind, function)
    lines = ["`timescale 1ns/1ns", INTERFACE]
    if place in ("task", "function", "virtual"):
        lines.append("package pkg;")
        if place == "virtual":
            lines += ["  virtual class Base;", "    pure virtual task run();", "  endclass",
                      "  class C extends Base;"]
        else:
            lines.append("  class C;")
        lines.append("    virtual ifc h;")
        header = {"task": "task run();", "function": "function void run();",
                  "virtual": "virtual task run();"}[place]
        lines += [f"    {header}", f"      {statement}",
                  "    endfunction" if function else "    endtask", "  endclass",
                  "endpackage"]
    lines += ["module top;", "  logic clk = 0;", "  always #5 clk = ~clk;"]
    if instances == "two":
        lines.append("  ifc a(clk);")
    if instances in ("one", "two"):
        lines.append("  ifc b(clk);")
    if place in ("initial", "fork"):
        lines.append("  virtual ifc h;")
        handle = "h"
        if place == "initial":
            invoke = ["begin", f"      {statement}", "    end"] if run == "never" else [statement]
        else:
            invoke = ["fork", "      begin", f"        {statement}", "      end", "    join"]
    else:
        lines += ["  import pkg::*;", "  C o = new;"]
        handle = "o.h"
        if place == "virtual":
            lines.append("  Base p;")
            invoke = ["p.run();"]
        else:
            invoke = ["o.run();"]
    lines += ["  initial begin", '    $display("start");']
    if place == "virtual":
        lines.append("    p = o;")
    if run == "bound":
        lines.append(f"    {handle} = b;")
    if run == "never":
        invoke[0] = f"if ($time > 100) {invoke[0]}"
    lines += [f"    {item}" for item in invoke]
    lines.append('    $display("returned %0t", $time);')
    if run == "bound" and check:
        lines.append(f"    {check}")
    lines += ["  end", "  initial #40 $finish;", "endmodule"]
    if run == "never":
        expected = ["start", "returned 0"]
    elif run == "null":
        expected = ["start"]
    else:
        expected = ["start"] + during + [f"returned {returned}"] + after
    return lines, expected, statement


def header(name, kind, run):
    lines = ["/*", f":name: {name}", f":description: {DESCRIPTIONS[run]}",
             ":tags: hier interface virtual-interface", ":type: simulation",
             f":lrm: 1800-2023 25.9{CLAUSES[kind]}", ":oracle: spec", ":spec_check: ai",
             ":fourstate: yes", ":nondeterministic: no",
             ":generator: gen_virtual_interface_table_matrix.py@1",
             f":issue: {ISSUES.get(kind, 226)}",
             ":top_module: top", f":expected_stdout: @{name}.expected"]
    if run == "null":
        lines += [":expected_exit: 1", f":expected_stderr: @{name}.stderr"]
    lines += [":timeout: 15", "*/",
              "// Generated by tools/gen_virtual_interface_table_matrix.py; change the "
              "generator, not this file."]
    return lines


def scope(place):
    """The scope that a message from the access names (SYSTEM_TASKS.md
    10.1): the module's instance, or the class method."""
    return "top" if place in ("initial", "fork") else "pkg::C::run"


def files():
    out = {}
    for place in PLACES:
        for kind in ACCESSES:
            if place == "function" and kind in TIMED:
                continue
            for instances, run in CELLS:
                name = f"{PREFIX}{instances}_{place}_{kind}_{run}"
                body, expected, statement = design(place, kind, instances, run)
                text = "\n".join(header(name, kind, run) + body) + "\n"
                out[f"{name}.sv"] = text
                out[f"{name}.expected"] = "\n".join(expected) + "\n"
                if run == "null":
                    # The handle is evaluated when the access starts: at 0, or
                    # after the delay of the delayed read.
                    start = 1 if kind == "delayed" else 0
                    line = 1 + text.splitlines().index(next(
                        t for t in text.splitlines() if t.strip() == statement))
                    out[f"{name}.stderr"] = (f"{name}.sv:{line}: fatal: null virtual interface "
                                             f"[{scope(place)} @ {start}ns]\n")
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    wanted = files()
    present = {p.name for p in OUT.glob(PREFIX + "*")} if OUT.exists() else set()
    stale = []
    for name, text in wanted.items():
        path = OUT / name
        if not path.exists() or path.read_text() != text:
            stale.append(path)
            if not args.check:
                path.write_text(text)
    for name in sorted(present - set(wanted)):
        stale.append(OUT / name)
        if not args.check:
            (OUT / name).unlink()
    if args.check and stale:
        for path in stale:
            print(f"out of date: {path.relative_to(ROOT)}", file=sys.stderr)
        return 1
    designs = sum(1 for name in wanted if name.endswith(".sv"))
    print(f"virtual interface table matrix: {designs} designs")
    return 0


if __name__ == "__main__":
    sys.exit(main())
