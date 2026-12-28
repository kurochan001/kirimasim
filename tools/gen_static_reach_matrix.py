#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of what static storage reaches (P5.0, item 3 of
docs/notes/p5-uvm-inventory-proposal.md; TEST_SUITE.md, "Mechanism matrix").

  tools/gen_static_reach_matrix.py           # writes the files
  tools/gen_static_reach_matrix.py --check   # exit 1 if a file differs from what it would write

kirimasim lowers a design on demand: a class, a method or a constraint
that nothing reaches is not lowered, so a construct kirimasim does not
support yet costs nothing there. What is reached is lowered, and an
unsupported construct in it ends the run with exit code 2 and one
"unsupported" diagnostic at the construct. This is kirimasim's own rule,
measured on ten probes for the P5.0 proposal and in the bring-up note
(docs/notes/p5-uvm-bringup.md):

- the instance properties of a class are lowered when the class type is
  lowered: when a variable of that handle type exists in static storage
  (a module or package variable, or a static property of any class),
  or when an object of the class or of a derived class is constructed;
  a call of a static method does not lower them;
- the body of a method, with its locals, is lowered when the method is
  called, and only then;
- which static members the class has (none, a static int, a static
  function) changes neither.

The axes: the place of the unsupported construct (an instance property
of class `target`, or a local of its methods), what reaches `target`
(nothing; a method of another class that is never called; an object
constructed; an object of a derived class constructed; a module
variable of type `target`; a package variable; a static property of its
own type; a static property of type `target` in another class; a
method called on an object; a static method called), and the static
member `target` has.

