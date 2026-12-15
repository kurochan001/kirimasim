#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of solve-before levels and dist range weights
(1800-2023 18.5.3, 18.5.9; RANDOMIZE_SPEC.md, "The exact choice"; K7;
TEST_SUITE.md).

  tools/gen_random_distribution_matrix.py           # writes the files
  tools/gen_random_distribution_matrix.py --check   # exit 1 if a file differs

The rules. solve ... before: the variables of one list are not ordered
among themselves; a variable that must precede no other is solved with
the last set, and a partially ordered one with the latest set that meets
its orderings; a set's variables are chosen together, each tuple of
their values that some legal combination has alike; orderings are
transitive; an ordering between variables that no constraint joins
changes nothing. dist: a range's weight belongs to the range as a whole,
:= the weight times the range's full size and :/ the weight, shared
alike among the range's values that the other constraints leave; the
weights of a value add over the items that hold it; a value of total
weight zero is excluded.

Each test randomizes a fixed number of times with a fixed seed and
checks each count against the bounds of six standard deviations of the
binomial distribution the rule gives, computed here: the oracle is the
rule, not kirimasim's choices. The cases beyond the exact bound, whose
choices go through the solver, and those that weigh tens of thousands of
tuples at each call randomize fewer times, so that a build with
sanitizers runs them within the time limit of a test. All are simulation tests in
tests/suite/proc/.
"""

import argparse
import math
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "proc"
PREFIX = "random_dist_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1
CALLS = 2000
# The calls of the slow cases, which go through the solver or weigh tens
# of thousands of tuples.
SLOW_CALLS = 400
SLOW = ("wide_", "narrowed_", "latest_set")


def bounds(p, n=CALLS):
    """The counts within six standard deviations of n draws of
    probability p."""
    sd = math.sqrt(n * p * (1 - p))
    return max(0, math.floor(n * p - 6 * sd)), min(n, math.ceil(n * p + 6 * sd))


# Each case: a description, the class body, and the checks, each an
# expression counted over the calls and its probability by the rule.
def cases():
    # solve ... before (18.5.9).
    yield ("list", "the variables of one solve-before list are not ordered among themselves",
           ["rand bit a, b;", "rand bit [1:0] c;",
            "constraint k { a <= b; c == {a, b}; solve a, b before c; }"],
           [("!o.a && !o.b", 1 / 3), ("!o.a && o.b", 1 / 3), ("o.a && o.b", 1 / 3)])
    yield ("chain", "a chain of orderings chooses each variable in turn",
           ["rand bit s, d, e;", "constraint k { s <= d; d <= e; solve s before d; solve d before e; }"],
           # s: {0, 1} alike; d given s: s = 1 forces 1, s = 0 leaves {0, 1}.
           [("o.s", 1 / 2), ("!o.s && o.d", 1 / 4)])
    yield ("last_set", "a variable no ordering names is solved with the last set",
           ["rand bit s;", "rand bit [1:0] d, e;",
            "constraint k { s -> d == 0; d == e; solve s before d; }"],
           # s first; then (d, e) together: e is in the last set with d.
           [("o.s", 1 / 2), ("!o.s && o.d == 3", 1 / 8)])
    yield ("latest_set", "a partially ordered variable is solved with the latest set",
           ["rand bit x;", "rand bit [7:0] y, z, v, w;",
            "constraint c_vy { y[0] -> v == 0; v[7] -> y == 0; }",
            "constraint c_wz { z[0] -> w == 0; w[7] -> z == 0; }",
            "constraint c_order { solve x before y; solve y before z; solve x before v; "
            "solve v before z; solve x before w; }"],
           # (y, v) together: 16640 legal pairs, y[0] in 128; (z, w) alike.
           [("o.y[0]", 128 / 16640), ("o.v[7]", 128 / 16640), ("o.z[0]", 128 / 16640),
            ("o.w[7]", 128 / 16640), ("o.x", 1 / 2)])
    yield ("latest_set_ordered", "an ordering within a set splits it",
           ["rand bit x;", "rand bit [7:0] y, v;",
            "constraint c_vy { y[0] -> v == 0; v[7] -> y == 0; }",
            "constraint c_order { solve x before y; solve x before v; solve v before y; }"],
           # v first, every value alike; y then among those v leaves.
           [("o.v[7]", 1 / 2), ("o.y[0]", (1 / 256) * (128 / 256))])
    yield ("transitive", "an ordering through a variable of another group still orders",
           ["rand bit a, b;", "rand bit [1:0] c;",
            "constraint k { a -> c == 0; solve a before b; solve b before c; }"],
           # a before c by transitivity: a alike over {0, 1}, not 1/5.
           [("o.a", 1 / 2), ("o.b", 1 / 2)])
    yield ("independent", "an ordering between independent variables changes nothing",
           ["rand bit a;", "rand bit [1:0] b;", "constraint k { b != 0; solve a before b; }"],
           [("o.a", 1 / 2), ("o.b == 1", 1 / 3)])
    # dist ranges (18.5.3).
    yield ("eq_range_removed", ":= gives a range the weight times its full size",
           ["rand bit [3:0] v;", "constraint c { v >= 3; v <= 4; v dist {[0:3] := 1, 4 := 1}; }"],
           [("o.v == 3", 4 / 5)])
    yield ("div_range_removed", ":/ gives a range the weight as a whole",
           ["rand bit [3:0] v;", "constraint c { v >= 2; v <= 4; v dist {[0:3] :/ 1, 4 := 1}; }"],
           [("o.v == 4", 1 / 2), ("o.v == 2", 1 / 4)])
    yield ("standard_example", "the range's weight goes to the values left (18.5.3's example)",
           ["rand bit [7:0] x;", "constraint c { x > 101; x dist {[100:102] := 1, 103 := 1}; }"],
           [("o.x == 102", 3 / 4)])
    yield ("overlap_removed", "the weights of overlapping ranges add, each shared among its values left",
           ["rand bit [3:0] x;",
            "constraint c { x >= 3; x <= 4; x dist {[0:3] := 1, [2:5] :/ 2}; }"],
           # [0:3] weighs 4, all on 3; [2:5] weighs 2, 1 on 3 and 1 on 4.
           [("o.x == 3", 5 / 6)])
    yield ("zero_removed", "a range of weight zero excludes its values; the other is shared",
           ["rand bit [3:0] x;", "constraint c { x != 4; x dist {[0:3] := 0, [4:7] := 1}; }"],
           [("o.x == 5", 1 / 3), ("o.x < 4", 0.0)])
    yield ("wide_range_removed", "beyond the exact bound, a range is chosen by its whole weight",
           ["rand int x;", "constraint c { x > 101; x dist {[100:102] := 1, 103 := 1}; }"],
           [("o.x == 102", 3 / 4)])
    yield ("wide_extended", "beyond the bound, a dist through an extension chooses its range first",
           ["rand bit [7:0] x;", "rand int y;",
            "constraint c { x dist {[0:9] :/ 1, [200:255] :/ 3}; y > x; }"],
           [("o.x >= 200", 3 / 4)])
    yield ("wide_signed", "beyond the bound, a signed range across zero is chosen as a whole",
           ["rand int x;", "constraint c { x dist {[-2:2] :/ 1, [10:11] :/ 1}; }"],
           [("o.x >= -2 && o.x <= 2", 1 / 2)])
    yield ("narrowed_unsigned", "beyond the bound, a wide variable with few legal values is chosen exactly",
           ["rand bit f;", "rand int unsigned n;",
            "constraint c { f -> n inside {[3:4]}; !f -> n inside {[10:14]}; }"],
           [("o.f", 2 / 7), ("o.n == 12", 1 / 7)])
    yield ("narrowed_signed", "beyond the bound, a signed range across zero is narrowed in signed order",
           ["rand bit f;", "rand int n;",
            "constraint c { f -> n inside {[-4:-3]}; !f -> n inside {[-1:3]}; }"],
           [("o.f", 2 / 7), ("o.n == -1", 1 / 7)])
    yield ("narrowed_dist", "beyond the bound, the narrowed ranges keep the weights of dist",
           ["rand bit f;", "rand int n;",
            "constraint c { n inside {[0:3]}; n dist {0 := 3, [1:3] := 1}; f -> n == 0; }"],
           [("o.n == 0", 2 / 3), ("o.f", 1 / 3)])
    yield ("narrowed_before", "beyond the bound, the narrowed ranges keep solve before",
           ["rand bit f;", "rand int n;",
            "constraint c { f -> n inside {[0:1]}; !f -> n inside {[5:9]}; solve f before n; }"],
           [("o.f", 1 / 2), ("o.n == 0", 1 / 4)])
    yield ("narrowed_two", "beyond the bound, two wide variables narrowed together",
           ["rand int unsigned a;", "rand int unsigned b;",
            "constraint c { a < 100; b < 100; a + b < 3; }"],
           [("o.a == 0", 1 / 2), ("o.b == 2", 1 / 6)])
    yield ("level_dist", "a set's own dist weights its tuples, shared over the values left",
           ["rand bit [1:0] a;", "rand bit b;",
            "constraint c { a != 0; a dist {[0:1] := 1, [2:3] := 1}; solve a before b; b -> a == 3; }"],
           # [0:1] weighs 2, all on 1; [2:3] weighs 2, 1 each: a == 1 1/2.
           [("o.a == 1", 1 / 2), ("o.a == 2", 1 / 4)])


def files():
    out = {}
    for key, description, body, checks in cases():
        name = PREFIX + key
        calls = SLOW_CALLS if key.startswith(SLOW) else CALLS
        head = ["/*", f":name: {name}", f":description: {description}",
                ":tags: proc class random", ":type: simulation",
                ":lrm: 1800-2023 18.5.3 18.5.9", ":oracle: spec", ":spec_check: ai",
                ":fourstate: no", ":nondeterministic: no",
                f":generator: gen_random_distribution_matrix.py@{VERSION}", ":top_module: top",
                f":expected_stdout: @{name}.expected", "*/",
                "// Generated by tools/gen_random_distribution_matrix.py; change the generator, "
                "not this file."]
        lines = ["class item;"] + [f"  {b}" for b in body] + ["endclass", "module top;",
                                                              "  item o = new;",
                                                              f"  int fails, n[{len(checks)}];",
                                                              "  initial begin",
                                                              f"    repeat ({calls}) begin",
                                                              "      if (!o.randomize()) fails++;"]
        for k, (expr, _) in enumerate(checks):
            lines.append(f"      if ({expr}) n[{k}]++;")
        lines += ["    end", '    $display("failures %0d", fails);']
        expected = ["failures 0"]
        for k, (expr, p) in enumerate(checks):
            lo, hi = bounds(p, calls)
            lines.append(f'    $display("{k}: %0d", n[{k}] >= {lo} && n[{k}] <= {hi});')
            expected.append(f"{k}: 1")
        lines += ["  end", "endmodule"]
        out[f"{name}.sv"] = "\n".join(head + lines) + "\n"
        out[f"{name}.expected"] = "\n".join(expected) + "\n"
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--out", type=Path, default=OUT)
    args = ap.parse_args()
    wanted = files()
    present = {p.name for p in args.out.glob(PREFIX + "*")} if args.out.exists() else set()
    stale = []
    for name, text in wanted.items():
        path = args.out / name
        if not path.exists() or path.read_text() != text:
            stale.append(path)
            if not args.check:
                path.write_text(text)
    for name in sorted(present - set(wanted)):
        stale.append(args.out / name)
        if not args.check:
            (args.out / name).unlink()
    if args.check and stale:
        for path in stale:
            print(f"out of date: {path}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
