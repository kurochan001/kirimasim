#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Generates the tests of the free variables of checkers (IEEE 1800-2023 17.7.2).

A test is a free variable, a shape of the assumption that reads it, and the
place of the instance. The values that the variable takes are not known. What is
known is which attempts of the assumption can succeed: with the inputs of the
test, every one of them, except those of the shape `unsatisfied` at a clock
event with `a == 0`. A test prints the failures, the number of successes and
whether the variable took more than one value, and its expected output comes
from the inputs alone.
"""

import argparse
import sys
from pathlib import Path

from gen_checker_matrix import LINES, TIMELINE

OUT = Path(__file__).resolve().parents[1] / "tests/suite/proc"
PREFIX = "checker_free_"

HEADER = """/*
:name: {name}
:description: {description}
:tags: proc
:type: simulation
:lrm: 1800-2023 {lrm}
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_checker_free_matrix.py@1
:top_module: top
:expected_stdout: @{name}.expected
*/
"""

# The variable, and two bits of it that the assumptions read.
VARIABLES = {
    "bits": ("rand bit [1:0] v;", "v"),
    "vector": ("rand bit [7:0] v;", "v[4:3]"),
    "logic": ("rand logic [7:0] v;", "v[1:0]"),
    "int": ("rand int v;", "v[31:30]"),
    "wide": ("rand bit [99:0] v;", "v[64:63]"),
    "packed_structure": ("rand struct packed { bit [2:0] x; bit [1:0] y; } v;", "v.y"),
    "structure": ("rand struct { bit [2:0] x; bit [5:0] y; } v;", "v.y[1:0]"),
    # The element that a statement assigns is not drawn; the other one is.
    "element": ("rand bit [3:0] v[2];\n  always_ff @(posedge clk) v[0] <= v[0] + 1;", "v[1][1:0]"),
    "two": ("rand bit u;\n  rand bit v;", "{u, v}"),
}


def ticks():
    """The clock events, each with the sampled a and the rst of the step."""
    return [(now.time, before.a, now.rst)
            for before, now in zip(TIMELINE, TIMELINE[1:]) if now.rises]


def every():
    return [], len(ticks())


def later(waits):
    """Attempts that `waits` for a second clock event, which the last one lacks."""
    return [], len(ticks()) - int(waits(ticks()[-1][1]))


def disabled():
    return [], sum(1 for _, _, rst in ticks() if not rst)


def unsatisfied():
    failures = [time for time, a, _ in ticks() if a == 0]
    return failures, len(ticks()) - len(failures)


# What the checker declares for the assumption, its property, the failures and
# the number of successes.
SHAPES = {
    "boolean": ("", "{r} != a", every),
    "overlapped": ("", "a[0] |-> {r} == a", every),
    "next": ("", "a[0] |=> {r} != 2", lambda: later(lambda a: a & 1)),
    "sequence": ("", "a[0] ##1 a[1] |-> {r} == 1", lambda: later(lambda a: a & 1)),
    "disabled": ("", "disable iff (rst) {r} == 3", disabled),
    "history": ("", "1 |=> {r} != $past({r})", lambda: later(lambda a: True)),
    "local": ("  property differs;\n    bit [1:0] l;\n"
              "    @(posedge clk) (1, l = a) |=> {r} != l;\n  endproperty\n",
              "differs", lambda: later(lambda a: True)),
    "unsatisfied": ("", "{r} == a && a != 0", unsatisfied),
}

FORMALS = "bit clk, bit [1:0] a, bit rst"


def assumption(shape, read):
    declared, text, _ = SHAPES[shape]
    clock = "" if declared else "@(posedge clk) "
    return (declared + f"  assume property ({clock}{text}) log::pass(); else log::fail();\n") \
        .replace("{r}", read)


def checker(variable, shape):
    declaration, read = VARIABLES[variable]
    return (f"checker watch({FORMALS});\n  {declaration}\n{assumption(shape, read)}"
            f"  cover property (@(posedge clk) 1) log::seen({read});\nendchecker\n")


def nested(variable, shape):
    declaration, read = VARIABLES[variable]
    return (f"checker inner({FORMALS}, bit [1:0] r);\n{assumption(shape, 'r')}endchecker\n"
            f"checker watch({FORMALS});\n  {declaration}\n  inner i(clk, a, rst, {read});\n"
            f"  cover property (@(posedge clk) 1) log::seen({read});\nendchecker\n")


PLACES = {
    "module": (checker, "  watch w(clk, a, rst);\n"),
    "generate": (checker, "  if (1) begin : g\n    watch w(clk, a, rst);\n  end\n"),
    "nested": (nested, "  watch w(clk, a, rst);\n"),
    "procedure": (checker, "  always @(posedge clk) watch w(clk, a, rst);\n"),
}


def design(variable, shape, place):
    make, instance = PLACES[place]
    return ("package log;\n  int passes;\n  bit [3:0] values;\n"
            "  function automatic void pass(); passes++; endfunction\n"
            '  function automatic void fail(); $display("%0t fails", $time); endfunction\n'
            "  function automatic void seen(bit [1:0] r); values[r] = 1; endfunction\n"
            "endpackage\n" + make(variable, shape) +
            "module top;\n  bit clk, rst = 1;\n  bit [1:0] a, b;\n" + instance +
            "  initial begin\n" + "\n".join(LINES) + "\n"
            '    #1 $display("%0d successes, %s", log::passes,\n'
            '                $countones(log::values) > 1 ? "more than one value" : "one value");\n'
            "    $finish;\n  end\nendmodule\n")


def expected(shape):
    failures, successes = SHAPES[shape][2]()
    return ("".join(f"{time} fails\n" for time in failures) +
            f"{successes} successes, more than one value\n")


def cases():
    for variable in VARIABLES:
        for shape in SHAPES:
            yield variable, shape, "module"
    for place in PLACES:
        if place == "module":
            continue
        for shape in SHAPES:
            yield "vector", shape, place


def files():
    for variable, shape, place in cases():
        name = f"{PREFIX}{variable}_{shape}_{place}"
        description = (f"a free variable of the kind {variable} with an assumption of the shape "
                       f"{shape}; the checker is in a {place}".replace("in a nested",
                                                                       "outside that of it"))
        yield f"{name}.sv", (HEADER.format(name=name, description=description, lrm="17.7.2") +
                             design(variable, shape, place))
        yield f"{name}.expected", expected(shape)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    wanted = dict(files())
    stale = [p for p in OUT.glob(PREFIX + "*")
             if p.name not in wanted and "gen_checker_free_matrix.py" in p.read_text(encoding="utf-8")]
    bad = 0
    for name, text in sorted(wanted.items()):
        path = OUT / name
        if path.exists() and path.read_text(encoding="utf-8") == text:
            continue
        if args.check:
            print(f"out of date; run tools/gen_checker_free_matrix.py: {name}")
            bad = 1
        else:
            path.write_text(text, encoding="utf-8")
    for path in stale:
        if args.check:
            print(f"not made by tools/gen_checker_free_matrix.py: {path.name}")
            bad = 1
        else:
            path.unlink()
    return bad


if __name__ == "__main__":
    sys.exit(main())