A cell that reaches nothing unsupported is a simulation test in
tests/suite/hier/: the design is legal, and by the standard it prints
"r 5" and ends with $finish (1800-2023 8, 6.21, 26). A cell that reaches
the construct ends with code 2 by kirimasim's rule, which is not a
property of the standard, so it is checked in tests/cli/static_reach/
by tests/cli/run_static_reach_tests.py with the place of the
diagnostic. The construct is a parameter (CONSTRUCT below): when it
becomes supported, the table switches to another construct that is not,
and that change of existing expected values goes in a commit of its own.
"""

import argparse
import itertools
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SUITE = ROOT / "tests" / "suite" / "hier"
CLI = ROOT / "tests" / "cli" / "static_reach"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 7

# The unsupported construct: its declaration, the name it declares and the
# diagnostic kirimasim gives for it. An associative array indexed by a class
# handle was the construct until P5.1 supported it (2026-12-02,
# docs/notes/p5-associative-class-handles-proposal.md), then the process
# class and the semaphore class until P5.1 supported them the same day
# (docs/notes/p5-process-class-proposal.md,
# docs/notes/p5-semaphore-mailbox-proposal.md), and a mailbox without a type
# parameter until 2026-12-25 (docs/notes/untyped-mailbox-proposal.md); a
# mailbox of structures with arrays of structures (15.4.9; with arrays of int
# and of queues until 2026-12-28) is the construct now. When it is supported,
# switch to another construct that stays unsupported. The last member is the
# type that the package declares for it.
CONSTRUCTS = {
    "mailbox_of_arrays": ("mailbox #(record) mbx;", "mbx",
                          "unsupported: container of unpacked structures with array members of this type "
                          "(not implemented yet)",
                          "typedef struct { int a; } pair; typedef struct { int n; pair a[2]; } record;"),
}
CONSTRUCT = "mailbox_of_arrays"

PLACES = ("property", "method_local")
REACHES = ("none", "uncalled_method", "constructed", "derived_constructed", "module_handle",
           "package_handle", "static_own_handle", "static_handle_elsewhere", "method_called",
           "static_method_called")
STATICS = ("none", "static_int", "static_function")

# What lowers the type `target`, and so its instance properties; what
# calls a method of it, and so lowers that method's body.
LOWERS_TYPE = {"constructed", "derived_constructed", "module_handle", "package_handle",
               "static_own_handle", "static_handle_elsewhere", "method_called"}
CALLS_METHOD = {"method_called", "static_method_called"}

DESCRIBE = {
    "none": "nothing uses target",
    "uncalled_method": "target is constructed only in a method that is never called",
    "constructed": "an object of target is constructed",
    "derived_constructed": "an object of a class derived from target is constructed",
    "module_handle": "a module variable has the type target",
    "package_handle": "a package variable has the type target",
    "static_own_handle": "target has a static property of its own type",
    "static_handle_elsewhere": "another class has a static property of type target",
    "method_called": "a method of target is called on an object",
    "static_method_called": "a static method of target is called",
}


def reached(place, reach):
    return reach in (LOWERS_TYPE if place == "property" else CALLS_METHOD)


def source(name, place, reach, static):
    construct = CONSTRUCTS[CONSTRUCT][0]
    local = (" " + construct) if place == "method_local" else ""
    members = ["int y = 7;"]
    if static == "static_int":
        members.append("static int s = 1;")
    if static == "static_function":
        members.append("static function int sf(); return 1; endfunction")
    if reach == "static_own_handle":
        members.append("static target own;")
    if place == "property":
        members.append(construct)
    members.append(f"function void m();{local} endfunction")
    members.append(f"static function void sm();{local} endfunction")
    lines = ["package p;", "  " + CONSTRUCTS[CONSTRUCT][3], "  class target;"]
    lines += ["    " + m for m in members]
    lines += ["  endclass", "  class derived extends target; endclass"]
    if reach == "static_handle_elsewhere":
        lines.append("  class other; static target t; endclass")
    if reach == "uncalled_method":
        lines.append("  class user; function void never(); target t; t = new; endfunction endclass")
    if reach == "package_handle":
        lines.append("  target ph;")
    lines += ["  int x = 5;", "endpackage", "module top;", "  import p::*;"]
    if reach == "module_handle":
        lines.append("  target mh;")
    body = {"constructed": "begin target t; t = new; end ",
            "derived_constructed": "begin derived d; d = new; end ",
            "method_called": "begin target t; t = new; t.m(); end ",
            "static_method_called": "target::sm(); "}.get(reach, "")
    lines += [f'  initial begin {body}$display("r %0d", x); $finish; end', "endmodule"]
    return lines


def cells():
    for place, reach, static in itertools.product(PLACES, REACHES, STATICS):
        yield f"static_reach_{place}_{reach}_{static}", place, reach, static


def files():
    suite, cli, expected = {}, {}, {}
    declared, message = CONSTRUCTS[CONSTRUCT][1], CONSTRUCTS[CONSTRUCT][2]
    for name, place, reach, static in cells():
        where = "an instance property" if place == "property" else "a local of its methods"
        what = f"{where} of class target, when {DESCRIBE[reach]}; static member: {static}"
        body = source(name, place, reach, static)
        if not reached(place, reach):
            header = ["/*", f":name: {name}",
                      f":description: an unsupported construct ({CONSTRUCT}) in {what}, which "
                      "nothing reaches, costs nothing: the design runs",
                      ":tags: hier class static", ":type: simulation",
                      ":lrm: 1800-2023 6.21 8.9 8.10 26.3", ":oracle: spec", ":spec_check: ai",
                      ":fourstate: no", ":nondeterministic: no",
                      f":generator: gen_static_reach_matrix.py@{VERSION}", ":top_module: top",
                      f":expected_stdout: @{name}.expected", "*/",
                      "// Generated by tools/gen_static_reach_matrix.py; change the generator, "
                      "not this file."]
            suite[f"{name}.sv"] = "\n".join(header + body) + "\n"
            suite[f"{name}.expected"] = "r 5\n"
        else:
            header = [f"// {what}: static storage or a call reaches the construct, so",
                      "// kirimasim ends with code 2 and one diagnostic at it.",
                      "// Generated by tools/gen_static_reach_matrix.py; change the generator, "
                      "not this file."]
            text = header + body
            # The diagnostic is at the construct that is lowered: the
            # property, or the local of the method that is called.
            starts = {"property": "    " + CONSTRUCTS[CONSTRUCT][0],
                      "method_local": "    static function void sm();"
                      if reach == "static_method_called" else "    function void m();"}[place]
            line = next(i for i, l in enumerate(text, 1) if l.startswith(starts))
            end = "[" if "[" in CONSTRUCTS[CONSTRUCT][0] else ";"
            column = text[line - 1].index(f" {declared}{end}") + 2
            cli[f"{name}.sv"] = "\n".join(text) + "\n"
            expected[name] = {"line": line, "column": column, "message": message}
    cli["expected.json"] = json.dumps(
        {"generator": f"gen_static_reach_matrix.py@{VERSION}", "construct": CONSTRUCT,
         "cells": expected}, indent=1, sort_keys=True) + "\n"
    return suite, cli


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    suite, cli = files()
    stale = []
    for directory, wanted in ((SUITE, suite), (CLI, cli)):
        prefix = "static_reach_" if directory == SUITE else ""
        present = {p.name for p in directory.glob(prefix + "*")} if directory.exists() else set()
        for name, text in wanted.items():
            path = directory / name
            if not path.exists() or path.read_text() != text:
                stale.append(path)
                if not args.check:
                    directory.mkdir(parents=True, exist_ok=True)
                    path.write_text(text)
        for name in sorted(present - set(wanted)):
            stale.append(directory / name)
            if not args.check:
                (directory / name).unlink()
    if args.check and stale:
        for path in stale:
            print(f"out of date: {path.relative_to(ROOT)}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
