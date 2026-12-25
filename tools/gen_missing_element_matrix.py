#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix test of reads of arrays of structures with an index
that names no element of TEST_SUITE.md ("Mechanism matrix") in
tests/suite/arrays/.

  tools/gen_missing_element_matrix.py           # writes the files
  tools/gen_missing_element_matrix.py --check   # exit 1 if a file differs from what it would write

Such a read gives the default of the element's type (7.4.5), and where that
is a structure, of each member: its declared initial value (7.2.2), or else
the default of its own type (Table 7-1; VALUE_SEMANTICS.md 3.11).

The axes: where the array is (a variable of a module, a package, an
interface, also through a virtual interface, a class and an object, an
automatic variable, a constant, an argument by reference, a member of a
structure, an array of such structures, a dimension of an array); the index
(inside, below, above, unknown, high impedance, one whose low bits name an
element, constants and narrow types); and the read (each member alone, a bit
and a part of one, an element of a member at a run-time index, the whole as an
argument, in an assignment, as the value of a function and of a conditional
operator, in a comparison, in a slice and in a continuous assignment).

The expected outputs follow from the rules above, computed below. A
person checks them once for all the tests made from them (TEST_SUITE.md,
"Sampling by people").
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / "tests" / "suite" / "arrays"
NAME = "missing_element_matrix"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

DEFAULT = ["3", "1x0z", "2.5", "dd", "8", "9", "xx", "-7", "0", "1", "z", "2"]


def element(k):
    """The members of the element that the design gives number k."""
    return [str(10 + k), format(k, "04b"), f"{k}.5", f"s{k}", str(20 + k), str(30 + k),
            format(k, "02b"), str(-k), "1", "0", "1", "1"]


def literal(k):
    return (f"'{{{10 + k}, 4'd{k}, {k}.5, \"s{k}\", '{{{20 + k}, {30 + k}}}, 2'd{k}, "
            f"'{{-8'sd{k}, 1'b1, '{{1'b0, 1'b1}}}}, E1}}")


# (name, the element at index I)
PLACES = [
    ("module", "m[I]"),
    ("first_dimension", "t[I][1]"),
    ("second_dimension", "t[1][I]"),
    ("both_dimensions", "t[I][I]"),
    ("package", "pk::m[I]"),
    ("interface", "bus.m[I]"),
    ("virtual_interface", "vi.m[I]"),
    ("static_property", "holder::sm[I]"),
    ("property", "o.m[I]"),
    ("property_dimension", "o.t[1][I]"),
    ("constant", "P[I]"),
    ("array_in_structure", "w.v[I]"),
    ("member_of_element", "wa[I].one"),
    ("array_in_element", "wa[1].v[I]"),
    ("element_in_array", "wa[I].v[1]"),
    ("property_member", "o.wa[I].v[I]"),
    ("automatic", "la[I]"),
    ("automatic_dimension", "lt[1][I]"),
    ("automatic_member", "lw[I].v[I]"),
    ("by_reference", "r[I]"),
    ("reference_member", "rw[1].v[I]"),
]
# Those whose element has number 1 at every index inside.
FIRST = {"element_in_array"}
INDICES = [("1", 1), ("2", 2), ("0", None), ("3", None), ("-1", None), ("'x", None), ("'z", None),
           ("40'h1_0000_0002", None), ("40'sb1x", None)]
# (type of the index, value, the element)
TYPES = [("bit", "1", 1), ("bit", "0", None), ("bit [1:0]", "2", 2), ("bit [1:0]", "3", None),
         ("logic [1:0]", "2'b0x", None), ("logic [1:0]", "2'b01", 1), ("byte", "-2", None),
         ("byte", "2", 2), ("logic signed [1:0]", "2'b10", None), ("logic [1:0]", "2'b10", 2),
         ("logic [69:0]", "70'h20_0000_0000_0000_0001", None), ("logic [69:0]", "70'd1", 1),
         ("longint", "64'h1_0000_0001", None), ("enum_t", "E1", 1), ("integer", "'x", None)]


