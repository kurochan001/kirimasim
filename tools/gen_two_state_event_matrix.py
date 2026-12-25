#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix test of event controls on two-state parts of
four-state values of TEST_SUITE.md ("Mechanism matrix") in
tests/suite/sched/.

  tools/gen_two_state_event_matrix.py           # writes the files
  tools/gen_two_state_event_matrix.py --check   # exit 1 if a file differs from what it would write

A packed structure with a member of four states is a value of four states as
a whole, and a member of two states is converted when it is read: its x and
z bits read as 0 (7.2.1). An event control follows the value of the
expression (9.4.2, SCHEDULER_SPEC.md 9.1), so that x becoming 0 in the
structure is no change of such a member, and no edge.

The axes: the part (a member, a bit of one, an integer type, an enumeration,
a structure in the structure, a member behind an index and one of a net);
the edge; the container (an always procedure, a forever loop in an initial
procedure, in an automatic task and in a fork branch). A step gives the
whole structure other bits and prints for each part how often every waiter
woke: one digit for each edge and container.

The expected outputs follow from the rules above, computed below. A
person checks them once for all the tests made from them (TEST_SUITE.md,
"Sampling by people").
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / "tests" / "suite" / "sched"
NAME = "two_state_event_matrix"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

# (name, what is waited on, its bits in the four that a step gives)
PARTS = [
    ("member", "p.b", "3210"),
    ("bit", "p.b[1]", "1"),
    ("integer", "i.b", "3210"),
    ("enum", "e.b", "10"),
    ("inner", "n.in.b", "3210"),
    ("whole_inner", "n.in", "3210"),
    ("element", "a[1].b", "3210"),
    ("packed_element", "k[2].b", "3210"),
    ("net", "w.b", "3210"),
]
EDGES = ["", "posedge ", "negedge ", "edge "]
CONTAINERS = ["always", "initial", "task", "fork"]
# What the bits of the part become, from x at the start.
STEPS = ["0000", "0001", "000x", "zzzz", "0010", "x0z0", "1111", "1x1x", "1010", "z110", "0111",
         "x11z", "xxxx", "0xx1", "zzz1", "0000"]


def waiter(cont, k, ctl):
    body = f"cnt[{k}]++;"
    if cont == "always":
        return [f"  always @({ctl}) {body}"]
    if cont == "initial":
        return [f"  initial forever @({ctl}) {body}"]
    if cont == "task":
        return [f"  task automatic t{k};\n    forever @({ctl}) {body}\n  endtask",
                f"  initial t{k}();"]
    return [f"  initial fork\n    forever @({ctl}) {body}\n  join_none"]


def woken(edge, old, new):
    """An edge is one of the least significant bit (9.4.2)."""
    if not edge:
        return int(old != new)
    rises, falls = (old[-1], new[-1]) == ("0", "1"), (old[-1], new[-1]) == ("1", "0")
    return int(rises and edge != "negedge " or falls and edge != "posedge ")


def files():
    waiters, k = [], 0
    for _, expr, _ in PARTS:
        for edge in EDGES:
            for cont in CONTAINERS:
                waiters += waiter(cont, k, edge + expr)
                k += 1
    each = len(EDGES) * len(CONTAINERS)
    decl = [
        "  typedef struct packed { logic a; bit [3:0] b; logic c; } part_t;",
        "  typedef struct packed { logic a; byte b; } integer_t;",
        "  typedef struct packed { logic a; enum bit [1:0] { A, B, C, D } b; } enum_t;",
        "  typedef struct packed { logic a; struct packed { bit [3:0] b; } in; } nested_t;",
        "  part_t p, a [2:0];",
        "  integer_t i;",
        "  enum_t e;",
        "  nested_t n;",
        "  part_t [3:1] k;",
        "  wire part_t w;",
        "  assign w = p;",
        f"  int cnt[0:{each * len(PARTS) - 1}];",
        "  task automatic step(int number, logic [3:0] v);",
        "    #10 foreach (cnt[j]) cnt[j] = 0;",
        "    #2 p = {1'b0, v, 1'b1};",
        "    a[1] = {1'b0, v, 1'b1};",
        "    a[2] = '1;",
        "    k[2] = {1'b0, v, 1'b1};",
        "    i = {1'b0, 4'b0, v};",
        "    e = {1'b0, v[1:0]};",
        "    n = {1'b0, v};",
        "    #2;",
    ]
    for index, (name, _, _) in enumerate(PARTS):
        decl.append(f'    $write("%0d {name} ", number);')
        decl.append(f"    for (int j = 0; j < {each}; j++) $write(\"%0d\", cnt[{index * each} + j]);")
        decl.append("    $display;")
    decl.append("  endtask")
    lines, exp = [], []
    held = "0000"  # x reads as 0.
    for number, bits in enumerate(STEPS):
        lines.append(f"    step({number}, 4'b{bits});")
        now = "".join("1" if b == "1" else "0" for b in bits)
        for name, _, taken in PARTS:
            old, new = ("".join(v[3 - int(b)] for b in taken) for v in (held, now))
            exp.append(f"{number} {name} " + "".join(
                str(woken(edge, old, new)) * len(CONTAINERS) for edge in EDGES))
        held = now
    head = [
        "/*",
        f":name: {NAME}",
        ":description: event controls on parts of two states in packed structures of four: "
        "x and z of the structure read as 0 there, so that x becoming 0 neither wakes nor is "
        "an edge, in always, initial, automatic task and fork",
        ":tags: sched",
        ":type: simulation",
        ":lrm: 1800-2023 7.2.1, 9.4.2",
        ":oracle: spec",
        ":spec_check: ai",
        ":fourstate: yes",
        ":nondeterministic: no",
        f":generator: gen_two_state_event_matrix.py@{VERSION}",
        ":top_module: top",
        f":expected_stdout: @{NAME}.expected",
        "*/",
        "// Generated by tools/gen_two_state_event_matrix.py; change the generator, not this file.",
        "`timescale 1ns/1ns",
        "module top;",
    ]
    sv = head + decl + waiters + ["  initial begin"] + lines + ["    $finish;", "  end",
                                                              "endmodule", ""]
    return {f"{NAME}.sv": "\n".join(sv), f"{NAME}.expected": "\n".join(exp) + "\n"}


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    bad = 0
    for name, text in files().items():
        path = OUT / name
        if args.check:
            if not path.exists() or path.read_text(encoding="utf-8") != text:
                print(f"gen_two_state_event_matrix: {path.relative_to(OUT.parent.parent.parent)} "
                      "is out of date; run tools/gen_two_state_event_matrix.py", file=sys.stderr)
                bad += 1
        else:
            path.write_text(text, encoding="utf-8")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
