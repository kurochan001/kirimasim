#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of $cast into elements of containers (P5.1;
1800-2023 6.24.2, 7.8.7, 8.16; TEST_SUITE.md, "Mechanism matrix").

  tools/gen_cast_element_matrix.py           # writes the files
  tools/gen_cast_element_matrix.py --check   # exit 1 if a file differs

The rules (6.24.2, 8.16; VALUE_SEMANTICS.md 7.4): $cast assigns its source
to the destination when the assignment is valid; as a function it returns
1, or 0 leaving the destination unchanged. An element of an associative
array comes into being when it is written (7.8.7), so a failed cast makes
no entry. The destination, its index or key included, is captured before
the source is evaluated: a source that changes the index variable does
not move the destination.

The axes: the destination (an element of a queue, of a dynamic array, of
an associative array with int keys, with string keys, and of an
associative array that is a class property reached through a handle) x
the cast (a class handle as a function, a class handle as a task, an
enumeration as a function). Each design casts once with an invalid
source where the form allows it, once with a valid one, and once with a
source that moves the index variable. All are simulation tests in
tests/suite/proc/.
"""

import argparse
import itertools
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "proc"
PREFIX = "cast_element_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

DESTINATIONS = ("queue", "dynamic", "assoc_int", "assoc_string", "assoc_property")
CASTS = ("class_function", "class_task", "enum_function")


def source(destination, cast):
    klass = cast.startswith("class")
    element = "derived" if klass else "color_t"
    first, moved = {"assoc_string": ('"k"', '"z"')}.get(
        destination, ("0", "1") if destination in ("queue", "dynamic") else ("3", "4"))
    key_type = "string" if destination == "assoc_string" else "int"
    container = "h.m" if destination == "assoc_property" else "m"
    lines = ["typedef enum {red, green, blue} color_t;", "class base; endclass",
             "class derived extends base; endclass",
             f"class holder; {element} m[int]; endclass", "module top;",
             f"  {key_type} k = {first};", "  base b, plain; holder h = new;"]
    if destination == "queue":
        lines.append(f"  {element} m[$];")
    elif destination == "dynamic":
        lines.append(f"  {element} m[];")
    elif destination in ("assoc_int", "assoc_string"):
        lines.append(f"  {element} m[{key_type}];")
    if klass:
        lines.append("  function base bump(); k = %s; return b; endfunction" % moved)
    else:
        lines.append("  function int bump(); k = %s; return 2; endfunction" % moved)
    lines += ["  initial begin", "    int r; derived x;", "    x = new; b = x; plain = new;"]
    empty = "null" if klass else "red"
    if destination == "queue":
        lines.append(f"    m.push_back({empty}); m.push_back({empty});")
    elif destination == "dynamic":
        lines.append("    m = new[2];")
    size = f"{container}.size()" if destination in ("queue", "dynamic") else f"{container}.num()"
    before = 2 if destination in ("queue", "dynamic") else 0
    after = 2 if destination in ("queue", "dynamic") else 1
    D = f"{container}[k]"
    good = "b" if klass else "2"
    same = f"{D} == b" if klass else f"{D} == blue"
    if destination in ("queue", "dynamic"):
        placed = (f"{container}[{first}] == b && {container}[{moved}] == null" if klass else
                  f"{container}[{first}] == blue && {container}[{moved}] == red")
    else:
        placed = f"{container}.exists({first}) && !{container}.exists({moved})"
    expected = []
    if cast != "class_task":
        bad = "plain" if klass else "5"
        lines.append(f"    r = $cast({D}, {bad}); $display(\"fail %0d %0d\", r, {size});")
        expected.append(f"fail 0 {before}")
        lines.append(f"    r = $cast({D}, {good}); $display(\"ok %0d %0d %0d\", r, {size}, {same});")
        expected.append(f"ok 1 {after} 1")
        lines.append(f"    r = $cast({D}, bump()); $display(\"order %0d %0d\", r, {placed});")
        expected.append("order 1 1")
    else:
        lines.append(f"    $cast({D}, {good}); $display(\"ok %0d %0d\", {size}, {same});")
        expected.append(f"ok {after} 1")
        lines.append(f"    $cast({D}, bump()); $display(\"order %0d\", {placed});")
        expected.append("order 1")
    lines += ["  end", "endmodule"]
    return lines, expected


def header(name, description):
    return ["/*", f":name: {name}", f":description: {description}", ":tags: proc class cast",
            ":type: simulation", ":lrm: 1800-2023 6.24.2 7.8.7 8.16", ":oracle: spec",
            ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
            f":generator: gen_cast_element_matrix.py@{VERSION}", ":top_module: top",
            f":expected_stdout: @{name}.expected", "*/",
            "// Generated by tools/gen_cast_element_matrix.py; change the generator, not this "
            "file."]


def files():
    out = {}
    for destination, cast in itertools.product(DESTINATIONS, CASTS):
        name = f"{PREFIX}{cast}_{destination}"
        lines, expected = source(destination, cast)
        where = {"queue": "an element of a queue", "dynamic": "an element of a dynamic array",
                 "assoc_int": "an element of an associative array with int keys",
                 "assoc_string": "an element of an associative array with string keys",
                 "assoc_property": "an element of an associative array property"}[destination]
        what = {"class_function": "$cast of a class handle as a function",
                "class_task": "$cast of a class handle as a task",
                "enum_function": "$cast to an enumeration as a function"}[cast]
        out[f"{name}.sv"] = "\n".join(header(name, f"{what} into {where}") + lines) + "\n"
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
