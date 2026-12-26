#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix test of implicit sensitivities to two-state parts of
four-state values of TEST_SUITE.md ("Mechanism matrix") in
tests/suite/sched/.

  tools/gen_two_state_sensitivity_matrix.py           # writes the files
  tools/gen_two_state_sensitivity_matrix.py --check   # exit 1 if a file differs

A packed structure with a member of four states is a value of four states as
a whole, and a member of two states is converted when it is read: its x and
z bits read as 0 (7.2.1). The implicit sensitivity of always_comb and
always_latch has the longest static prefix of each expression that is read
(9.2.2.2.1), so that x becoming 0 in the structure is no change of such a
member. That of always @* has the variable itself (9.4.2.2), a value of four
states, so that every change of its bits wakes it.

The axes: the part (a member, a bit of one, an integer type, an enumeration,
a structure in the structure, a member behind an index, one of a net, of an
element of an array, of a union and of a structure wider than 64 bits, one
beside a read of the whole structure, and one of four states as the
control); the reader (always_comb, always_latch, a function that always_comb
calls, one that this function calls, always_comb in an instance, and
always @*). A step gives the whole structure other bits and prints for each
part how often every reader ran: one digit for each reader.

The expected outputs follow from the rules above, computed below. A
person checks them once for all the tests made from them (TEST_SUITE.md,
"Sampling by people").
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / "tests" / "suite" / "sched"
NAME = "two_state_sensitivity_matrix"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

# (name, what is read, its bits in the four that a step gives, whether it has
# two states)
PARTS = [
    ("member", "p.b", "3210", True),
    ("bit", "p.b[1]", "1", True),
    ("integer", "i.b", "3210", True),
    ("enum", "e.b", "10", True),
    ("inner", "n.in.b", "3210", True),
    ("whole_inner", "n.in", "3210", True),
    ("element", "a[1].b", "3210", True),
    ("packed_element", "k[2].b", "3210", True),
    ("net", "w.b", "3210", True),
    ("union", "u.s.b", "3210", True),
    ("wide", "h.b", "3210", True),
    ("beside_whole", "{p, p.b}", "3210", False),
    ("four_state", "f.b", "3210", False),
]
READERS = ["comb", "latch", "function", "nested", "instance", "star"]
# What the bits of the part become, from x at the start.
STEPS = ["0000", "0001", "000x", "zzzz", "0010", "x0z0", "1111", "1x1x", "1010", "z110", "0111",
         "x11z", "xxxx", "0xx1", "zzz1", "0000"]


def reader(kind, k, expr):
    run = f"cnt[{k}]++;"
    if kind == "comb":
        return [f"  always_comb begin out[{k}] = 5'({expr}); {run} end"]
    if kind == "latch":
        return [f"  always_latch begin out[{k}] = 5'({expr}); {run} end"]
    if kind == "star":
        # always @* waits for what it writes too, so that each has a counter.
        return [f"  int s{k};", f"  assign cnt[{k}] = s{k};",
                f"  always @* begin out[{k}] = 5'({expr}); s{k}++; end"]
    if kind == "function":
        return [f"  function automatic logic [4:0] f{k}(); return 5'({expr}); endfunction",
                f"  always_comb begin out[{k}] = f{k}(); {run} end"]
    if kind == "nested":
        return [f"  function automatic logic [4:0] g{k}(); return 5'({expr}); endfunction",
                f"  function automatic logic [4:0] f{k}(); return g{k}(); endfunction",
                f"  always_comb begin out[{k}] = f{k}(); {run} end"]
    # The variables of the instance above.
    return [f"  if (1) begin : g{k}",
            f"    always_comb begin out[{k}] = 5'(top.{expr}); {run} end", "  end"]


