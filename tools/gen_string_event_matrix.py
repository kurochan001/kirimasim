#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix test of event controls on expressions of type string
of TEST_SUITE.md ("Mechanism matrix") in tests/suite/sched/.

  tools/gen_string_event_matrix.py           # writes the files
  tools/gen_string_event_matrix.py --check   # exit 1 if a file differs from what it would write

An event control wakes when the value of its expression changes (9.4.2), and
not when an operand changes and the value does not.

The axes: the expression (a variable, a member, an element of a fixed-size
array, a queue and an associative array, a property, concatenations, methods,
a conditional operator, a conversion, $sformatf and a function); the container
(an always procedure, a forever loop in an initial procedure, in an automatic
task and in a fork branch); and with and without `iff`. A step gives the
operands a value and prints for each expression how often every waiter woke.

The expected outputs follow from the rules above, computed below. A
person checks them once for all the tests made from them (TEST_SUITE.md,
"Sampling by people").
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / "tests" / "suite" / "sched"
NAME = "string_event_matrix"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

# (name, what is waited on, its value when the operands have the value x)
EXPRESSIONS = [
    ("variable", "s", lambda x: x),
    ("member", "m.s", lambda x: x),
    ("element", "a[1]", lambda x: x),
    ("queue", "q[0]", lambda x: x),
    ("associative", 'h["k"]', lambda x: x),
    ("property", "o.s", lambda x: x),
    ("concatenation", '{s, "a"}', lambda x: x + "a"),
    ("replication", "{2{s}}", lambda x: x + x),
    ("upper", "s.toupper()", lambda x: x.upper()),
    ("part", "s.substr(0, 0)", lambda x: x[:1]),
    ("conditional", 's == "a" ? "a" : "other"', lambda x: "a" if x == "a" else "other"),
    ("conversion", "string'(v)", lambda x: x[-1:]),
    ("format", '$sformatf("%0d", s.len())', lambda x: str(len(x))),
    ("function", "last(s)", lambda x: x[-1:]),
    ("two", "{s, o.s}", lambda x: x + x),
]
CONTAINERS = ["always", "initial", "task", "fork"]
# With iff, a waiter wakes only while `go` is 1: in the steps of odd number.
GUARDS = ["", " iff go"]
STEPS = ["a", "a", "A", "Ab", "ab", "ab", "b", "", "", "a", "a" * 70, "a" * 70 + "b", "b",
         "ab"]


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


def files():
    waiters, k = [], 0
    for _, expr, _ in EXPRESSIONS:
        for guard in GUARDS:
            for cont in CONTAINERS:
                waiters += waiter(cont, k, expr + guard)
                k += 1
    each = len(GUARDS) * len(CONTAINERS)
    decl = [
        "  class holder; string s; endclass",
        "  string s, a[2], q[$] = '{\"\"}, h[string] = '{\"k\": \"\"};",
        "  struct { int n; string s; } m;",
        "  holder o = new;",
        "  byte v;",
        "  bit go;",
        f"  int cnt[{k}];",
        "  function automatic string last(string x);",
        "    return x.substr(x.len() - 1, x.len() - 1);",
        "  endfunction",
        "  task automatic step(int number, string x);",
        "    #10 foreach (cnt[j]) cnt[j] = 0;",
        "    go = number % 2 == 1;",
        "    #2 s = x;",
        "    #2 m.s = x;",
        "    #2 a[1] = x;",
        "    #2 q[0] = x;",
        '    #2 h["k"] = x;',
        "    #2 o.s = x;",
        "    #2 v = x[x.len() - 1];",
        "    #2;",
    ]
    for index, (name, _, _) in enumerate(EXPRESSIONS):
        decl.append(f'    $write("%0d {name} ", number);')
        decl.append(f'    for (int j = 0; j < {each}; j++) $write("%0d", cnt[{index * each} + j]);')
        decl.append("    $display;")
    decl.append("  endtask")
    lines, exp = [], []
    held = ""
    for number, value in enumerate(STEPS):
        text = f'{{{{70{{"a"}}}}, "{value[70:]}"}}' if len(value) >= 70 else f'"{value}"'
        lines.append(f"    step({number}, {text});")
        for name, _, of in EXPRESSIONS:
            # Two operands that change one after the other are two changes.
            between = [value + held] if name == "two" else []
            seen, woken = of(held), 0
            for now in [*between, of(value)]:
                woken += now != seen
                seen = now
            exp.append(f"{number} {name} " + "".join(
                str(woken if not guard or number % 2 else 0) * len(CONTAINERS)
                for guard in GUARDS))
        held = value
    head = [
        "/*",
        f":name: {NAME}",
        ":description: event controls on expressions of type string wake when the value changes, "
        "and not when only an operand changes, in always, initial, automatic task and fork, with "
        "and without iff",
        ":tags: sched",
        ":type: simulation",
        ":lrm: 1800-2023 6.16, 9.4.2, 9.4.2.3",
        ":oracle: spec",
        ":spec_check: ai",
        ":fourstate: yes",
        ":nondeterministic: no",
        f":generator: gen_string_event_matrix.py@{VERSION}",
        ":top_module: top",
        f":expected_stdout: @{NAME}.expected",
        "*/",
        "// Generated by tools/gen_string_event_matrix.py; change the generator, not this file.",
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
                print(f"gen_string_event_matrix: {path.relative_to(OUT.parent.parent.parent)} "
                      "is out of date; run tools/gen_string_event_matrix.py", file=sys.stderr)
                bad += 1
        else:
            path.write_text(text, encoding="utf-8")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
