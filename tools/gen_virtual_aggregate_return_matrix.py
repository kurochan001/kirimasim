#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of virtual methods that return unpacked arrays and
structures (P5.1: docs/notes/p5-struct-containers-proposal.md; TEST_SUITE.md,
"Mechanism matrix").

  tools/gen_virtual_aggregate_return_matrix.py           # writes the files
  tools/gen_virtual_aggregate_return_matrix.py --check   # exit 1 if a file differs

The rules (1800-2023 8.20, 8.21, 8.26, 13.4.1): a call of a virtual method
through a handle runs the override of the object's class, and its value
is that override's return value, here a whole unpacked structure or
array: assigned to a variable, selected from (a member of a structure
the call returns), passed on as an argument and compared. Equal arguments
give the same objects, so equal calls compare equal.

The axes: the returned type (an unpacked structure with integral, string,
class-handle and nested-structure members, a fixed array of int, a fixed
array of structures) x how the method is declared (a virtual method that
a subclass overrides, a pure virtual method of an abstract class, a
method of an interface class). All are simulation tests in
tests/suite/proc/.
"""

import argparse
import itertools
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SUITE = ROOT / "tests" / "suite" / "proc"
PREFIX = "virtual_aggregate_return_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

TYPES = ("obj", "typedef struct { int a; string s; obj h; struct { byte b; } n; } rec_t;",
         "typedef int arr_t[3];", "typedef rec_t recs_t[2];")

# Each return kind: the type, the base body (unused when pure), the
# override's body for argument i, how a value is shown, and the lines
# printed for i = 4 and i = 1.
RETURNS = {
    "struct": ("rec_t", "return '{0, \"base\", null, '{0}};",
               "get.a = i * 2; get.s = $sformatf(\"d%0d\", i); get.h = made(i); get.n.b = i;",
               "$sformatf(\"%0d %s %0d %0d\", V.a, V.s, V.h.id, V.n.b)"),
    "array": ("arr_t", "return '{0, 0, 0};", "return '{i, i + 1, i * i};",
              "$sformatf(\"%0d %0d %0d\", V[0], V[1], V[2])"),
    "struct_array": ("recs_t", "return '{'{0, \"base\", null, '{0}}, '{0, \"base\", null, '{0}}};",
                     "get[0] = '{i, \"first\", null, '{1}}; get[1].a = i + 1; get[1].s = \"second\"; "
                     "get[1].h = made(i); get[1].n.b = 2;",
                     "$sformatf(\"%0d %s %0d / %0d %s %0d %0d\", V[0].a, V[0].s, V[0].n.b, V[1].a, "
                     "V[1].s, V[1].h.id, V[1].n.b)"),
}
EXPECTED = {
    "struct": ["value 8 d4 4 4", "member 2 d1", "argument 8 d4 4 4", "equal 1 0"],
    "array": ["value 4 5 16", "member 2 1", "argument 4 5 16", "equal 1 0"],
    "struct_array": ["value 4 first 1 / 5 second 4 2", "member 2 second", "argument 4 first 1 / 5 "
                     "second 4 2", "equal 1 0"],
}
MEMBER = {"struct": "b.get(1).a, b.get(1).s", "array": "q[1], q[0]",
          "struct_array": "b.get(1)[1].a, b.get(1)[1].s"}
DECLARATIONS = ("override", "pure", "interface")


def source(kind, declaration):
    t, base_body, body, show = RETURNS[kind]
    lines = ["class obj; int id; function new(int i); id = i; endfunction endclass"] + list(TYPES[1:])
    if declaration == "override":
        lines += ["class base;", f"  virtual function {t} get(int i); {base_body} endfunction",
                  "endclass", "class derived extends base;"]
        handle = "base"
    elif declaration == "pure":
        lines += ["virtual class base;", f"  pure virtual function {t} get(int i);", "endclass",
                  "class derived extends base;"]
        handle = "base"
    else:
        lines += ["interface class base;", f"  pure virtual function {t} get(int i);", "endclass",
                  "class derived implements base;"]
        handle = "base"
    # The same argument gives the same object, so that equal calls compare equal.
    lines += ["  obj pool[int];",
              "  function obj made(int i); if (!pool.exists(i)) pool[i] = new(i); return pool[i]; "
              "endfunction",
              f"  virtual function {t} get(int i); {body} endfunction", "endclass",
              "module top;",
              f"  function automatic string show({t} v); return {show.replace('V', 'v')}; endfunction",
              f"  {handle} b; derived d; {t} r, q;",
              "  initial begin",
              "    d = new; b = d;",
              "    r = b.get(4); $display(\"value %s\", show(r));",
              f"    $display(\"member %0d %s\", {MEMBER[kind]});" if kind != "array" else
              f"    q = b.get(1); $display(\"member %0d %0d\", {MEMBER[kind]});",
              "    $display(\"argument %s\", show(b.get(4)));",
              "    q = b.get(4); $display(\"equal %0d %0d\", b.get(4) == r, b.get(5) == q);",
              "  end", "endmodule"]
    return lines


def header(name, description):
    return ["/*", f":name: {name}", f":description: {description}", ":tags: proc class struct",
            ":type: simulation", ":lrm: 1800-2023 8.20 8.21 8.26 13.4.1", ":oracle: spec",
            ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
            f":generator: gen_virtual_aggregate_return_matrix.py@{VERSION}", ":top_module: top",
            f":expected_stdout: @{name}.expected", "*/",
            "// Generated by tools/gen_virtual_aggregate_return_matrix.py; change the generator, "
            "not this file."]


def files():
    out = {}
    for kind, declaration in itertools.product(RETURNS, DECLARATIONS):
        name = f"{PREFIX}{kind}_{declaration}"
        what = {"struct": "an unpacked structure", "array": "a fixed array",
                "struct_array": "a fixed array of structures"}[kind]
        how = {"override": "a virtual method overridden in a subclass",
               "pure": "a pure virtual method of an abstract class",
               "interface": "a method of an interface class"}[declaration]
        text = header(name, f"{how} returning {what}") + source(kind, declaration)
        out[f"{name}.sv"] = "\n".join(text) + "\n"
        out[f"{name}.expected"] = "\n".join(EXPECTED[kind]) + "\n"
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
