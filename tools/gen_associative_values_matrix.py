#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of associative arrays as whole values and of their
elements in read-modify-write (P5.1: docs/notes/p5-associative-values-proposal.md;
TEST_SUITE.md, "Mechanism matrix").

  tools/gen_associative_values_matrix.py           # writes the files
  tools/gen_associative_values_matrix.py --check   # exit 1 if a file differs

The rules (1800-2023 7.8.7, 7.9.9, 7.9.10, 13.5): an increment, a
decrement or a compound assignment of a missing entry makes it first with
the element's default, so the read finds it and gives no warning.
Assigning an associative array clears the target and copies every entry
of the source, also an element that is itself a container, so the two
arrays stay apart. An argument by value is a local copy; a ref argument
is the array itself; an output argument replaces the actual's entries on
return, and an inout argument starts from them.

The axes: the key (int, string, class handle) x the place of the array
(a module variable, an automatic variable of a task, a class property
used through a handle). A class property is passed by value only: a ref
to a whole container held by an object stays unsupported. Every design
expects no warning at all. All are simulation tests in
tests/suite/containers/.
"""

import argparse
import itertools
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SUITE = ROOT / "tests" / "suite" / "containers"
PREFIX = "assoc_values_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

KEYS = {"int": ("int", "5", "3", "9"), "string": ("string", '"a"', '"b"', '"c"'),
        "class": ("obj", "o1", "o2", "o3")}
PLACES = ("module", "automatic", "property")


def source(key, place):
    kt, k1, k2, k3 = KEYS[key]
    ref = {"module": "", "automatic": "", "property": "h."}[place]
    A, B, Q, R = (f"{ref}{n}" for n in ("a", "b", "q", "r"))
    steps = [
        f"{A}[{k1}]++;", f"{A}[{k2}] += 5;", f"++{A}[{k1}];", f"{A}[{k2}] *= 3;",
        f"n = {A}[{k3}]--;",
        f"$display(\"rmw %0d %0d %0d num %0d n %0d\", {A}[{k1}], {A}[{k2}], {A}[{k3}], {A}.num(), n);",
        f"{B} = {A}; {B}[{k1}] = 100;",
        f"$display(\"copy %0d %0d num %0d %0d\", {A}[{k1}], {B}[{k1}], {A}.num(), {B}.num());",
        f"{B}.delete({k2}); {A} = {B};",
        f"$display(\"assign %0d num %0d exists %0d\", {A}[{k1}], {A}.num(), {A}.exists({k2}));",
        f"$display(\"value %0d num %0d\", sum({A}), {A}.num());",
        f"{Q}[{k1}].push_back(1); {R} = {Q}; {R}[{k1}].push_back(2); {R}[{k2}].push_back(3);",
        f"$display(\"deep %0d %0d num %0d %0d\", {Q}[{k1}].size(), {R}[{k1}].size(), {Q}.num(), "
        f"{R}.num());",
    ]
    out = ["rmw 2 15 -1 num 3 n 0", "copy 2 100 num 3 3", "assign 100 num 2 exists 0",
           "value 99 num 2", "deep 1 2 num 1 2"]
    if place != "property":
        steps += [f"bump({A}); $display(\"ref %0d num %0d\", {A}[{k1}], {A}.num());",
                  f"reset({B}); $display(\"output num %0d %0d\", {B}.num(), {B}[{k3}]);",
                  f"twice({A}); $display(\"inout %0d\", {A}[{k1}]);"]
        out += ["ref 101 num 3", "output num 1 42", "inout 202"]
    decls = [f"int a[{kt}], b[{kt}];", f"int q[{kt}][$], r[{kt}][$];"]
    lines = ["class obj; int id; function new(int i); id = i; endfunction endclass"]
    if place == "property":
        lines += ["class holder;"] + [f"  {d}" for d in decls] + ["endclass"]
    lines += ["module top;", "  obj o1 = new(1), o2 = new(2), o3 = new(3);",
              f"  function automatic int sum(int x[{kt}]); int t = 0; "
              "foreach (x[k]) t += x[k]; x.delete(); return t; endfunction",
              f"  function automatic void bump(ref int x[{kt}]); x[{k1}] += 1; x[{k2}] = 7; "
              "endfunction",
              f"  function automatic void reset(output int x[{kt}]); x[{k3}] = 42; endfunction",
              f"  function automatic void twice(inout int x[{kt}]); x[{k1}] *= 2; endfunction"]
    if place == "module":
        lines += [f"  {d}" for d in decls] + ["  int n;", "  initial begin"]
        lines += [f"    {s}" for s in steps] + ["  end"]
    elif place == "automatic":
        lines += ["  task automatic run();"] + [f"    {d}" for d in decls] + ["    int n;"]
        lines += [f"    {s}" for s in steps] + ["  endtask", "  initial run();"]
    else:
        lines += ["  holder h = new;", "  int n;", "  initial begin"]
        lines += [f"    {s}" for s in steps] + ["  end"]
    lines += ["endmodule"]
    return lines, out


def header(name, description):
    return ["/*", f":name: {name}", f":description: {description}",
            ":tags: arrays associative", ":type: simulation",
            ":lrm: 1800-2023 7.8.7 7.9.9 7.9.10 13.5", ":oracle: spec", ":spec_check: ai",
            ":fourstate: no", ":nondeterministic: no",
            f":generator: gen_associative_values_matrix.py@{VERSION}", ":top_module: top",
            f":expected_stdout: @{name}.expected", f":expected_stderr: @{name}.stderr", "*/",
            "// Generated by tools/gen_associative_values_matrix.py; change the generator, "
            "not this file."]


def files():
    out = {}
    for key, place in itertools.product(KEYS, PLACES):
        name = f"{PREFIX}{key}_{place}"
        where = {"module": "a module variable", "automatic": "an automatic variable",
                 "property": "a class property"}[place]
        lines, expected = source(key, place)
        text = header(name, f"associative arrays by {key} key held as {where}: read-modify-write "
                            "of entries, whole assignment and arguments") + lines
        out[f"{name}.sv"] = "\n".join(text) + "\n"
        out[f"{name}.expected"] = "\n".join(expected) + "\n"
        out[f"{name}.stderr"] = ""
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
