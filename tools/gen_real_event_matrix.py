#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix test of event controls on expressions of type real
and shortreal of TEST_SUITE.md ("Mechanism matrix") in tests/suite/sched/.

  tools/gen_real_event_matrix.py           # writes the files
  tools/gen_real_event_matrix.py --check   # exit 1 if a file differs from what it would write

An event control wakes when the value of its expression changes (9.4.2), and
not when an operand changes and the value does not. Two real values are the
same when their bits are (SCHEDULER_SPEC.md 9.5), so that -0.0 is a change
from 0.0.

The axes: the expression (a variable, a member, an element, a property, a
net's driver in an operation, arithmetic of reals, of shortreals and with
integers, a conditional operator, a conversion and a function); the container
(an always procedure, a forever loop in an initial procedure, in an automatic
task and in a fork branch); and with and without `iff`. A step gives the
operands a value and prints for each expression how often every waiter woke.

The expected outputs follow from the rules above, computed below. A
person checks them once for all the tests made from them (TEST_SUITE.md,
"Sampling by people").
"""

from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / "tests" / "suite" / "sched"
NAME = "real_event_matrix"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1


def short(x):
    return struct.unpack("f", struct.pack("f", x))[0]


# (name, what is waited on, its value when the step gives v)
EXPRESSIONS = [
    ("variable", "r", lambda v: v),
    ("shortreal", "s", short),
    ("member", "m.r", lambda v: v),
    ("element", "a[1]", lambda v: v),
    ("property", "o.r", lambda v: v),
    ("doubled", "r * 2.0", lambda v: v * 2.0),
    ("negated", "-r", lambda v: -v),
    ("sum", "r + 1.0e16", lambda v: v + 1.0e16),
    ("shortreal_sum", "s + shortreal'(1.0)", lambda v: short(short(v) + 1.0)),
    ("mixed", "s + r", lambda v: short(v) + v),
    ("integer_sum", "n + 0.5", lambda v: int(v) + 0.5),
    ("net", "w / 4.0", lambda v: int(v) / 4.0),
    ("conditional", "r > 1.0 ? 1.5 : 2.5", lambda v: 1.5 if v > 1.0 else 2.5),
    ("conversion", "real'(n)", lambda v: float(int(v))),
    ("function", "half(r)", lambda v: v / 2.0),
    ("member_sum", "m.r + a[1]", lambda v: v + v),
]
CONTAINERS = ["always", "initial", "task", "fork"]
# With iff, a waiter wakes only while `go` is 1: in the steps of odd number.
GUARDS = ["", " iff go"]
STEPS = [1.0, 1.0, 1.25, 2.5, 2.75, 2.75, -0.5, 0.0, -0.0, 0.0, 1.0e-50, 1.0e10, 1.0000000001,
         1.0, 100.0, -100.0]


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


def bits(x):
    return struct.pack("d", x)


def files():
    waiters, k = [], 0
    for _, expr, _ in EXPRESSIONS:
        for guard in GUARDS:
            for cont in CONTAINERS:
                waiters += waiter(cont, k, expr + guard)
                k += 1
    each = len(GUARDS) * len(CONTAINERS)
    decl = [
        "  class holder; real r; endclass",
        "  real r, a[2];",
        "  shortreal s;",
        "  struct { int n; real r; } m;",
        "  holder o = new;",
        "  int n;",
        "  wire signed [31:0] w = n;",
        "  bit go;",
        f"  int cnt[{k}];",
        "  function automatic real half(real x);",
        "    return x / 2.0;",
        "  endfunction",
        "  task automatic step(int number, real v);",
        "    #10 foreach (cnt[j]) cnt[j] = 0;",
        "    go = number % 2 == 1;",
        "    #2 r = v;",
        "    #2 s = shortreal'(v);",
        "    #2 m.r = v;",
        "    #2 a[1] = v;",
        "    #2 o.r = v;",
        "    #2 n = $rtoi(v);",
        "    #2;",
    ]
    for index, (name, _, _) in enumerate(EXPRESSIONS):
        decl.append(f'    $write("%0d {name} ", number);')
        decl.append(f'    for (int j = 0; j < {each}; j++) $write("%0d", cnt[{index * each} + j]);')
        decl.append("    $display;")
    decl.append("  endtask")
    lines, exp = [], []
    held = 0.0
    for number, value in enumerate(STEPS):
        lines.append(f"    step({number}, {value:.10f});" if abs(value) > 1e-9 or value == 0.0
                     else f"    step({number}, {value!r});")
        for name, _, of in EXPRESSIONS:
            # Two operands that change one after the other are two changes.
            between = []
            if name == "mixed":
                between = [short(held) + value]
            elif name == "member_sum":
                between = [value + held]
            seen, woken = of(held), 0
            for now in [*between, of(value)]:
                woken += bits(now) != bits(seen)
                seen = now
            exp.append(f"{number} {name} " + "".join(
                str(woken if not guard or number % 2 else 0) * len(CONTAINERS)
                for guard in GUARDS))
        held = value
    head = [
        "/*",
        f":name: {NAME}",
        ":description: event controls on real and shortreal expressions wake when the bits of "
        "the value change, and not when only an operand changes, in always, initial, automatic "
        "task and fork, with and without iff",
        ":tags: sched",
        ":type: simulation",
        ":lrm: 1800-2023 9.4.2, 9.4.2.3",
        ":oracle: spec",
        ":spec_check: ai",
        ":fourstate: yes",
        ":nondeterministic: no",
        f":generator: gen_real_event_matrix.py@{VERSION}",
        ":top_module: top",
        f":expected_stdout: @{NAME}.expected",
        "*/",
        "// Generated by tools/gen_real_event_matrix.py; change the generator, not this file.",
        "`timescale 1ns/1ns",
        "module top;",
    ]
    sv = head + decl + waiters + ["  initial begin"] + lines + ["    $finish;", "  end",
                                                              "endmodule", ""]
    return {f"{NAME}.sv": "\n".join(sv), f"{NAME}.expected": "\n".join(exp) + "\n"}


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--out", type=Path, default=OUT, help="another directory for the files")
    args = ap.parse_args()
    bad = 0
    for name, text in files().items():
        path = args.out / name
        if args.check:
            if not path.exists() or path.read_text(encoding="utf-8") != text:
                print(f"gen_real_event_matrix: {path.relative_to(OUT.parent.parent.parent)} "
                      "is out of date; run tools/gen_real_event_matrix.py", file=sys.stderr)
                bad += 1
        else:
            path.write_text(text, encoding="utf-8")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
