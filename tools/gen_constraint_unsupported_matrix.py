#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of randomization outside the first slice (P5.3:
docs/notes/p5-randomization-proposal.md; TEST_SUITE.md, "Mechanism matrix").

  tools/gen_constraint_unsupported_matrix.py           # writes the files
  tools/gen_constraint_unsupported_matrix.py --check   # exit 1 if a file differs

The rule (RANDOMIZE_SPEC.md 1; UNSPECIFIED_BEHAVIOR.md K4): a random
variable or a constraint outside the first slice is a compile-time error,
kirima-constraint-unsupported, at its place, once the randomization of its
class is reached, so that a design never runs with a constraint dropped;
a class that is never randomized is not stopped by it.

The axes: the construct (randc, static and non-integral rand variables,
static blocks, foreach, unique, disable soft, a function call, one with a
random array as its argument, a select at a random position, solve before
of an element at one, a power, a variable or an expression wider than 64
bits, and a product, a distribution and a list of values that wide) x how
the randomization reaches it
(obj.randomize() of its class, of a class derived from it, of a class
holding it in a rand handle, or never). Three call forms
are one design each: randomize() of some variables, which runs, and
randomize() of a static property and randomization through an interface
class handle, which are outside the slice. The designs and expected.json are in
tests/cli/constraint_unsupported/; run_constraint_unsupported_tests.py
runs them (unsupported constructs are judged there, not in the suite).
"""

import argparse
import itertools
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "cli" / "constraint_unsupported"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 8

# The construct: declarations of the class holding it, with @ before the
# place of the error, and the error's words.
CONSTRUCTS = {
    "randc": (["randc bit [3:0] @x;"], "randc variable"),
    "static_rand": (["static rand bit [3:0] @x;"], "static rand variable"),
    "rand_real": (["rand real @x;"], "rand variable of this type in randomization"),
    "rand_array": (["rand bit [3:0] @x [4];"], "rand variable of this type in randomization"),
    "rand_queue": (["rand bit [3:0] @x [$];"], "rand variable of this type in randomization"),
    "static_block": (["static constraint @c { a < 3; }"], "static constraint block"),
    "foreach": (["bit [3:0] w [4];", "constraint c { @foreach (w[i]) a != w[i]; }"],
                "a foreach constraint"),
    "unique": (["rand bit [3:0] b;", "constraint c { @unique {a, b}; }"],
               "a uniqueness constraint"),
    "disable_soft": (["constraint s { soft a == 1; }", "constraint c { @disable soft a; }"],
                     "disable soft"),
    "function": (["function int limit(); return 4; endfunction",
                  "constraint c { a < @limit(); }"], "a function call in a constraint"),
    "array_argument": (["rand bit [3:0] v [4];",
                        "function int most(bit [3:0] w [4]); return w[0]; endfunction",
                        "constraint c { a < most(@v); }"],
                       "a random array that a function in a constraint reads whole"),
    "random_select": (["rand bit [1:0] b;", "constraint c { @a[b] == 1; }"],
                      "a select at a position not fixed in a constraint"),
    "random_order": (["rand bit [1:0] b, v [4];", "constraint c { solve @v[b] before a; }"],
                     "solve before of this expression"),
    "power": (["constraint c { @a ** 2 < 9; }"], "this expression in a constraint"),
    "wide_variable": (["rand bit [64:0] @x;"], "rand variable wider than 64 bits"),
    "wide_expression": (["bit [127:0] w;", "constraint c { @a < w; }"],
                        "an expression wider than 64 bits in a constraint"),
    "wide_product": (["rand bit [127:0] w;", "constraint c { @w * 3 > 1; }"],
                     "a product, quotient or remainder of more than 64 bits in a constraint"),
    "wide_distribution": (["rand bit [127:0] w;", "constraint c { @w dist {0 := 1, 9 := 2}; }"],
                          "a distribution over more than 64 bits"),
    "wide_list": (["bit [127:0] t [4];", "rand bit [127:0] w;",
                   "constraint c { @w inside {t}; }"],
                  "set membership in an array of values of more than 64 bits"),
}
REACH = ("handle", "derived", "member", "unreached")


def locate(lines):
    """The lines without the @, and the 1-based line and column of the @."""
    out, at = [], None
    for n, line in enumerate(lines, 1):
        if "@" in line:
            at = (n, line.index("@") + 1)
            line = line.replace("@", "", 1)
        out.append(line)
    return out, at


def source(construct, reach):
    decls, _ = CONSTRUCTS[construct]
    holder = ["class holder;", "  rand bit [3:0] a;", *("  " + d for d in decls), "endclass"]
    if reach == "derived":
        rest = ["class item extends holder;", "  rand bit [3:0] d;", "endclass"]
    elif reach == "member":
        rest = ["class item;", "  rand bit [3:0] d;", "  rand holder h = new;", "endclass"]
    else:
        rest = []
    made = "holder" if reach in ("handle", "unreached") else "item"
    call = ('$display("%0d", o.a)' if reach == "unreached" else "void'(o.randomize())")
    return holder + rest + ["module top;", f"  {made} o = new;", f"  initial {call};",
                            "endmodule"]


HEAD = ["// Copyright (c) 2026 The kirimasim Authors",
        "// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception",
        f"// Generated by tools/gen_constraint_unsupported_matrix.py@{VERSION}; change the "
        "generator, not this file."]


def cell(lines, words, reached=True):
    body, at = locate(lines)
    text = "\n".join(HEAD + body) + "\n"
    if not reached:
        return text, {"errors": [], "stdout": "0\n"}
    message = f"unsupported: {words} (not implemented yet) [kirima-constraint-unsupported]"
    return text, {"errors": [{"line": at[0] + len(HEAD), "column": at[1], "message": message}]}


def files():
    out, table = {}, {}
    for construct, reach in itertools.product(CONSTRUCTS, REACH):
        name = f"{construct}_{reach}"
        out[f"{name}.sv"], table[name] = cell(source(construct, reach), CONSTRUCTS[construct][1],
                                              reach != "unreached")
        # These declarations execute in every reached context (18.4.2, 18.5.4, 18.5.7.1,
        # 18.5.10, 18.5.11, 18.5.13.2; values of more than 64 bits: 18.4, 18.5; an
        # index that a random variable decides: 18.3).
        if (construct in ("randc", "rand_array", "rand_queue", "foreach", "unique",
                          "static_block", "disable_soft", "function", "random_select",
                          "wide_variable", "wide_expression") and reach != "unreached"):
            table[name] = {"errors": [], "stdout": ""}
    subset = ["class item;", "  rand bit [3:0] a, b;", "endclass", "module top;",
              "  item o = new;", "  initial void'(@o.randomize(a));", "endmodule"]
    # It runs since a call can name its variables (18.11).
    out["some_variables.sv"], _ = cell(subset, "")
    table["some_variables"] = {"errors": [], "stdout": ""}
    static = ["class item;", "  static bit [3:0] s;", "endclass", "module top;",
              "  item o = new;", "  initial void'(o.randomize(@s));", "endmodule"]
    out["static_variable.sv"], table["static_variable"] = cell(
        static, "randomize() of a static property")
    through = ["interface class shape;", "endclass", "class item implements shape;",
               "  rand bit [3:0] a;", "endclass", "module top;", "  item o = new;",
               "  shape s = o;", "  initial void'(@s.randomize());", "endmodule"]
    # It runs: the object's class gives what is random (8.26.9).
    out["interface_handle.sv"], _ = cell(through, "")
    table["interface_handle"] = {"errors": [], "stdout": ""}
    out["expected.json"] = json.dumps({"generator": f"gen_constraint_unsupported_matrix.py@{VERSION}",
                                       "cells": table}, indent=1, sort_keys=True) + "\n"
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    wanted = files()
    present = {p.name for p in OUT.glob("*")} if OUT.exists() else set()
    stale = []
    if not args.check:
        OUT.mkdir(parents=True, exist_ok=True)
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
