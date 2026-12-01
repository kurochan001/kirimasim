#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of unpacked-structure arguments of virtual methods
(TEST_SUITE.md, "Mechanism matrix").

  tools/gen_virtual_struct_argument_matrix.py           # writes the files
  tools/gen_virtual_struct_argument_matrix.py --check   # exit 1 if a file differs

The rules (1800-2023 8.20, 8.26, 13.5): a virtual method is called through
the implementation the object's class selects, with the arguments as
declared; an input structure is copied in, an output copied out on
return, an inout both, and a ref names the actual. kirimasim passes an
unpacked structure as one argument per leaf (SIR_SPEC.md 8), and the
virtual slot's signature lists the same leaves, so overrides compare leaf
by leaf.

The axes: the direction (input, output, inout, ref, const ref) x the
structure (scalars, with a string, with a fixed array, with a nested
structure) x how the method is reached (a base-class handle to the base
object, a base-class handle to a derived object that overrides it, an
interface-class handle). All are simulation tests in tests/suite/proc/
whose output follows from the rules.
"""

import argparse
import itertools
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "proc"
PREFIX = "virtual_struct_argument_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

DIRECTIONS = ("input", "output", "inout", "ref", "const_ref")
SHAPES = {
    # typedef, how to set the actual, how to show it, its value as shown
    # before and after the method changes it.
    "scalars": ("typedef struct { int a; logic [7:0] b; } s_t;",
                "s.a = 1; s.b = 8'h12;", '$sformatf("%0d %h", s.a, s.b)',
                "1 12", "{a} 34"),
    "string": ("typedef struct { int a; string t; } s_t;",
               's.a = 1; s.t = "in";', '$sformatf("%0d %s", s.a, s.t)',
               "1 in", "{a} out"),
    "array": ("typedef struct { int a; int v[2]; } s_t;",
              "s.a = 1; s.v[0] = 5; s.v[1] = 6;", '$sformatf("%0d %0d %0d", s.a, s.v[0], s.v[1])',
              "1 5 6", "{a} 5 7"),
    "nested": ("typedef struct { int x; } in_t; typedef struct { int a; in_t n; } s_t;",
               "s.a = 1; s.n.x = 4;", '$sformatf("%0d %0d", s.a, s.n.x)',
               "1 4", "{a} 9"),
}
REACHES = ("base", "derived", "interface")


def change(shape):
    """What a method writes to its formal s: a new a, and one more field."""
    return {"scalars": "s.b = 8'h34;", "string": 's.t = "out";', "array": "s.v[1] = 7;",
            "nested": "s.n.x = 9;"}[shape]


def source(direction, shape, reach):
    typedef, setup, show, before, after = SHAPES[shape]
    formal = {"input": "input s_t s", "output": "output s_t s", "inout": "inout s_t s",
              "ref": "ref s_t s", "const_ref": "const ref s_t s"}[direction]
    writes = direction in ("output", "inout", "ref")
    # The body reads the formal (not for an output, which starts at its
    # default) and, where it may, writes it.
    body = []
    if direction != "output":
        body.append(f'$display("%s sees %s", who, {show});')
    if writes:
        body.append("s.a = {a}; " + change(shape))
    lines = [typedef]
    if reach == "interface":
        lines.append(f"interface class api; pure virtual task m({formal}); endclass")
        base_head = "class base implements api;"
    else:
        base_head = "class base;"
    method = lambda who, a: (f"  virtual task m({formal}); string who = \"{who}\"; "
                             + " ".join(b.replace("{a}", str(a)) for b in body) + " endtask")
    lines += [base_head, method("base", 2), "endclass", "class derived extends base;",
              method("derived", 3), "endclass", "module top;", "  s_t s;"]
    handle = "api h;" if reach == "interface" else "base h;"
    target = "base" if reach == "base" else "derived"
    lines += [f"  {handle}", "  initial begin", f"    {target} o; o = new; h = o;", f"    {setup}",
              "    h.m(s);", f'    $display("after %s", {show});', "  end", "endmodule"]
    who = "base" if reach == "base" else "derived"
    a = 2 if who == "base" else 3
    out = []
    if direction != "output":
        out.append(f"{who} sees {before}")
    if writes:
        # An output starts at the default of its type (13.5): a leaf the
        # method does not write is copied out as that default.
        if direction == "output" and shape == "array":
            after = "{a} 0 7"
        out.append("after " + after.replace("{a}", str(a)))
    else:
        out.append(f"after {before}")
    return lines, out


def files():
    out = {}
    for direction, shape, reach in itertools.product(DIRECTIONS, SHAPES, REACHES):
        name = f"{PREFIX}{direction}_{shape}_{reach}"
        lines, expected = source(direction, shape, reach)
        header = ["/*", f":name: {name}",
                  f":description: an unpacked structure ({shape}) passed as a "
                  f"{direction.replace('_', ' ')} argument of a virtual task reached through a "
                  f"{'base-class handle' if reach != 'interface' else 'interface-class handle'}"
                  f"{' to a derived object' if reach != 'base' else ''}",
                  ":tags: class virtual struct", ":type: simulation",
                  ":lrm: 1800-2023 7.2 8.20 8.26 13.5", ":oracle: spec", ":spec_check: ai",
                  ":fourstate: yes", ":nondeterministic: no",
                  f":generator: gen_virtual_struct_argument_matrix.py@{VERSION}",
                  ":top_module: top", f":expected_stdout: @{name}.expected", "*/",
                  "// Generated by tools/gen_virtual_struct_argument_matrix.py; change the "
                  "generator, not this file."]
        out[f"{name}.sv"] = "\n".join(header + lines) + "\n"
        out[f"{name}.expected"] = "\n".join(expected) + "\n"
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
