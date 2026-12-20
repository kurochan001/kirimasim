#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of associative arrays whose index class leads to an
array of the same type (7.8.3, 7.9.9, 8.27; TEST_SUITE.md, "Mechanism matrix").

  tools/gen_associative_recursive_key_matrix.py           # writes the files
  tools/gen_associative_recursive_key_matrix.py --check   # exit 1 if a file differs

Two arrays with the same index type and the same element type have one type
(7.9.9), wherever they are declared. An index class can hold such an array
itself, as a class can be used before its definition (8.27).

The axes:
- the elements: bits, handles of the index class, queues, arrays of the same
  index class, records, and a fixed-size array of such arrays;
- what holds the second array: the index class, its base class, or a class
  that one of its properties refers to;
- the variable that is declared first: the one with the first array or the
  index object;
- the place of the first array: a class property or a variable of a module.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SUITE = ROOT / "tests" / "suite" / "containers"
PREFIX = "associative_recursive_key_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

# name: (the declaration of an array N, its dimension before the index, the
# statement that makes the entry of k, a value of the entry, and its value)
ELEMENTS = {
    "bit": ("bit {N}[Key]", "", "{A}[k] = 1;", "{A}[k]", "1"),
    "handle": ("Key {N}[Key]", "", "{A}[k] = l;", "{A}[k] == l", "1"),
    "queue": ("int {N}[Key][$]", "", "{A}[k].push_back(7);", "{A}[k][0]", "7"),
    "nested": ("bit {N}[Key][Key]", "", "{A}[k][l] = 1;", "{A}[k][l]", "1"),
    "record": ("record_t {N}[Key]", "", "{A}[k] = '{{7, \"seven\"}};", "{A}[k].n", "7"),
    "fixed": ("bit {N}[2][Key]", "[1]", "{A}[k] = 1;", "{A}[k]", "1"),
}
# name: (the classes, the path from the index object to the second array)
HOLDERS = {
    "itself": ("class Key; {B}; endclass", "k.other"),
    "base": ("class Parent; {B}; endclass\n  class Key extends Parent; endclass", "k.other"),
    "reached": ("class Link; {B}; endclass\n"
                "  class Key; Link link = new; endclass", "k.link.other"),
}


def design(element, holder, first, place):
    declaration, dimension, write, read, value = ELEMENTS[element]
    classes, second = HOLDERS[holder]
    one = "s.seen" if place == "property" else "seen"
    a, b = one + dimension, second + dimension
    variables = [declaration.format(N="seen") + ";"]
    if place == "property":
        variables = ["automatic Store s = new;"]
    keys = ["automatic Key k = new;", "automatic Key l = new;"]
    variables = variables + keys if first == "array" else keys + variables
    lines = ["module top;", "  typedef class Key;", "  typedef struct { int n; string s; } record_t;"]
    if place == "property":
        lines.append(f"  class Store; {declaration.format(N='seen')}; endclass")
    lines.append("  " + classes.format(B=declaration.format(N="other")))
    if place != "property" and first == "array":
        # A variable of the module is there before the variables of a block.
        lines.append("  " + variables.pop(0))
    elif place != "property":
        variables.pop()
        lines += ["  Key early = new;  // its class comes before the array",
                  f"  {declaration.format(N='seen')};"]
    steps = [(write.format(A=a), None),
             (f'$display("entries %0d %0d", {a}.num(), {a}.exists(k));', "entries 1 1"),
             (f'$display("value %0d", {read.format(A=a)});', f"value {value}"),
             (f"{second} = {one};", None),
             (f"{a}.delete(k);", None),
             (f'$display("deleted %0d %0d", {a}.num(), {a}.exists(k));', "deleted 0 0"),
             (f'$display("copy %0d %0d", {b}.num(), {read.format(A=b)});', f"copy 1 {value}"),
             (f"{one} = {second};", None),
             (f'$display("back %0d %0d", {a}.num(), {read.format(A=a)});', f"back 1 {value}")]
    lines += ["  initial begin", *(f"    {v}" for v in variables), *(f"    {c}" for c, _ in steps),
              "  end", "endmodule"]
    return lines, [e for _, e in steps if e]


def files():
    out = {}
    for element in ELEMENTS:
        for holder in HOLDERS:
            for place in ("property", "variable"):
                for first in ("array", "key"):
                    name = f"{PREFIX}{element}_{holder}_{place}_{first}"
                    lines, expected = design(element, holder, first, place)
                    title = (f"an associative array of the kind '{element}' as a {place}; "
                             f"{'the index class itself' if holder == 'itself' else holder} has "
                             f"one of the same type, the {first} is declared first")
                    head = ["/*", f":name: {name}", f":description: {title}", ":tags: containers",
                            ":type: simulation", ":lrm: 1800-2023 7.8.3 7.8.7 7.9.9 8.27",
                            ":oracle: spec", ":spec_check: ai", ":fourstate: no",
                            ":nondeterministic: no", ":issue: 330",
                            f":generator: gen_associative_recursive_key_matrix.py@{VERSION}",
                            ":top_module: top", f":expected_stdout: @{name}.expected", "*/",
                            "// Generated by tools/gen_associative_recursive_key_matrix.py; change "
                            "the generator, not this file."]
                    out[f"{name}.sv"] = "\n".join(head + lines) + "\n"
                    out[f"{name}.expected"] = "\n".join(expected) + "\n"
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
