#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of ref arguments whose actual is a row of an array of
class handles (13.5.2, 7.4.5; TEST_SUITE.md, "Mechanism matrix"), in
tests/suite/proc/.

  tools/gen_ref_handle_row_matrix.py           # writes the files
  tools/gen_ref_handle_row_matrix.py --check   # exit 1 if a file differs

An element of an unpacked array can be passed by reference, and an element of
an array with more than one dimension is an array itself: the argument names
the variables of that row, and no others.

One file for each place that holds the array. The axes in it:
- the bounds of the array, with one or two dimensions left in the row;
- the row: the first, the last, at a constant and at a run-time index;
- the way: const ref, ref, ref passed on as a row of the row, a method, and a
  task that waits.
Each call prints the sum of what the row holds, weighted by the position, as
the subroutine sees it. A ref then puts another object in the row's last
element, and the whole array is printed after it. A model with one number for
each variable gives the expected output.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SUITE = ROOT / "tests" / "suite" / "proc"
PREFIX = "ref_handle_row_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

# name: the dimensions of the array, the rows' own ones last.
SHAPES = {"up": ((0, 2), (0, 1)), "down": ((2, 1), (1, 0)), "offset": ((-1, 1), (3, 5)),
          "deep": ((0, 1), (1, -1), (0, 1)), "single": ((0, 1), (4, 4))}
# name: the title, lines of the module, lines at the start, and the name of
# the array of the shape {s}.
PLACES = {
    "static": ("a static variable", "item {s}{d};", "", "{s}"),
    "automatic": ("an automatic variable", "", "automatic item {s}{d};", "{s}"),
    "interface": ("a variable of an interface instance", "", "", "u.{s}"),
    "member": ("a member of a structure", "", "", "m.{s}"),
}


def span(dim):
    left, right = dim
    return list(range(left, right + 1)) if left <= right else list(range(left, right - 1, -1))


def spell(dims):
    return "".join(f"[{left}:{right}]" for left, right in dims)


def count(dims):
    total = 1
    for dim in dims:
        total *= len(span(dim))
    return total


def subroutines(name, dims):
    """The subroutines that take a row of this shape."""
    row = dims[1:]
    formal = f"item q{spell(row)}"
    index = ", ".join("jkl"[:len(row)])
    last = "".join(f"[{right}]" for _, right in row)
    lines = [f"function automatic void read_{name}(const ref {formal});",
             "  int sum = 0, n = 0;",
             f"  foreach (q[{index}]) begin n++; sum += n * q{''.join(f'[{i}]' for i in 'jkl'[:len(row)])}.id; end",
             '  $write(" %0d", sum);', "endfunction",
             f"function automatic void write_{name}(ref {formal}, input int id);",
             f"  read_{name}(q); q{last} = make(id);", "endfunction",
             f"task automatic wait_{name}(ref {formal}, input int id);",
             f"  #1 read_{name}(q); #1 q{last} = make(id); #1;", "endtask",
             f"class user_{name};",
             f"  task run(ref {formal}, input int id); write_{name}(q, id); endtask", "endclass",
             f"user_{name} by_{name} = new;"]
    if len(row) > 1:
        inner = row[1:]
        end = "".join(f"[{right}]" for _, right in inner)
        lines += [f"function automatic void inner_{name}(ref item q{spell(inner)}, input int id);",
                  "  int sum = 0, n = 0;",
                  "  foreach (q[j]) begin n++; sum += n * q[j].id; end",
                  f'  $write(" %0d", sum); q{end} = make(id);', "endfunction",
                  f"function automatic void pass_{name}(ref {formal}, input int id);",
                  f"  inner_{name}(q[{row[0][1]}], id);", "endfunction"]
    return lines


