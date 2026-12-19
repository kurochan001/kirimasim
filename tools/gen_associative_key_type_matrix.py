#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of associative arrays whose index types are equivalent
but declared apart (7.9.9, 6.22.1, 6.22.2; TEST_SUITE.md, "Mechanism matrix").

  tools/gen_associative_key_type_matrix.py           # writes the files
  tools/gen_associative_key_type_matrix.py --check   # exit 1 if a file differs

An associative array can be assigned to another one with the same index type
(7.9.9). Types are the same or equivalent by 6.22.1 and 6.22.2, however each
declaration writes them: "byte unsigned" twice, or byte and bit signed [7:0].

The axes:
- the two index types: each predefined type with a sign that is not its own,
  written twice, and pairs of different spellings of one type;
- the use: a blocking and a nonblocking assignment, an initial value, an
  input, output and ref argument, a returned value, an array of unpacked
  structures, and elements that are such arrays themselves.

The illegal neighbours are index types of another sign or number of states.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SUITE = ROOT / "tests" / "suite" / "containers"
PREFIX = "associative_key_type_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

# name: (the first index type, the second, two keys in their order)
PAIRS = {
    "byte_unsigned": ("byte unsigned", "byte unsigned", (1, 200)),
    "shortint_unsigned": ("shortint unsigned", "shortint unsigned", (1, 60000)),
    "int_unsigned": ("int unsigned", "int unsigned", (1, 4000000000)),
    "longint_unsigned": ("longint unsigned", "longint unsigned", (1, 5000000000)),
    "integer_unsigned": ("integer unsigned", "integer unsigned", (1, 4000000000)),
    "time_signed": ("time signed", "time signed", (-5, 7)),
    "int": ("int", "int", (-5, 7)),
    "byte_and_vector": ("byte", "bit signed [7:0]", (-5, 7)),
    "byte_unsigned_and_vector": ("byte unsigned", "bit [7:0]", (1, 200)),
    "int_and_vector": ("int", "bit signed [31:0]", (-5, 7)),
    "integer_and_vector": ("integer", "logic signed [31:0]", (-5, 7)),
    "time_and_vector": ("time", "logic [63:0]", (1, 5000000000)),
    "logic_and_reg": ("logic [3:0]", "reg [3:0]", (1, 9)),
    "other_bounds": ("bit [7:0]", "bit [0:7]", (1, 200)),
    "packed_array": ("bit [1:0][3:0]", "bit [7:0]", (1, 200)),
}

ILLEGAL = {
    "sign": ("byte", "byte unsigned", "an index type of another sign",
             "value of type 'int$[byte]' cannot be assigned to type 'int$[byte unsigned]'"),
    "states": ("int", "integer", "an index type of another number of states",
               "value of type 'int$[int]' cannot be assigned to type 'int$[integer]'"),
}


def simulation(one, two, keys):
    low, high = keys
    print_m = ['foreach (m[i]) $write(" %0d=%0d", i, m[i]);', '$display("");']
    both = f" {low}=5 {high}=6"
    code, expected = [], []

    def step(label, *statements):
        code.extend(["m.delete();", *statements, f'$write("{label}:");', *print_m])
        expected.append(f"{label}:{both}")

    step("blocking", "m = a;")
    step("nonblocking", "m <= a;", "#1;")
    step("initial value", "begin", f"  automatic int v[{two}] = a;", "  m = v;", "end")
    step("input", "by_input(a);")
    step("output", "by_output(m);")
    step("returned", "m = returned();")
    code += ["by_ref(a);", f'$display("ref: %0d %0d", a.size(), a[{low}]);']
    expected.append("ref: 2 15")
    code += [f'ra[{high}] = \'{{7, "seven"}};', "rm = ra;",
             'foreach (rm[i]) $display("records: %0d=%0d %s", i, rm[i].n, rm[i].s);']
    expected.append(f"records: {high}=7 seven")
    code += [f"na[3][{low}] = 8;", "nm = na;",
             'foreach (nm[q, i]) $display("nested: %0d %0d=%0d", q, i, nm[q][i]);']
    expected.append(f"nested: 3 {low}=8")
    lines = ["module top;", "  typedef struct { int n; string s; } rec_t;",
             f"  typedef int map_t[{two}];", f"  int a[{one}];", f"  int m[{two}];",
             f"  rec_t ra[{one}];", f"  rec_t rm[{two}];", f"  int na[int][{one}];",
             f"  int nm[int][{two}];",
             f"  function automatic void by_input(input int v[{two}]);", "    m = v;",
             "  endfunction",
             f"  function automatic void by_output(output int v[{one}]);", "    v = a;",
             "  endfunction",
             f"  function automatic void by_ref(ref int v[{two}]);", f"    v[{low}] += 10;",
             "  endfunction",
             "  function automatic map_t returned();", "    return a;", "  endfunction",
             "  initial begin", f"    a[{high}] = 6;", f"    a[{low}] = 5;",
             *(f"    {c}" for c in code), "  end", "endmodule"]
    return lines, expected


def header(name, title, kind, extra):
    return ["/*", f":name: {PREFIX}{name}", f":description: {title}", ":tags: containers",
            f":type: {kind}", ":lrm: 1800-2023 6.22.1 6.22.2 7.9.9", ":oracle: spec",
            ":spec_check: ai", ":fourstate: no", ":nondeterministic: no", ":issue: 300",
            f":generator: gen_associative_key_type_matrix.py@{VERSION}", ":top_module: top",
            *extra, "*/", "// Generated by tools/gen_associative_key_type_matrix.py; change the "
            "generator, not this file."]


def files():
    out = {}
    for name, (one, two, keys) in PAIRS.items():
        lines, expected = simulation(one, two, keys)
        head = header(name, f"associative arrays indexed by {one} and by {two}", "simulation",
                      [f":expected_stdout: @{PREFIX}{name}.expected"])
        out[f"{PREFIX}{name}.sv"] = "\n".join(head + lines) + "\n"
        out[f"{PREFIX}{name}.expected"] = "\n".join(expected) + "\n"
    for name, (one, two, why, error) in ILLEGAL.items():
        lines = ["module top;", f"  int a[{one}];", f"  int m[{two}];", "  initial m = a;",
                 "endmodule"]
        head = header(f"illegal_{name}", f"illegal: {why} (7.9.9)", "elaboration",
                      [f":should_fail_because: {why} (7.9.9)", ":expected_error: @"])
        line = len(head) + 4
        head[head.index(":expected_error: @")] = f":expected_error: {line}:13: error: {error}"
        out[f"{PREFIX}illegal_{name}.sv"] = "\n".join(head + lines) + "\n"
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
