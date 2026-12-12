#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of member defaults in a class property that is an
unpacked structure (docs/notes/struct-container-defaults-proposal.md, "Class
properties"; TEST_SUITE.md, "Mechanism matrix").

  tools/gen_class_struct_default_matrix.py           # writes the files
  tools/gen_class_struct_default_matrix.py --check   # exit 1 if a file differs

The rules (1800-2023): a member's declared initial value is its default
(7.2.2), and a member without one has its type's default (Table 7-1: x for
four-state, 0 for two-state, 0.0 for reals, null for handles, "" for
strings); a nested structure's own defaults hold unless the enclosing
member's initializer replaces them, and a variable's own initializer
replaces the defaults of its type (7.2.2). Constructing an object first
runs its base's construction, then gives each property of the class its
initial value, which for a structure without an initializer is the
default of its type, and only then runs the rest of the constructor (8.7):
a body that reads the property sees the defaults, and a write in it
replaces only what it writes; a property initializer of a derived class
sees its base's properties already set (8.7, 8.15). Every object made has
them, whatever an earlier object holds. A shallow copy (new h) copies the
property's values (8.12). A static property is set the same way, once,
with no object (8.9). An instance constant without an initializer has the
defaults too (8.19).

One structure holds every kind of member: a two-state member with a default
other than 0, a four-state member whose default has x and z bits, a
four-state member without a default, a two-state member whose default is 0,
an enumeration, a nested structure with a default of its own, a nested
structure whose own initializer overrides that default, a class handle
whose default is null, a string without a default, a string whose default
is "" and one whose default is not, a real and a shortreal.

The axes: how the property comes to be (new of the class; new of a class
derived from the one that holds it, with the implicit constructor and with
an explicit one whose base property is read by its own property's
initializer; a constructor that reads the property before it writes it; a
constructor that writes one member; the property's own initializer; a
shallow copy; a second object after the first was changed; an instance
constant; a static property) x how it is read (members through the handle,
members unqualified in a method, the whole structure copied into a
variable that held other values). All are simulation tests in
tests/suite/proc/.
"""

import argparse
import itertools
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "proc"
PREFIX = "class_struct_default_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

DECLARATIONS = [
    "class obj_c; endclass",
    "typedef enum bit [1:0] {RED, GREEN, BLUE} color_e;",
    "typedef struct { int k = 7; bit [3:0] j; } inner_t;",
    "typedef struct {",
    "  bit [7:0] b = 8'd5;",
    "  logic [3:0] l = 4'b1x0z;",
    "  logic [3:0] u;",
    "  int z = 0;",
    "  color_e c = BLUE;",
    "  inner_t i1;",
    "  inner_t i2 = '{k: 9, j: 4'd3};",
    "  obj_c h = null;",
    "  string s;",
    "  string e = \"\";",
    "  string t = \"dd\";",
    "  real r = 1.5;",
    "  shortreal f = 2.25;",
    "} rec_t;",
]

# The members as the display prints them, in order: (name, format).
MEMBERS = [("b", "%0d"), ("l", "%b"), ("u", "%b"), ("z", "%0d"), ("c", "%0d"),
           ("i1.k", "%0d"), ("i1.j", "%0d"), ("i2.k", "%0d"), ("i2.j", "%0d"),
           ("h", "%0d"), ("s", "[%s]"), ("e", "[%s]"), ("t", "[%s]"), ("r", "%0.2f"),
           ("f", "%0.2f")]

# Every member's default: 7.2.2 for the declared ones, Table 7-1 for the
# others (u: x; i1.j: 0; s: ""). The handle shows as h == null. The
# enumeration's BLUE is 2 (6.19). i1 has inner_t's own defaults; i2's
# initializer replaces them (7.2.2).
DEFAULT = {"b": "5", "l": "1x0z", "u": "xxxx", "z": "0", "c": "2", "i1.k": "7", "i1.j": "0",
           "i2.k": "9", "i2.j": "3", "h": "1", "s": "[]", "e": "[]", "t": "[dd]",
           "r": "1.50", "f": "2.25"}
# A value given as a whole: every member has a value of its own.
GIVEN_PATTERN = ("'{b: 8'd1, l: 4'b0011, u: 4'b0110, z: 4, c: RED, i1: '{k: 2, j: 4'd1}, "
                 "i2: '{k: 3, j: 4'd2}, h: null, s: \"g\", e: \"h\", t: \"i\", r: 0.5, "
                 "f: 0.75}")
GIVEN = {"b": "1", "l": "0011", "u": "0110", "z": "4", "c": "0", "i1.k": "2", "i1.j": "1",
         "i2.k": "3", "i2.j": "2", "h": "1", "s": "[g]", "e": "[h]", "t": "[i]", "r": "0.50",
         "f": "0.75"}
# What the variable of the whole read holds before the copy; never shown.
OTHER_PATTERN = ("'{b: 8'd2, l: 4'b0101, u: 4'b1010, z: 6, c: GREEN, i1: '{k: 3, j: 4'd4}, "
                 "i2: '{k: 5, j: 4'd6}, h: null, s: \"o\", e: \"p\", t: \"q\", r: 0.25, "
                 "f: 0.125}")


def with_(base, **changes):
    out = dict(base)
    out.update({k.replace("__", "."): v for k, v in changes.items()})
    return out


class Way:
    """How the property comes to be: the property's declaration, the rest of
    the holder class, the classes after it, the class of the handle o, the
    module's statements that make o (none for a static property), the
    lines they print, and the property's values."""

    def __init__(self, lrm, title, values, declaration="rec_t p;", members=(), after=(),
                 handle="holder", make=("o = new;",), shown=(), static=False):
        self.lrm, self.title, self.values = lrm, title, values
        self.declaration, self.members, self.after = declaration, list(members), list(after)
        self.handle, self.make, self.shown, self.static = handle, list(make), list(shown), static


