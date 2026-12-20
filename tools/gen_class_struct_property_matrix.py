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

Bits of a member are written like those of a variable (7.2, 11.5.1; issue
324): the other bits and the other members keep their values, and a position
outside the member or with X bits writes nothing (VALUE_SEMANTICS.md 3.11).

The axes: the structure (integral members, with a string, with a class
handle, with a nested structure) x how the property is named (unqualified
inside a method, through a handle, through a chain of handles); and for the
bits, where the member is (MEMBERS) x the same names, with each way to write
them (WRITES) in every file. All are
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


# The member whose bits are written, from the object: what its place is, and
# the expression.
MEMBERS = {
    "member": ("a member", "p.b"),
    "nested": ("a member of a structure inside", "p.in.b"),
    "array": ("an element of an array inside", "p.a[i].b"),
    "element": ("a member of an element of an array of structures", "r[i].b"),
    "packed": ("an element of a packed array inside", "p.w[i]"),
    "queue": ("an element of a queue inside", "p.q[i]"),
}


def put(value, low, width, bits):
    """The member after a write of `width` bits at `low`; those outside it are lost."""
    for k in range(width):
        if 0 <= low + k < 8:
            value = value & ~(1 << (low + k)) | (bits >> k & 1) << (low + k)
    return value


# What is written, the statement with the member as M, and the value after it
# from the value before. n is 5 and x has X bits.
WRITES = [
    ("part", "M[3:0] = 4'h9;", lambda v: put(v, 0, 4, 9)),
    ("bit", "M[0] = 1'b0;", lambda v: put(v, 0, 1, 0)),
    ("bit at a variable", "M[n] = 1'b1;", lambda v: put(v, 5, 1, 1)),
    ("indexed up", "M[n+:2] = 2'b10;", lambda v: put(v, 5, 2, 2)),
    ("indexed down", "M[n-:3] = 3'b011;", lambda v: put(v, 3, 3, 3)),
    ("partly outside", "M[n+1+:4] = 4'b0110;", lambda v: put(v, 6, 4, 6)),
    ("outside", "M[n+3] = 1'b1;", lambda v: v),
    ("unknown", "M[x] = 1'b1;", lambda v: v),
    ("operator", "M[7:4] += 4'h3;", lambda v: put(v, 4, 4, (v >> 4) + 3)),
    ("increment", "M[2:0]++;", lambda v: put(v, 0, 3, (v & 7) + 1)),
    ("concatenation", "{other, M[6:5]} = 3'b110;", lambda v: put(v, 5, 2, 2)),
    ("output", "give(M[4:1]);", lambda v: put(v, 1, 4, 12)),
    ("inout", "turn(M[7:4]);", lambda v: put(v, 4, 4, ~(v >> 4))),
    ("scanned", 'void\'($sscanf("a", "%h", M[3:0]));', lambda v: put(v, 0, 4, 10)),
]


def bits_source(member, naming):
    lines = ["typedef struct { logic [7:0] b; } in_t;",
             "typedef struct { int first; logic [7:0] b; in_t in; in_t a[2]; logic [2:0][7:0] w; "
             "logic [7:0] q[$]; int last; } s_t;",
             "function automatic void give(output logic [3:0] z); z = 4'hc; endfunction",
             "function automatic void turn(inout logic [3:0] z); z = ~z; endfunction",
             "class holder;", "  s_t p;", "  s_t r[2];", "  holder next;"]
    home = {"method": "", "handle": "h.", "chain": "h.next."}[naming]
    path = home + MEMBERS[member][1]
    value, body, out = 0x50, [], []
    body.append("automatic int i = 1, n = 5; automatic logic [2:0] x = 3'b0x1; "
                "automatic logic other;")
    body.append(f"{home}p.q = '{{0, 0, 0}}; {home}p.first = 11; {home}p.last = 12;")
    body.append(f"{path} = 8'h50;")
    for label, statement, after in WRITES:
        if member == "packed" and label in ("indexed up", "indexed down", "partly outside"):
            continue  # A part at a variable of an element at a variable is not supported yet.
        body.append(f'{statement.replace("M", path)} $display("{label} %b", {path});')
        value = after(value) & 0xff
        out.append(f"{label} {value:08b}")
    # Nothing beside the member has changed.
    rest = {"p.b": "p.b", "p.in.b": "p.in.b", "p.a[1].b": "p.a[1].b", "r[1].b": "r[1].b",
            "p.w[1]": "p.w[1]", "p.q[1]": "p.q[1]"}
    del rest[MEMBERS[member][1].replace("[i]", "[1]")]
    quiet = [f"{home}{r}" for r in rest if r.startswith("p.q")]
    unknown = [f"{home}{r}" for r in rest if not r.startswith("p.q")]
    body.append(f'$display("beside %0d %0d %0d", {home}p.first, {home}p.last, '
                f"$isunknown({{{', '.join(unknown)}}}));")
    out.append("beside 11 12 1")
    for q in quiet:
        body.append(f'$display("queue %h", {q});')
        out.append("queue 00")
    if naming == "method":
        lines += ["  function void run();", *(f"    {s}" for s in body), "  endfunction",
                  "endclass", "module top;", "  holder h;",
                  "  initial begin h = new; h.run(); end", "endmodule"]
    else:
        lines += ["endclass", "module top;", "  holder h;", "  initial begin", f"    {body[0]}",
                  "    h = new; h.next = new;", *(f"    {s}" for s in body[1:]), "  end",
                  "endmodule"]
    return lines, out


def files():
    out = {}
    for shape, naming in (*itertools.product(SHAPES, NAMINGS),
                          *itertools.product((f"bits_{m}" for m in MEMBERS), NAMINGS)):
        name = f"{PREFIX}{shape}_{naming}"
        bits = shape.removeprefix("bits_") if shape.startswith("bits_") else None
        lines, expected = bits_source(bits, naming) if bits else source(shape, naming)
        where = {"method": "unqualified inside a method", "handle": "through a handle",
                 "chain": "through a chain of handles"}[naming]
        what = (f"bits of {MEMBERS[bits][0]} of an unpacked structure held by a class property "
                f"and named {where}: each way to write them" if bits else
                f"an unpacked structure ({shape} members) held by a class property and named "
                f"{where}: members, whole values, initializer, copies and arguments")
        header = ["/*", f":name: {name}", f":description: {what}",
                  ":tags: class struct", ":type: simulation",
                  ":lrm: 1800-2023 " + ("7.2 8.4 11.4.1 11.4.2 11.5.1 13.5" if bits else
                                        "7.2 8.4 8.7 8.12 13.5"),
                  ":oracle: spec", ":spec_check: ai",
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