def files():
    readers, k = [], 0
    for name, expr, _, _ in PARTS:
        for kind in READERS:
            if kind == "instance" and name == "beside_whole":
                expr = "{top.p, top.p.b}"
                readers += [f"  if (1) begin : g{k}",
                            f"    always_comb begin out[{k}] = 5'({expr}); cnt[{k}]++; end",
                            "  end"]
                expr = "{p, p.b}"
            else:
                readers += reader(kind, k, expr)
            k += 1
    each = len(READERS)
    decl = [
        "  typedef struct packed { logic a; bit [3:0] b; logic c; } part_t;",
        "  typedef struct packed { logic a; byte b; } integer_t;",
        "  typedef struct packed { logic a; enum bit [1:0] { A, B, C, D } b; } enum_t;",
        "  typedef struct packed { logic a; struct packed { bit [3:0] b; } in; } nested_t;",
        "  typedef union packed { logic [5:0] all; part_t s; } union_t;",
        "  typedef struct packed { logic [99:0] a; bit [3:0] b; logic [61:0] c; } wide_t;",
        "  typedef struct packed { logic a; logic [3:0] b; } four_t;",
        "  part_t p, a [2:0];",
        "  integer_t i;",
        "  enum_t e;",
        "  nested_t n;",
        "  part_t [3:1] k;",
        "  wire part_t w;",
        "  assign w = p;",
        "  union_t u;",
        "  wide_t h;",
        "  four_t f;",
        # Only the readers write their counters (9.2.2.2), so that a step takes
        # differences.
        f"  int cnt[0:{each * len(PARTS) - 1}], last[0:{each * len(PARTS) - 1}];",
        f"  logic [4:0] out[0:{each * len(PARTS) - 1}];",
        "  task automatic step(int number, logic [3:0] v);",
        "    #10 last = cnt;",
        "    #2 p = {1'bx, v, 1'bx};",
        "    a[1] = {1'bx, v, 1'bx};",
        "    k[2] = {1'bx, v, 1'bx};",
        "    i = {1'bx, 4'b0, v};",
        "    e = {1'bx, v[1:0]};",
        "    n = {1'bx, v};",
        "    u = {1'bx, v, 1'bx};",
        "    h = {100'bx, v, 62'bx};",
        "    f = {1'bx, v};",
        "    #2;",
    ]
    for index, (name, _, _, _) in enumerate(PARTS):
        decl.append(f'    $write("%0d {name} ", number);')
        decl.append(f"    for (int j = 0; j < {each}; j++) $write(\"%0d\", cnt[{index * each} + j]"
                    f" - last[{index * each} + j]);")
        decl.append("    $display;")
    decl.append("  endtask")
    lines, exp = [], []
    held = "xxxx"
    for number, bits in enumerate(STEPS):
        lines.append(f"    step({number}, 4'b{bits});")
        for name, _, taken, two in PARTS:
            old, new = ("".join(v[3 - int(b)] for b in taken) for v in (held, bits))
            if name == "integer" and number == 0:
                stored = True  # The upper bits of the byte leave x too.
            else:
                # The variable, of which a step changes the bits that it takes.
                whole = {"bit": "3210"}.get(name, taken)
                stored = any(held[3 - int(b)] != bits[3 - int(b)] for b in whole)
            read = old != new
            if two:
                read = [b == "1" for b in old] != [b == "1" for b in new]
            exp.append(f"{number} {name} {int(read)}{int(read)}{int(read)}{int(read)}{int(read)}"
                       f"{int(stored)}")
        held = bits
    head = [
        "/*",
        f":name: {NAME}",
        ":description: implicit sensitivities to parts of two states in packed structures of "
        "four: x and z of the structure read as 0 there, so that x becoming 0 does not run "
        "always_comb, always_latch or what calls a function that reads them, and runs always @*",
        ":tags: sched",
        ":type: simulation",
        ":lrm: 1800-2023 7.2.1, 9.2.2.2.1, 9.4.2.2",
        ":oracle: spec",
        ":spec_check: ai",
        ":fourstate: yes",
        ":nondeterministic: no",
        f":generator: gen_two_state_sensitivity_matrix.py@{VERSION}",
        ":top_module: top",
        f":expected_stdout: @{NAME}.expected",
        "*/",
        "// Generated by tools/gen_two_state_sensitivity_matrix.py; change the generator, not "
        "this file.",
        "`timescale 1ns/1ns",
        "module top;",
    ]
    sv = head + decl + readers + ["  initial begin"] + lines + ["    $finish;", "  end",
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
                print(f"gen_two_state_sensitivity_matrix: "
                      f"{path.relative_to(OUT.parent.parent.parent)} is out of date; run "
                      "tools/gen_two_state_sensitivity_matrix.py", file=sys.stderr)
                bad += 1
        else:
            path.write_text(text, encoding="utf-8")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
