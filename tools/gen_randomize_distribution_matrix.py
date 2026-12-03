#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the tests of the distributions of randomize() (P5.3:
RANDOMIZE_SPEC.md, the tests of the distributions; TEST_SUITE.md).

  tools/gen_randomize_distribution_matrix.py           # writes the files
  tools/gen_randomize_distribution_matrix.py --check   # exit 1 if a file differs

The rules (1800-2023 18.5.3, 18.5.9, 18.5.10): without dist and solve
before, every legal combination of the random variables has the same
probability; dist weights the values it names (:= per value, :/ shared
by a range); solve a before b chooses a first among its values. Each
test randomizes N times with the default seed and counts one event; the
bounds are six standard deviations around N times the event's
probability by those rules (a false failure about once in 10^9 runs),
computed here, never from kirimasim's outputs. A test prints 1 when the
count is inside them.

The cases: 18.5.9's example a -> (b == 0) (1/5), the same with solve a
before b (1/2, 18.5.10), dist with := and with :/, a uniform range, and
the example through with {...} and through a base class's handle. All are
simulation tests in tests/suite/proc/.
"""

import argparse
import math
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "proc"
PREFIX = "random_distribution_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1
N = 3000

# name: (declarations, constraint, the counted event, its probability,
# the call, how the call reaches the object, a description)
CASES = {
    "implication": (["rand bit a;", "rand bit [1:0] b;"], "a -> b == 0;", "o.a == 1", 1 / 5,
                    "o.randomize()", "18.5.9: every legal combination alike: a == 1 with 1/5"),
    "solve_before": (["rand bit a;", "rand bit [1:0] b;"], "solve a before b; a -> b == 0;",
                     "o.a == 1", 1 / 2, "o.randomize()",
                     "18.5.10: solve a before b chooses a first: a == 1 with 1/2"),
    "dist_value": (["rand bit [1:0] x;"], "x dist {0 := 1, 1 := 3};", "o.x == 1", 3 / 4,
                   "o.randomize()", "18.5.3: := weights each value: x == 1 with 3/4"),
    "dist_range": (["rand bit [1:0] x;"], "x dist {[0:1] :/ 2, 2 := 2};", "o.x == 2", 1 / 2,
                   "o.randomize()", "18.5.3: :/ shares a weight over a range: x == 2 with 1/2"),
    "uniform": (["rand bit [2:0] x;"], "x inside {[1:6]};", "o.x == 6", 1 / 6, "o.randomize()",
                "18.5.9: a uniform range: x == 6 with 1/6"),
    "inline": (["rand bit a;", "rand bit [1:0] b;"], None, "o.a == 1", 1 / 5,
               "o.randomize() with { a -> b == 0; }",
               "18.5.9 through with {...}: a == 1 with 1/5"),
    "base_handle": (["rand bit a;", "rand bit [1:0] b;"], "a -> b == 0;", "o.a == 1", 1 / 5,
                    "h.randomize()", "18.5.9 through a base class's handle: a == 1 with 1/5"),
}


# Signed and unsigned state fields with identical bits must weight a range
# identically (18.5.3). Use a narrow weight to expose sign extension too.
for width in (3, 32):
    raw = (1 << width) - 2
    for signedness in ("signed", "unsigned"):
        for operator, form in ((":=", "each"), (":/", "shared")):
            mass = raw * (2 if operator == ":=" else 1)
            CASES[f"weight_{width}_{signedness}_{form}"] = (
                ["rand bit [1:0] value;", f"bit {signedness} [{width - 1}:0] weight = {width}'d{raw};"],
                f"value dist {{[0:1] {operator} weight, 2 := 1}};",
                "o.value < 2", mass / (mass + 1), "h.randomize()",
                "18.5.3: weight bits specify an unsigned value at the expression width")



def bounds(p):
    mean = N * p
    sd = math.sqrt(N * p * (1 - p))
    return math.ceil(mean - 6 * sd), math.floor(mean + 6 * sd)


def source(case):
    decls, block, event, p, call, _ = CASES[case]
    lo, hi = bounds(p)
    lines = ["class base;", *("  " + d for d in decls)]
    if block:
        lines.append(f"  constraint c {{ {block} }}")
    lines += ["endclass", "class item extends base;", "endclass", "module top;",
              "  item o = new;", "  base h;", "  initial begin", "    int count, ok;",
              "    h = o;", f"    repeat ({N}) begin", f"      if ({call}) ok++;",
              f"      if ({event}) count++;", "    end",
              f"    if (ok == {N} && count >= {lo} && count <= {hi}) $display(\"1\");",
              '    else $display("0 %0d %0d", ok, count);', "  end", "endmodule"]
    return lines


def header(name, description):
    return ["/*", f":name: {name}", f":description: {description}", ":tags: proc class random",
            ":type: simulation", ":lrm: 1800-2023 18.5.3 18.5.9 18.5.10", ":oracle: spec",
            ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
            f":generator: gen_randomize_distribution_matrix.py@{VERSION}", ":top_module: top",
            f":expected_stdout: @{name}.expected", "*/",
            "// Generated by tools/gen_randomize_distribution_matrix.py; change the generator, "
            "not this file."]


def files():
    out = {}
    for case in CASES:
        name = f"{PREFIX}{case}"
        text = header(name, CASES[case][5]) + source(case)
        out[f"{name}.sv"] = "\n".join(text) + "\n"
        out[f"{name}.expected"] = "1\n"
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
    return 0


if __name__ == "__main__":
    sys.exit(main())