def reads(place):
    """The statements that print the element, one line each."""
    e = place
    members = ", ".join(f"{e}.{m}" for m in ("a", "b", "r", "s", "f[0]", "f[1]", "n", "i.c", "i.d",
                                             "i.q[1]", "i.q[0]"))
    return [
        ("members", f'$display("%0d %b %0.1f %s %0d %0d %b %0d %b %b %b %0d", {members}, {e}.e);'),
        ("argument", f"$display(\"%s\", text({e}));"),
        ("assignment", f'begin st_t v; v = {e}; $display("%s", text(v)); end'),
        ("conditional", f'$display("%s", text(yes ? {e} : other));'),
        ("comparison", f'begin st_t v; v = {e}; $display("%b %b", {e} === v, {e} === other); end'),
        ("selects", f'$display("%b %b %b %0d %b", {e}.b[3], {e}.b[1:0], {e}.b[j], {e}.f[j], '
                    f"{e}.i.q[j]);"),
    ]


def expected(read, values):
    if read == "comparison":
        return "1 0"
    if read == "selects":
        b = values[1]
        return f"{b[0]} {b[2:]} {b[2]} {values[5]} {values[9]}"
    return " ".join(values)


def files():
    lines, exp = [], []
    body = []
    for name, place in PLACES:
        shown = place.replace("I", "ix")
        for read, statement in reads(shown):
            body.append(f'    $write("%0d {name} {read}: ", number); {statement}')
    for number, (index, k) in enumerate(INDICES):
        lines.append(f"    probe({number}, {index}, lm, lw);")
        for name, _ in PLACES:
            values = element(1 if name in FIRST else k) if k is not None else DEFAULT
            for read, _ in reads(""):
                exp.append(f"{number} {name} {read}: {expected(read, values)}")
    # Indices of other types, and constants.
    for number, (kind, value, k) in enumerate(TYPES):
        values = element(k) if k is not None else DEFAULT
        lines.append(f"    begin automatic {kind} ix = {value};")
        lines.append(f'      $display("type {number}: %s %0d %s", text(m[ix]), m[ix].a, '
                     "text(o.m[ix]));")
        lines.append("    end")
        exp.append(f"type {number}: {' '.join(values)} {values[0]} {' '.join(values)}")
    for number, (index, k) in enumerate(INDICES[:6]):
        values = element(k) if k is not None else DEFAULT
        fixed = index if index != "'x" else "2'bx"
        lines.append(f'    $display("fixed {number}: %s %0d %b %s", text(m[{fixed}]), '
                     f"m[{fixed}].f[1], m[{fixed}].b[0], text(o.t[1][{fixed}]));")
        exp.append(f"fixed {number}: {' '.join(values)} {values[5]} {values[1][3]} "
                   + " ".join(values))
    # A slice that leaves the array, at a run-time position: its elements from
    # the left bound, which is the higher index in m and the lower in pk::m.
    for number, first in enumerate([-1, 0, 1, 2, 3]):
        both = [" ".join(element(k) if k in (1, 2) else DEFAULT) for k in (first, first + 1)]
        for array, held in (("m", both[::-1]), ("pk::m", both)):
            lines.append(f"    at = {first}; s2 = {array}[at +: 2]; "
                         f'$display("slice {number} {array}: %s, %s", text(s2[0]), text(s2[1]));')
            exp.append(f"slice {number} {array}: {held[0]}, {held[1]}")
    # Continuous assignments, which follow the index and the elements.
    for number, (index, k) in enumerate(INDICES):
        values = element(k) if k is not None else DEFAULT
        lines.append(f"    cx = {index}; #1 "
                     f'$display("net {number}: %0d %b %b %0d", na, nb, nq, nf);')
        exp.append(f"net {number}: {values[0]} {values[1]} {values[9]} {values[5]}")
    # A write there changes nothing, and what it reads first is the default.
    lines += ["    ix = 3; m[ix].a = 77; m[ix].b[1] = 1; m[ix] = other; m[ix].f[1]++;",
              '    $display("write: %0d %0d", (m[ix].a += 4), m[ix].a);',
              '    $display("write: %s, %s", text(m[1]), text(m[2]));']
    exp += ["write: 7 3", f"write: {' '.join(element(1))}, {' '.join(element(2))}"]

    types = [
        "  typedef enum { E0, E1, E2 } enum_t;",
        "  typedef struct { byte c = -7; bit d; logic q[1:0] = '{1'b1, 1'bz}; } in_t;",
        "  typedef struct {",
        "    int a = 3; logic [3:0] b = 4'b1x0z; real r = 2.5; string s = \"dd\";",
        "    int f[2] = '{8, 9}; logic [1:0] n; in_t i; enum_t e = E2;",
        "  } st_t;",
        "  typedef struct { int z; st_t v[1:2]; st_t one; } wrap_t;",
        f"  localparam st_t ONE = {literal(1)};",
        f"  localparam st_t TWO = {literal(2)};",
    ]
    fill = lambda a: f"{a}[1] = pk::ONE; {a}[2] = pk::TWO;"
    wrap = lambda a: (f"foreach ({a}[k]) begin {fill(a + '[k].v')} "
                      f"{a}[k].one = k == 1 ? pk::ONE : pk::TWO; end")
    # Both dimensions of t: an element is numbered by the higher index.
    grid = lambda a: (f"{a}[1][1] = pk::ONE; {a}[1][2] = pk::TWO; {a}[2][1] = pk::TWO; "
                      f"{a}[2][2] = pk::TWO;")
    design = [
        "package pk;",
        *types,
        "  st_t m[1:2];",
        "endpackage",
        "interface bus_if;",
        "  pk::st_t m[2:1];",
        "endinterface",
        "module top;",
        "  import pk::*;",
        "  class holder;",
        "    static st_t sm[2:1];",
        "    st_t m[1:2], t[2:1][1:2];",
        "    wrap_t wa[2:1];",
        "  endclass",
        "  localparam st_t P[1:2] = '{ONE, TWO};",
        "  bus_if bus();",
        "  virtual bus_if vi = bus;",
        "  holder o = new;",
        "  st_t m[2:1], t[1:2][2:1], other, s2[2];",
        "  wrap_t w, wa[1:2];",
        "  bit yes = 1;",
        "  int j = 1, at;",
        "  logic signed [39:0] cx, ix;",
        "  int na, nf;",
        "  logic [3:0] nb;",
        "  logic nq;",
        "  assign na = m[cx].a;",
        "  assign nb = m[cx].b;",
        "  assign nq = m[cx].i.q[1];",
        "  always_comb nf = m[cx].f[1];",
        "  function automatic string text(st_t v);",
        '    return $sformatf("%0d %b %0.1f %s %0d %0d %b %0d %b %b %b %0d", v.a, v.b, v.r, v.s,',
        "                     v.f[0], v.f[1], v.n, v.i.c, v.i.d, v.i.q[1], v.i.q[0], v.e);",
        "  endfunction",
        "  task automatic probe(int number, logic signed [39:0] ix, ref st_t r[1:2],",
        "                       ref wrap_t rw[2:1]);",
        "    st_t la[2:1], lt[1:2][1:2];",
        "    wrap_t lw[1:2];",
        f"    {fill('la')} {grid('lt')}",
        f"    {wrap('lw')}",
        *body,
        "  endtask",
        "  st_t lm[1:2];",
        "  wrap_t lw[2:1];",
        "  initial begin",
        "    other = TWO; other.a = 0;",
        f"    {fill('m')} {fill('pk::m')} {fill('bus.m')} {fill('holder::sm')} {fill('o.m')}",
        f"    {fill('lm')} {fill('w.v')} {grid('t')} {grid('o.t')}",
        f"    {wrap('wa')}",
        f"    {wrap('o.wa')}",
        f"    {wrap('lw')}",
        *lines,
        "    $finish;",
        "  end",
        "endmodule",
        "",
    ]
    head = [
        "/*",
        f":name: {NAME}",
        ":description: reads of arrays of structures with an index that names no element give "
        "each member its declared initial value, or else the default of its type, wherever the "
        "array is and however the element is read",
        ":tags: arrays",
        ":type: simulation",
        ":lrm: 1800-2023 7.4.5, 7.2.2, Table 7-1",
        ":oracle: spec",
        ":spec_check: ai",
        ":fourstate: yes",
        ":nondeterministic: no",
        f":generator: gen_missing_element_matrix.py@{VERSION}",
        ":top_module: top",
        f":expected_stdout: @{NAME}.expected",
        "*/",
        "// Generated by tools/gen_missing_element_matrix.py; change the generator, not this file.",
        "`timescale 1ns/1ns",
    ]
    return {f"{NAME}.sv": "\n".join(head + design), f"{NAME}.expected": "\n".join(exp) + "\n"}


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    bad = 0
    for name, text in files().items():
        path = OUT / name
        if args.check:
            if not path.exists() or path.read_text(encoding="utf-8") != text:
                print(f"gen_missing_element_matrix: {path.relative_to(OUT.parent.parent.parent)} "
                      "is out of date; run tools/gen_missing_element_matrix.py", file=sys.stderr)
                bad += 1
        else:
            path.write_text(text, encoding="utf-8")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
