#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of the locator methods on containers of
structures (P5.1: docs/notes/p5-struct-container-values-proposal.md;
TEST_SUITE.md, "Mechanism matrix").

  tools/gen_struct_locator_matrix.py           # writes the files
  tools/gen_struct_locator_matrix.py --check   # exit 1 if a file differs

The rules (1800-2023 7.12.1; VALUE_SEMANTICS.md 7.9): find gives the
elements whose with-value is true, in index order; find_first and
find_last the first and the last of them; the _index forms their indices.
`item` is the element, and `item.m` its member. A result of structures
is taken member by member by an assignment to a queue of structures.

The axes: the container (a queue, a dynamic array) x the method (find,
find_first, find_last, find_index, find_first_index, find_last_index) x
the key (a member, a nested member and a string member, a function call
taking a nested member). Each design applies the method to a module
variable, an automatic variable and a class property, assigning results
of structures to a module queue and an automatic queue. The expected
output is computed here by the rules. All are simulation tests in
tests/suite/arrays/.
"""

import argparse
import itertools
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "arrays"
PREFIX = "struct_locator_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

CONTAINERS = ("queue", "dynamic")
METHODS = ("find", "find_first", "find_last", "find_index", "find_first_index",
           "find_last_index")
KEYS = {"member": "i.w % 2 == 0", "nested": 'i.in.n > 1 && i.tag == "x"',
        "call": 'twice(i.in.n) >= 4 && i.tag == "x"'}
# tag, in.name, in.n, w of the four elements.
ELEMENTS = (("x", "one", 1, 1), ("x", "two", 2, 2), ("y", "three", 3, 3), ("x", "four", 4, 4))


def taken(key):
    out = []
    for k, (tag, _, n, w) in enumerate(ELEMENTS):
        if (key == "member" and w % 2 == 0) or (key == "nested" and n > 1 and tag == "x") or \
                (key == "call" and 2 * n >= 4 and tag == "x"):
            out.append(k)
    return out


def expected(method, key):
    picks = taken(key)
    if method.startswith("find_first"):
        picks = picks[:1]
    elif method.startswith("find_last"):
        picks = picks[-1:]
    if method.endswith("_index"):
        line = "".join(f"{k} " for k in picks) + f"#{len(picks)}"
    else:
        line = "".join(f"{ELEMENTS[k][0]}/{ELEMENTS[k][1]}/{ELEMENTS[k][3]} "
                       for k in picks) + f"#{len(picks)}"
    return [line] * 3


def source(container, method, key):
    dims = "[]" if container == "dynamic" else "[$]"
    indices = method.endswith("_index")
    lines = ["typedef struct { string name; int n; } inner_t;",
             "typedef struct { string tag; inner_t in; logic [7:0] w; } rec_t;",
             "function automatic int twice(int v); return 2 * v; endfunction",
             "function automatic rec_t mk(string t, string nm, int n, int w); rec_t r; "
             "r.tag = t; r.in.name = nm; r.in.n = n; r.w = w; return r; endfunction",
             f"class holder; rec_t items{dims}; endclass",
             "module top;", f"  rec_t mv{dims}; holder h = new;",
             "  rec_t out_m[$]; int idx_m[$];"]
    show_r = ('foreach (R[k]) $write("%s/%s/%0d ", R[k].tag, R[k].in.name, R[k].w); '
              '$display("#%0d", R.size());')
    show_i = 'foreach (R[k]) $write("%0d ", R[k]); $display("#%0d", R.size());'

    def fill(v):
        if container == "queue":
            return " ".join(f'{v}.push_back(mk("{t}", "{nm}", {n}, {w}));'
                            for t, nm, n, w in ELEMENTS)
        return f"{v} = new[{len(ELEMENTS)}]; " + " ".join(
            f'{v}[{k}] = mk("{t}", "{nm}", {n}, {w});' for k, (t, nm, n, w) in
            enumerate(ELEMENTS))

    def use(receiver, target):
        call = f"{receiver}.{method}(i) with ({KEYS[key]})"
        show = show_i if indices else show_r
        return f"{target} = {call}; {show.replace('R', target)}"

    lines += ["  task automatic run();", f"    rec_t av{dims}; rec_t out_a[$]; int idx_a[$];",
              f"    {fill('mv')}", f"    {fill('av')}", f"    {fill('h.items')}",
              f"    {use('mv', 'idx_m' if indices else 'out_m')}",
              f"    {use('av', 'idx_a' if indices else 'out_a')}",
              f"    {use('h.items', 'idx_m' if indices else 'out_m')}",
              "  endtask", "  initial run();", "endmodule"]
    return lines, expected(method, key)


def header(name, description):
    return ["/*", f":name: {name}", f":description: {description}", ":tags: arrays methods struct",
            ":type: simulation", ":lrm: 1800-2023 7.12.1", ":oracle: spec", ":spec_check: ai",
            ":fourstate: no", ":nondeterministic: no",
            f":generator: gen_struct_locator_matrix.py@{VERSION}", ":top_module: top",
            f":expected_stdout: @{name}.expected", "*/",
            "// Generated by tools/gen_struct_locator_matrix.py; change the generator, not this "
            "file."]


def files():
    out = {}
    for container, method, key in itertools.product(CONTAINERS, METHODS, KEYS):
        name = f"{PREFIX}{container}_{method}_{key}"
        lines, expected_lines = source(container, method, key)
        what = "a queue" if container == "queue" else "a dynamic array"
        text = header(name, f"{method} on {what} of structures with a {key} key") + lines
        out[f"{name}.sv"] = "\n".join(text) + "\n"
        out[f"{name}.expected"] = "\n".join(expected_lines) + "\n"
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
