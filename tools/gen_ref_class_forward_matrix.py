#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix test of class handle ref arguments passed on to
another ref argument, of TEST_SUITE.md ("Mechanism matrix") in
tests/suite/proc/.

  tools/gen_ref_class_forward_matrix.py           # writes the files
  tools/gen_ref_class_forward_matrix.py --check   # exit 1 if a file differs

A ref argument names the caller's variable itself (13.5.2). It can be the
actual of another ref argument, which then names the same variable: a
handle that the last subroutine assigns is seen through every reference on
the way and in the variable. A const ref can be passed on as const ref.

The axes: the type of the handle (a class, an interface class, a
specialization of a parameterized class); the variable (static, automatic,
an element of a fixed array at a constant and at a run-time index); the way
it is passed on (function to function, task to task, to a task that waits,
through three tasks, a recursive task, a method to a static method, ref to
const ref, const ref to const ref). Three more ways take their own
variables: a whole array passed on, an element of a ref array, and a member
of a ref structure. Each call prints the value that the last subroutine
finds, then the value that its caller reads through its own ref after it,
then the value in the variable.

The expected outputs follow from the rule, worked out below from a model
that holds one number for each variable. A person checks them once for all
the tests made from them (TEST_SUITE.md, "Sampling by people").
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / "tests" / "suite" / "proc"
NAME = "ref_class_forward_matrix"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

# (name, type, reading the number of the object that {o} refers to)
TYPES = [
    ("class", "box", "{o}.k"),
    ("interface", "numbered", "{o}.get()"),
    ("parameter", "wide #(3)", "{o}.k"),
]
# (name, the actual with {t} for the type's name)
ACTUALS = [
    ("static", "s_{t}"),
    ("automatic", "l_{t}"),
    ("element", "a_{t}[1]"),
    ("runtime", "a_{t}[at]"),
]
WAYS = ["function", "task", "wait", "three", "recursion", "method", "to_const", "const"]
# The ways that take a variable of their own.
AGGREGATES = ["array", "array_element", "member"]


def subroutines(t, typ, read):
    """The subroutines of one type. Each in_* prints what it finds."""
    o = read.format(o="o")
    found = f'$write(" in %0d", {o});'
    after = f'$write(" out %0d", {o});'
    assign = f"o = make_{t}(v);"
    out = [
        f"  function automatic {typ} make_{t}(int v);",
        f"    automatic {'box' if t == 'interface' else typ} n = new;",
        "    n.k = v;",
        "    return n;",
        "  endfunction",
        f"  function automatic void in_function_{t}(ref {typ} o, input int v);",
        f"    {found} {assign}",
        "  endfunction",
        f"  function automatic void function_{t}(ref {typ} o, input int v);",
        f"    in_function_{t}(o, v); {after}",
        "  endfunction",
        f"  task automatic in_task_{t}(ref {typ} o, input int v);",
        f"    {found} {assign}",
        "  endtask",
        f"  task automatic task_{t}(ref {typ} o, input int v);",
        f"    in_task_{t}(o, v); {after}",
        "  endtask",
        f"  task automatic in_wait_{t}(ref {typ} o, input int v);",
        f"    {found} #1 {assign} #1;",
        "  endtask",
        f"  task automatic wait_{t}(ref {typ} o, input int v);",
        f"    in_wait_{t}(o, v); {after}",
        "  endtask",
        f"  task automatic three_{t}(ref {typ} o, input int v);",
        f"    task_{t}(o, v); {after}",
        "  endtask",
        f"  task automatic recursion_{t}(ref {typ} o, input int v, input int depth = 3);",
        f"    if (depth == 0) begin {found} {assign} end",
        f"    else recursion_{t}(o, v, depth - 1);",
        f"    if (depth == 3) {after}",
        "  endtask",
        f"  function automatic void in_const_{t}(const ref {typ} o);",
        f"    {found}",
        "  endfunction",
        f"  function automatic void to_const_{t}(ref {typ} o, input int v);",
        f"    {assign} in_const_{t}(o); {after}",
        "  endfunction",
        f"  function automatic void const_{t}(const ref {typ} o, input int v);",
        f"    in_const_{t}(o); {after}",
        "  endfunction",
        f"  class carrier_{t};",
        f"    static function automatic void in_method(ref {typ} o, input int v);",
        f"      {found} {assign}",
        "    endfunction",
        f"    function automatic void method(ref {typ} o, input int v);",
        f"      in_method(o, v); {after}",
        "    endfunction",
        "  endclass",
        f"  carrier_{t} carry_{t} = new;",
        f"  typedef struct {{ int n; {typ} o; }} pair_{t};",
        f"  task automatic in_array_{t}(ref {typ} a [3], input int v);",
        f"    $write(\" in %0d\", {read.format(o='a[2]')}); a[2] = make_{t}(v);",
        "  endtask",
        f"  task automatic array_{t}(ref {typ} a [3], input int v);",
        f"    in_array_{t}(a, v); $write(\" out %0d\", {read.format(o='a[2]')});",
        "  endtask",
        f"  task automatic array_element_{t}(ref {typ} a [3], input int i, input int v);",
        f"    in_task_{t}(a[i], v); $write(\" out %0d\", {read.format(o='a[i]')});",
        "  endtask",
        f"  task automatic member_{t}(ref pair_{t} p, input int v);",
        f"    in_task_{t}(p.o, v); $write(\" out %0d\", {read.format(o='p.o')});",
        "  endtask",
        f"  {typ} s_{t}, a_{t} [3];",
        f"  pair_{t} p_{t};",
    ]
    return out


