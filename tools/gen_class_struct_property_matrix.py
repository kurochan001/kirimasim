#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of unpacked structures held by class properties
(TEST_SUITE.md, "Mechanism matrix").

  tools/gen_class_struct_property_matrix.py           # writes the files
  tools/gen_class_struct_property_matrix.py --check   # exit 1 if a file differs

The rules (1800-2023 7.2, 8.4, 8.7, 8.12, 13.5): an instance property of an
unpacked structure type belongs to each object; its members are read and
written through the object, whole structures are assigned by value, a
declaration initializer sets it when the object is constructed, a
shallow copy (new h) copies it, and it is passed by value to input,
output and inout arguments. kirimasim keeps one field per leaf of the
structure, as it keeps one slot or frame variable per leaf elsewhere
(SIR_SPEC.md 4.2); a ref argument naming such a property stays
unsupported (reported at the call).

The axes: the structure (integral members, with a string, with a class
handle, with a nested structure) x how the property is named (unqualified
inside a method, through a handle, through a chain of handles). All are
simulation tests in tests/suite/proc/ whose output follows from the rules.
"""

import argparse
import itertools
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "proc"
PREFIX = "class_struct_property_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

# typedef; the member write, how a member shows (format, expression of X)
# and what it shows; the initializer of q and what it shows; a pattern
# assigned later and what it shows.
SHAPES = {
    "integral": ("typedef struct { int a; logic [7:0] b; } s_t;", "X.b = 8'h5a;", "%h",
                 "X.b", "5a", "'{a: 2, b: 8'h11}", "2 11", "'{a: 2, b: 8'h22}", "2 22"),
    "string": ("typedef struct { int a; string b; } s_t;", 'X.b = "str";', "%s", "X.b", "str",
               "'{a: 2, b: \"ini\"}", "2 ini", "'{a: 2, b: \"pat\"}", "2 pat"),
    "handle": ("typedef struct { int a; item b; } s_t;", "X.b = it;", "%0d",
               "(X.b == null ? 0 : X.b.id)", "7", "'{a: 2, b: null}", "2 0", "'{a: 2, b: it}",
               "2 7"),
    "nested": ("typedef struct { int x; } in_t; typedef struct { int a; in_t b; } s_t;",
               "X.b.x = 5;", "%0d", "X.b.x", "5", "'{a: 2, b: '{x: 6}}", "2 6",
               "'{a: 2, b: '{x: 7}}", "2 7"),
}
NAMINGS = ("method", "handle", "chain")


def source(shape, naming):
    typedef, write, fmt, member, shown, init, init_shown, pattern, pattern_shown = SHAPES[shape]
    m = lambda x: member.replace("X", x)
    lines = ["class item; int id; function new(int i); id = i; endfunction endclass", typedef,
             "function automatic int sum(s_t s); return s.a + 1; endfunction",
             "function automatic void set_out(output s_t s); s.a = 8; endfunction",
             "function automatic void bump(inout s_t s); s.a = s.a + 10; endfunction",
             "class holder;", "  int first = 1;", "  s_t p;", f"  s_t q = {init};",
             "  int last = 3;", "  holder next;"]
    if naming == "method":
        P, Q, H = "p", "q", "this"
        lines.append("  function void run(item it);")
    elif naming == "handle":
        P, Q, H = "h.p", "h.q", "h"
    else:
        P, Q, H = "h.next.p", "h.next.q", "h.next"
    body, out = [], []
    body.append(f"{P}.a = 1; " + write.replace("X", P))
    body.append(f'$display("member %0d {fmt}", {P}.a, {m(P)});')
    out.append(f"member 1 {shown}")
    body.append(f'$display("init %0d {fmt}", {Q}.a, {m(Q)});')
    out.append("init " + init_shown)
    body.append(f"t = {P}; t.a = 4; {Q} = t;")
    body.append(f'$display("whole %0d %0d", {P}.a, {Q}.a);')
    out.append("whole 1 4")
    body.append(f"{P} = {pattern};")
    body.append(f'$display("pattern %0d {fmt}", {P}.a, {m(P)});')
    out.append("pattern " + pattern_shown)
    body.append(f'$display("compare %0d %0d", {P} == {Q}, {P} == {P});')
    out.append("compare 0 1")
    body.append(f'$display("by value %0d", sum({P}));')
    out.append("by value 3")
    body.append(f"set_out({P}); bump({P});")
    body.append(f'$display("out %0d", {P}.a);')
    out.append("out 18")
    body.append(f"c = new {H}; c.p.a = 99;")
    body.append(f'$display("copy %0d %0d", {P}.a, c.p.a);')
    out.append("copy 18 99")
    body.append(f'$display("neighbours %0d %0d", {H}.first, {H}.last);')
    out.append("neighbours 1 3")
    locals_ = ["s_t t;", "holder c;"]
    if naming == "method":
        lines += [f"    {s}" for s in locals_ + body]
        lines += ["  endfunction", "endclass", "module top;", "  holder h; item it;",
                  "  initial begin it = new(7); h = new; h.run(it); end", "endmodule"]
    else:
        lines += ["endclass", "module top;", "  holder h; item it;", "  initial begin"]
        lines += [f"    {s}" for s in locals_]
        lines += ["    it = new(7); h = new; h.next = new;"]
        lines += [f"    {s}" for s in body] + ["  end", "endmodule"]
    return lines, out


def files():
    out = {}
    for shape, naming in itertools.product(SHAPES, NAMINGS):
        name = f"{PREFIX}{shape}_{naming}"
        lines, expected = source(shape, naming)
        where = {"method": "unqualified inside a method", "handle": "through a handle",
                 "chain": "through a chain of handles"}[naming]
        header = ["/*", f":name: {name}",
                  f":description: an unpacked structure ({shape} members) held by a class "
                  f"property and named {where}: members, whole values, initializer, copies "
                  "and arguments",
                  ":tags: class struct", ":type: simulation",
                  ":lrm: 1800-2023 7.2 8.4 8.7 8.12 13.5", ":oracle: spec", ":spec_check: ai",
                  ":fourstate: yes", ":nondeterministic: no",
                  f":generator: gen_class_struct_property_matrix.py@{VERSION}",
                  ":top_module: top", f":expected_stdout: @{name}.expected", "*/",
                  "// Generated by tools/gen_class_struct_property_matrix.py; change the "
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