WAYS = {
    "new": Way("8.7", "in an object made by new", DEFAULT),
    "derived": Way("8.7 8.13", "of a base class, in an object of a derived class made by new",
                   DEFAULT,
                   after=["class derived extends holder;", "  int own = 1;", "endclass"],
                   handle="derived"),
    "derived_explicit": Way(
        "8.7 8.13 8.15",
        "of a base class, which a derived class's initializer and constructor read",
        DEFAULT,
        after=["class derived extends holder;", "  int seen = p.i1.k;",
               "  function new();", "    super.new();", "    seen = seen + p.b;",
               "  endfunction", "endclass"],
        handle="derived", shown=[("$display(\"%0d\", o.seen);", "12")]),
    "constructor_read": Way(
        "8.7", "read by the constructor before it writes a member", with_(DEFAULT, b="1"),
        members=["int seen;", "function new();", "  seen = p.b + p.i2.k;", "  p.b = 8'd1;",
                 "endfunction"],
        shown=[("$display(\"%0d\", o.seen);", "14")]),
    "constructor_write": Way(
        "8.7", "whose member without a default the constructor writes",
        with_(DEFAULT, u="0110"),
        members=["function new();", "  p.u = 4'b0110;", "endfunction"]),
    "own_initializer": Way("7.2.2 8.7", "with an initializer of its own", GIVEN,
                           declaration=f"rec_t p = {GIVEN_PATTERN};"),
    "shallow_copy": Way(
        "8.7 8.12", "copied by new from an object with one member changed",
        with_(DEFAULT, b="1"),
        make=["a = new;", "a.p.b = 8'd1;", "o = new a;", "a.p.z = 3;"]),
    "second_object": Way(
        "8.7", "of a second object made after the first one's was changed", DEFAULT,
        make=["a = new;", "a.p.b = 8'd1;", "a.p.i1.k = 4;", "o = new;"]),
    "const": Way("8.7 8.19", "declared const without an initializer", DEFAULT,
                 declaration="const rec_t p;"),
    "static": Way("8.9", "declared static", DEFAULT, declaration="static rec_t p;",
                  make=(), static=True),
}

READS = {"handle": "through the handle", "method": "unqualified in a method",
         "whole": "as a whole copied into a variable"}


def display(element):
    fmt = " ".join(f for _, f in MEMBERS)
    args = ", ".join(f"{element}.h == null" if n == "h" else f"{element}.{n}"
                     for n, _ in MEMBERS)
    return f'$display("{fmt}", {args});'


def line(values):
    return " ".join(values[n] for n, _ in MEMBERS)


def source(way, read):
    lines = list(DECLARATIONS) + ["class holder;", f"  {way.declaration}"]
    lines += [f"  {m}" for m in way.members]
    if read == "method":
        lines += ["  " + ("static " if way.static else "") + "function void show();",
                  f"    {display('p')}", "  endfunction"]
    lines += ["endclass"] + way.after
    lines += ["module top;"]
    target = "holder::p" if way.static else "o.p"
    if not way.static:
        lines += [f"  {way.handle} o;"] + (["  holder a;"] if "a = new;" in way.make else [])
    if read == "whole":
        lines += ["  rec_t x;"]
    lines += ["  initial begin"] + [f"    {s}" for s in way.make]
    lines += [f"    {s}" for s, _ in way.shown]
    if read == "handle":
        lines += [f"    {display(target)}"]
    elif read == "method":
        lines += ["    holder::show();" if way.static else "    o.show();"]
    else:
        lines += [f"    x = {OTHER_PATTERN};", f"    x = {target};", f"    {display('x')}"]
    lines += ["  end", "endmodule"]
    return lines


def files():
    out = {}
    for (way_name, way), read in itertools.product(WAYS.items(), READS):
        name = f"{PREFIX}{way_name}_{read}"
        header = ["/*", f":name: {name}",
                  f":description: member defaults in a class property of an unpacked structure "
                  f"{way.title}, read {READS[read]}",
                  ":tags: class struct", ":type: simulation",
                  f":lrm: 1800-2023 7.2.2 {way.lrm} Table 7-1", ":oracle: spec",
                  ":spec_check: ai", ":fourstate: yes", ":nondeterministic: no",
                  ":issue: 203", f":generator: gen_class_struct_default_matrix.py@{VERSION}",
                  ":top_module: top", f":expected_stdout: @{name}.expected", "*/",
                  "// Generated by tools/gen_class_struct_default_matrix.py; change the "
                  "generator, not this file."]
        out[f"{name}.sv"] = "\n".join(header + source(way, read)) + "\n"
        expected = [shown for _, shown in way.shown] + [line(way.values)]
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