def files():
    decl, body, exp = [], [], []
    number = 0

    def fresh():
        nonlocal number
        number += 1
        return number

    for t, typ, read in TYPES:
        decl += subroutines(t, typ, read)
        held = {}
        for place in (f"s_{t}", f"l_{t}", f"a_{t}[0]", f"a_{t}[1]", f"a_{t}[2]", f"p_{t}.o"):
            held[place] = fresh()
            body.append(f"    {place} = make_{t}({held[place]});")

        def call(tag, text, place, way, shown=None):
            old, v = held[place], fresh()
            new = old if way == "const" else v
            found = v if way == "to_const" else old
            held[place] = new
            body.append(f'    $write("{tag}:"); {text.format(v=v)} '
                        f"$display(\" variable %0d\", {read.format(o=shown or place)});")
            outs = " ".join([f"out {new}"] * (2 if way == "three" else 1))
            exp.append(f"{tag}: in {found} {outs} variable {new}")

        for way in WAYS:
            name = f"carry_{t}.method" if way == "method" else f"{way}_{t}"
            for aname, form in ACTUALS:
                actual = form.format(t=t)
                # at is 2 for the whole run.
                place = actual.replace("[at]", "[2]")
                call(f"{t} {way} {aname}", f"{name}({actual}, {{v}});", place, way)
        call(f"{t} array", f"array_{t}(a_{t}, {{v}});", f"a_{t}[2]", "array")
        call(f"{t} array_element", f"array_element_{t}(a_{t}, at, {{v}});", f"a_{t}[2]",
             "array_element")
        call(f"{t} member", f"member_{t}(p_{t}, {{v}});", f"p_{t}.o", "member")
        # The elements that no call named keep their handles.
        body.append(f'    $display("{t} rest %0d", {read.format(o=f"a_{t}[0]")});')
        exp.append(f"{t} rest {held[f'a_{t}[0]']}")
    sv = [
        "/*",
        f":name: {NAME}",
        ":description: a class handle passed by ref and passed on to another ref argument: a "
        "class, an interface class and a parameterized class, in static and automatic variables "
        "and array elements, through functions, tasks, waits, recursion and methods, as ref and "
        "const ref, with whole arrays, their elements and structure members",
        ":tags: proc arguments classes",
        ":type: simulation",
        ":lrm: 1800-2023 13.5.2 8.3 8.26",
        ":oracle: spec",
        ":spec_check: ai",
        ":fourstate: no",
        ":nondeterministic: no",
        f":generator: gen_ref_class_forward_matrix.py@{VERSION}",
        ":issue: 291",
        ":top_module: top",
        f":expected_stdout: @{NAME}.expected",
        "*/",
        "// Generated by tools/gen_ref_class_forward_matrix.py; change the generator, not this "
        "file.",
        "`timescale 1ns/1ns",
        "interface class numbered;",
        "  pure virtual function int get();",
        "endclass",
        "class box implements numbered;",
        "  int k;",
        "  virtual function int get(); return k; endfunction",
        "endclass",
        "class wide #(int W = 1);",
        "  bit [W * 32 - 1:0] k;",
        "endclass",
        "module top;",
        "  int at = 2;",
        *decl,
        "  initial begin",
        *[f"    automatic {typ} l_{t};" for t, typ, _ in TYPES],
        *body,
        "    $finish;",
        "  end",
        "endmodule",
        "",
    ]
    return {f"{NAME}.sv": "\n".join(sv), f"{NAME}.expected": "\n".join(exp) + "\n"}


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    bad = 0
    for name, text in files().items():
        path = OUT / name
        if args.check:
            if not path.exists() or path.read_text(encoding="utf-8") != text:
                print(f"gen_ref_class_forward_matrix: {path.relative_to(OUT.parent.parent.parent)} "
                      "is out of date; run tools/gen_ref_class_forward_matrix.py", file=sys.stderr)
                bad += 1
        else:
            path.write_text(text, encoding="utf-8")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
