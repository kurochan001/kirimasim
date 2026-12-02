#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of the array locator methods (P5.1:
docs/notes/p5-array-locators-proposal.md; TEST_SUITE.md, "Mechanism matrix").

  tools/gen_array_locators_matrix.py           # writes the files
  tools/gen_array_locators_matrix.py --check   # exit 1 if a file differs

The rules (1800-2023 7.12.1; VALUE_SEMANTICS.md 7.9): find and find_index
return every element, or index, whose with value is true; the first and
last forms at most one, the one closest to the left or right bound;
unique and unique_index one entry per distinct value; an empty queue when
nothing matches. kirimasim's order: the receiver is captured once, each
with value is evaluated once from the left bound or index 0 upward (from
the end down for find_last), the first and last forms stop at what they
take, a value is true in the sense of 12.4, unique keeps the first of
each identical value, and a fixed array's indices count from its left
bound. Each design counts the with evaluations, so the order and the
stop are checked.

The axes: the method (the eight locators) x the array (a queue of int, a
dynamic array of strings, a fixed array of logic with a descending
range and an X element, a queue of class handles whose with clause calls
a method). All are simulation tests in tests/suite/arrays/.
"""

import argparse
import itertools
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SUITE = ROOT / "tests" / "suite" / "arrays"
PREFIX = "array_locator_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

METHODS = ("find", "find_index", "find_first", "find_first_index", "find_last",
           "find_last_index", "unique", "unique_index")

# Each array: the declarations and set-up, the element list (as printed
# values), the with expression for the find forms, the with expression
# (or None) for unique, and how a found element is shown.
ARRAYS = {
    "int_queue": (["int a[$];"], "a = '{5, 3, 8, 3, 9, 5};", [5, 3, 8, 3, 9, 5], "seen(x) > 4",
                  "seen(x) % 4", "%0d", "x"),
    "string_dynamic": (["string a[];"], "a = '{\"b\", \"aa\", \"c\", \"aa\"};",
                       ["b", "aa", "c", "aa"], "seen(x.len()) == 2", "seen(x.len())", "%s", "x"),
    "logic_fixed": (["logic [3:0] a[3:0];"], "a = '{4'd2, 4'bx, 4'd2, 4'd9};", None,
                    "seen(x) == 2", "x", "%0d", "x"),
    "handle_queue": (["obj a[$];"], "for (int i = 0; i < 5; i++) begin obj t; t = new(i % 3); "
                     "a.push_back(t); end", [0, 1, 2, 0, 1], "seen(x.get()) == 1",
                     "seen(x.get())", "%0d", "x.id"),
}


def expected_values(array, method):
    """The printed result and the number of with evaluations."""
    if array == "logic_fixed":
        # a[3] = 2, a[2] = x, a[1] = 2, a[0] = 9; traversal from a[3] down.
        values = [(3, 2), (2, None), (1, 2), (0, 9)]
        match = [i for i, v in values if v == 2]
        if method == "find":
            return ["2", "2"], 4
        if method == "find_index":
            return [str(i) for i in match], 4
        if method == "find_first":
            return ["2"], 1
        if method == "find_first_index":
            return ["3"], 1
        if method == "find_last":
            return ["2"], 2
        if method == "find_last_index":
            return ["1"], 2
        # unique by the element itself: 2, x, 9 (identical values).
        if method == "unique":
            return ["2", "x", "9"], 0
        return ["3", "2", "0"], 0
    _, _, elements, _, _, _, _ = ARRAYS[array]
    keys = {"int_queue": lambda v: v, "string_dynamic": lambda v: len(v),
            "handle_queue": lambda v: v}[array]
    found = {"int_queue": lambda v: v > 4, "string_dynamic": lambda v: len(v) == 2,
             "handle_queue": lambda v: v == 1}[array]
    distinct_key = {"int_queue": lambda v: v % 4, "string_dynamic": lambda v: len(v),
                    "handle_queue": lambda v: v}[array]
    n = len(elements)
    show = (lambda i: str(elements[i]))
    if method in ("find", "find_index"):
        idx = [i for i in range(n) if found(elements[i])]
        return ([show(i) for i in idx] if method == "find" else [str(i) for i in idx]), n
    if method in ("find_first", "find_first_index"):
        for i in range(n):
            if found(elements[i]):
                return ([show(i)] if method == "find_first" else [str(i)]), i + 1
        return [], n
    if method in ("find_last", "find_last_index"):
        for k, i in enumerate(reversed(range(n))):
            if found(elements[i]):
                return ([show(i)] if method == "find_last" else [str(i)]), k + 1
        return [], n
    seen, idx = [], []
    for i in range(n):
        key = distinct_key(elements[i])
        if key not in seen:
            seen.append(key)
            idx.append(i)
    return ([show(i) for i in idx] if method == "unique" else [str(i) for i in idx]), n


def source(array, method):
    decls, setup, _, find_with, unique_with, fmt, shown = ARRAYS[array]
    index = method.endswith("_index")
    lines = ["class obj; int id; function new(int i); id = i; endfunction",
             "  function int get(); return id; endfunction endclass", "module top;"]
    lines += [f"  {d}" for d in decls]
    lines += ["  int calls;", "  int r[$];",
              "  " + ("obj" if array == "handle_queue" else
                      "string" if array == "string_dynamic" else
                      "logic [3:0]" if array == "logic_fixed" else "int") + " e[$];",
              "  function automatic int seen(int v); calls++; return v; endfunction",
              "  initial begin", f"    {setup}"]
    if method.startswith("unique"):
        clause = f" with ({unique_with})" if unique_with != "x" else ""
    else:
        clause = f" with ({find_with})"
    target = "r" if index else "e"
    lines.append(f"    {target} = a.{method}{'(x)' if clause else '()'}{clause};")
    if index:
        lines.append("    foreach (r[i]) $display(\"%0d\", r[i]);")
    else:
        lines.append(f"    foreach (e[i]) $display(\"{fmt}\", {shown.replace('x', 'e[i]')});")
    lines += ["    $display(\"size %0d calls %0d\", " + target + ".size(), calls);", "  end",
              "endmodule"]
    out, calls = expected_values(array, method)
    return lines, out + [f"size {len(out)} calls {calls}"]


def files():
    out = {}
    for array, method in itertools.product(ARRAYS, METHODS):
        name = f"{PREFIX}{method}_{array}"
        lines, expected = source(array, method)
        header = ["/*", f":name: {name}",
                  f":description: the array locator method {method} on a "
                  f"{array.replace('_', ' ')}",
                  ":tags: arrays", ":type: simulation", ":lrm: 1800-2023 7.12.1 12.4",
                  ":oracle: spec", ":spec_check: ai",
                  f":fourstate: {'yes' if array == 'logic_fixed' else 'no'}",
                  ":nondeterministic: no", f":generator: gen_array_locators_matrix.py@{VERSION}",
                  ":top_module: top", f":expected_stdout: @{name}.expected", "*/",
                  "// Generated by tools/gen_array_locators_matrix.py; change the generator, not "
                  "this file."]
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
