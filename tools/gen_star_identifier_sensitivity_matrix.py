#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix tests of the identifiers that @* adds for selects
from unpacked arrays and structures, of TEST_SUITE.md ("Mechanism
matrix"), in tests/suite/proc/.

  tools/gen_star_identifier_sensitivity_matrix.py           # writes the files
  tools/gen_star_identifier_sensitivity_matrix.py --check   # exit 1 if a file differs from what it would write

@* adds every identifier of a net or variable that the statement reads,
in the statement and in the arguments of the subroutines it calls, but
not in their bodies (9.4.2.2, 9.2.2.2.2; SCHEDULER_SPEC.md 9.2). The
identifier is the whole variable: unlike the longest static prefix of
always_comb, a select from an array or a structure makes the block wait
for a change anywhere in the variable, in the other members and the
other elements too.

The axes: where the select is read (in the block, as the argument of a
function, in the body of a function the block calls with the index
only); and the shape of the select (a structure, an array of
structures with an index that is a constant or not, nested structures,
two dimensions, an array member, inside a structure, packed structures,
members of other types, a whole element copied, a plain array of two
dimensions), and where the variable is and how it is named (a variable
of the module, of a package, of an interface, of a generate block, a
hierarchical name). Each test changes one element or member at a time
and prints how many times the block has run: one more for each change
when the select is read in the block or in an argument, none when it is
read only in the body of a function.

The expected outputs follow from the rules above, computed below.
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / "tests" / "suite" / "proc"
PREFIX = "star_identifier_sensitivity_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

PAIR = "typedef struct {logic [7:0] f; logic [7:0] g;} pair_t;"
OUTER = "typedef struct {logic [7:0] h; pair_t in;} outer_t;"
ARRM = "typedef struct {logic [7:0] k; logic [7:0] m [0:1];} arrm_t;"
# (name, the declarations, the select with {i} for the index that is not a
# constant, the variable, the changes in order: (what is assigned, the
# value when it is not a byte), what stands before the module, the type of
# what is read when it is not a byte)
SHAPES = [
    ("structure", [PAIR, "pair_t s;"], "s.f", "s", [("s.g",), ("s.f",)]),
    ("member", [PAIR, "pair_t arr [0:1];"], "arr[{i}].f", "arr",
     [("arr[0].g",), ("arr[1].g",), ("arr[1].f",)]),
    ("member_static", [PAIR, "pair_t arr [0:1];"], "arr[0].f", "arr",
     [("arr[0].g",), ("arr[1].f",), ("arr[1].g",), ("arr[0].f",)]),
    ("nested_member_static", [PAIR, OUTER, "outer_t o [0:1];"], "o[1].in.f", "o",
     [("o[1].h",), ("o[1].in.g",), ("o[0].in.f",)]),
    ("second_index", [PAIR, "pair_t a2 [0:1][0:1];"], "a2[0][{i}].f", "a2",
     [("a2[0][1].g",), ("a2[1][0].f",), ("a2[1][1].g",)]),
    ("array_member_inner", [ARRM, "arrm_t am [0:1];"], "am[1].m[{i}]", "am",
     [("am[1].k",), ("am[0].m[0]",), ("am[0].k",)]),
    ("inside_structure", [PAIR, "struct {logic [7:0] z; pair_t ps [0:1];} s;"], "s.ps[{i}].f",
     "s", [("s.z",), ("s.ps[1].g",)]),
    ("packed_member", ["typedef struct packed {logic [7:0] f; logic [7:0] g;} ppair_t;",
                       "ppair_t pa [0:1];"], "pa[{i}].f", "pa", [("pa[0].g",), ("pa[1].g",)]),
    ("plain_array", ["logic [7:0] mem [0:1][0:1];"], "mem[0][{i}]", "mem",
     [("mem[1][0]",), ("mem[1][1]",)]),
    ("mixed_members", ["typedef struct {logic [7:0] f; string s; real r; int n;} mixed_t;",
                       "mixed_t mx [0:1];"], "mx[{i}].f", "mx",
     [("mx[1].s", '"a"'), ("mx[1].r", "1.5"), ("mx[0].n", "3")]),
    ("whole_element", [PAIR, "pair_t arr [0:1];"], "arr[{i}]", "arr",
     [("arr[0].g",), ("arr[1].f",)], [], "pair_t"),
    ("whole_element_second_index", [PAIR, "pair_t a2 [0:1][0:1];"], "a2[0][{i}]", "a2",
     [("a2[1][0].f",), ("a2[1][1].g",)], [], "pair_t"),
    ("whole_nested", [PAIR, OUTER, "outer_t o [0:1];"], "o[{i}].in", "o",
     [("o[0].h",), ("o[1].h",), ("o[1].in.g",)], [], "pair_t"),
    ("package_variable", [], "pk::arr[{i}].f", "pk::arr", [("pk::arr[0].g",), ("pk::arr[1].g",)],
     ["package pk;", f"  {PAIR}", "  pair_t arr [0:1];", "endpackage"]),
    ("interface_member", ["ifc i0();"], "i0.arr[{i}].f", "i0.arr",
     [("i0.arr[0].g",), ("i0.arr[1].g",)],
     ["interface ifc;", f"  {PAIR}", "  pair_t arr [0:1];", "endinterface"]),
    ("generate_block", [PAIR, "if (1) begin : gen", "  pair_t arr [0:1];", "end"],
     "gen.arr[{i}].f", "gen.arr", [("gen.arr[0].g",), ("gen.arr[1].g",)]),
    ("hierarchical_name", [PAIR, "pair_t arr [0:1];"], "top.arr[{i}].f", "top.arr",
     [("arr[0].g",), ("top.arr[1].g",)]),
]
# (name, what the description calls it, whether the changes wake the block)
READS = [("block", "in the block", True),
         ("argument", "as the argument of a function", True),
         ("function", "in the body of a function called with the index", False)]


def header(name, description):
    return [
        "/*",
        f":name: {name}",
        f":description: {description}",
        ":tags: proc",
        ":type: simulation",
        ":lrm: 1800-2023 9.4.2.2 9.2.2.2.2",
        ":oracle: spec",
        ":spec_check: ai",
        ":fourstate: no",
        ":nondeterministic: no",
        f":generator: gen_star_identifier_sensitivity_matrix.py@{VERSION}",
        ":issue: 140",
        ":top_module: top",
        f":expected_stdout: @{name}.expected",
        "*/",
        "// Generated by tools/gen_star_identifier_sensitivity_matrix.py; change the generator, "
        "not this file.",
        "`timescale 1ns/1ns",
    ]


def case(read, shape):
    sname, decls, select, variable, changes = shape[:5]
    before = shape[5] if len(shape) > 5 else []
    result = shape[6] if len(shape) > 6 else "logic [7:0]"
    rname, where, wakes = read
    name = f"{PREFIX}{rname}_{sname}"
    lines = before + ["module top;"] + [f"  {d}" for d in decls]
    lines += ["  int i = 0;", f"  {result} y;", "  int runs;"]
    if rname == "function":
        lines += [f"  function automatic {result} rd(int k);",
                  f"    return {select.format(i='k')};", "  endfunction"]
        value = "rd(i)"
    elif rname == "argument":
        lines += [f"  function automatic {result} pass({result} x);", "    return x;",
                  "  endfunction"]
        value = f"pass({select.format(i='i')})"
    else:
        value = select.format(i="i")
    lines += ["  always @* begin", "    runs++;", f"    y = {value};", "  end", "  initial begin"]
    expected, runs = [], 0
    for n, change in enumerate(changes):
        target = change[0]
        assigned = change[1] if len(change) > 1 else f"8'd{n + 1}"
        runs += int(wakes)
        lines += [f"    #1 {target} = {assigned};",
                  f"    #1 $display(\"{target}: runs=%0d\", runs);"]
        expected.append(f"{target}: runs={runs}")
    lines += ["    $finish;", "  end", "endmodule"]
    description = (f"@* reads {select.format(i='i')} {where}: "
                   + (f"each change of {variable} runs the block" if wakes
                      else "no change of the variable runs the block"))
    return name, header(name, description) + lines, expected


def files():
    out = {}
    for read in READS:
        for shape in SHAPES:
            name, text, expected = case(read, shape)
            out[f"{name}.sv"] = "\n".join(text) + "\n"
            out[f"{name}.expected"] = "\n".join(expected) + "\n"
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    bad = 0
    for name, text in files().items():
        path = OUT / name
        if args.check:
            if not path.exists() or path.read_text(encoding="utf-8") != text:
                print("gen_star_identifier_sensitivity_matrix: "
                      f"{path.relative_to(OUT.parent.parent.parent)} is out of date; run "
                      "tools/gen_star_identifier_sensitivity_matrix.py", file=sys.stderr)
                bad += 1
        else:
            path.write_text(text, encoding="utf-8")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