def body(place, at, name, dims, expected):
    """Every row of the array, passed in every way."""
    n, inner = count(dims), count(dims[1:])
    held = list(range(1, n + 1))
    path = at.format(s=name)
    every = "".join(f"[{v}]" for v in "abc"[:len(dims)])
    names = ", ".join("abc"[:len(dims)])
    lines = [f"n = 0; foreach ({path}[{names}]) begin n++; {path}{every} = make(n); end"]
    fresh = 100

    def call(label, text, changed, weights):
        nonlocal fresh
        fresh += 1
        lines.append(f'$write("{name} {label}:"); {text.format(v=fresh)} $write(" |"); '
                     f'foreach ({path}[{names}]) $write(" %0d", {path}{every}.id); $display;')
        seen = sum(w * held[k] for w, k in weights)
        if changed is not None:
            held[changed] = fresh
        expected.append(f"{name} {label}: {seen} | " + " ".join(map(str, held)))

    for r, value in enumerate(span(dims[0])):
        cells = [(k + 1, r * inner + k) for k in range(inner)]
        end = (r + 1) * inner - 1
        for form, index in (("constant", str(value)), ("variable", "i")):
            actual = f"{path}[{index}]"
            lines.append(f"i = {value};")
            call(f"{value} {form} const ref", f"read_{name}({actual});", None, cells)
            call(f"{value} {form} ref", f"write_{name}({actual}, {{v}});", end, cells)
            call(f"{value} {form} method", f"by_{name}.run({actual}, {{v}});", end, cells)
            call(f"{value} {form} wait", f"wait_{name}({actual}, {{v}});", end, cells)
            if len(dims) > 2:
                part = count(dims[2:])
                first = (r + 1) * inner - part
                call(f"{value} {form} passed on", f"pass_{name}({actual}, {{v}});", end,
                     [(k + 1, first + k) for k in range(part)])
                # A row of a row, named from the caller.
                second = dims[1][0]
                call(f"{value} {form} two indices",
                     f"inner_{name}({actual}[{second}], {{v}});", r * inner + part - 1,
                     [(k + 1, r * inner + k) for k in range(part)])
    return lines


def files():
    out = {}
    for place, (title, module, start, at) in PLACES.items():
        name = PREFIX + place
        expected, lines, items, first = [], [], [], []
        for shape, dims in SHAPES.items():
            d = spell(dims)
            if module:
                items.append(module.format(s=shape, d=d))
            if start:
                first.append(start.format(s=shape, d=d))
            items += subroutines(shape, dims)
            lines += body(place, at, shape, dims, expected)
        held = [f"  item {s}{spell(dims)};" for s, dims in SHAPES.items()]
        unit = ["class item; int id; function new(int n); id = n; endfunction endclass"]
        if place == "interface":
            unit += ["interface bus;", *held, "endinterface"]
            items.insert(0, "bus u();")
        if place == "member":
            items.insert(0, "struct { int h; " + " ".join(h.strip() for h in held) + " } m;")
        out[f"{name}.sv"] = "\n".join([
            "/*", f":name: {name}",
            f":description: rows of arrays of class handles in {title} as ref arguments",
            ":tags: proc arguments classes", ":type: simulation", ":lrm: 1800-2023 13.5.2 7.4.5",
            ":oracle: spec", ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
            f":generator: gen_ref_handle_row_matrix.py@{VERSION}", ":issue: 322",
            ":top_module: top", f":expected_stdout: @{name}.expected", "*/",
            "// Generated by tools/gen_ref_handle_row_matrix.py; change the generator, not this "
            "file.", *unit, "module top;", "  int i, n;",
            "  function automatic item make(int id); item x = new(id); return x; endfunction",
            *(f"  {x}" for x in items), "  initial begin", *(f"    {x}" for x in first + lines),
            "  end", "endmodule"]) + "\n"
        out[f"{name}.expected"] = "\n".join(expected) + "\n"
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    stale = []
    for name, text in files().items():
        path = SUITE / name
        if not path.exists() or path.read_text() != text:
            stale.append(path)
            if not args.check:
                path.write_text(text)
    if args.check and stale:
        for path in stale:
            print(f"out of date: {path.relative_to(ROOT)}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
