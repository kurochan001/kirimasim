#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the tests of class properties as the variables of
std::randomize() (1800-2023 18.12; SIR_SPEC.md 5.8; TEST_SUITE.md).

  tools/gen_std_randomize_property_matrix.py           # writes the files
  tools/gen_std_randomize_property_matrix.py --check   # exit 1 if a file differs

The rule (18.12): the arguments of std::randomize are the variables it
randomizes, and a name in its with block that names one of them is that
random variable; within a method, a property of the object is a
variable, written as its own name or through this (8.11) or super
(8.15). Each check fixes the variable to one value by a constraint and
prints it, so a property that the call did not write, or a name of the
with block read as a value of the state, prints another value. The
values are chosen here, never from kirimasim's outputs.

The matrix: the method that holds the call (a function, a task, the
constructor, a method of a derived class with an inherited property) x
how the argument names the property (its own name, this., and super.
in the derived class) x how the with block names it (its own name,
this.) x the type of the property (an enumeration, 2- and 4-state,
signed and unsigned, 8 to 64 bits), with a static property and a
local variable of the method beside them in one call. All are
in tests/suite/proc/. Explicit this. in the argument is diagnosed
by default (CLI.md 2.1). The CLI test also runs those same designs
with the diagnostic restored to a warning and checks their outputs.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "proc"
PREFIX = "std_randomize_property_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 3

# (declaration, the value the constraint fixes, its literal, how it prints)
TYPES = [
    ("mode_e", "C", "C", "{x}.name()"),
    ("int unsigned", 4000000000, "32'd4000000000", "{x}"),
    ("byte", -100, "-8'sd100", "{x}"),
    ("bit [63:0]", 18000000000000000000, "64'd18000000000000000000", "{x}"),
    ("logic [7:0]", 200, "8'd200", "{x}"),
]

# method: (where the call is, how it is reached from the module)
METHODS = {
    "function": "a function of the class",
    "task": "a task of the class",
    "constructor": "the constructor",
    "derived": "a method of a derived class, of an inherited property",
}

# spelling: (prefix of the argument, prefix in the with block)
SPELLINGS = {
    "own_own": ("", ""),
    "this_own": ("this.", ""),
    "own_this": ("", "this."),
    "this_this": ("this.", "this."),
    "super_super": ("super.", "super."),
}


def cases(method):
    return [s for s in SPELLINGS if s != "super_super" or method == "derived"]


def body(arg, con):
    lines = []
    for i, (_, _, lit, show) in enumerate(TYPES):
        x = f"{arg}x{i}"
        printed = show.format(x=x)
        fmt = "%s" if "name()" in show else "%0d"
        lines.append(f"    if (std::randomize({x}) with {{ {con}x{i} == {lit}; }}) "
                     f"$display(\"{fmt}\", {printed}); else $display(\"failed\");")
    # Two properties, a static one and a local variable in one call.
    lines += ["    begin", "      int v;",
              f"      if (std::randomize({arg}x1, s, v) with {{ {con}x1 == 7; s == {con}x1 + 2; "
              f"v == s * 3; }}) $display(\"%0d %0d %0d\", {arg}x1, s, v); "
              'else $display("failed");', "    end"]
    return lines


def expected():
    out = []
    for _, value, _, _ in TYPES:
        out.append(str(value))
    out.append("7 9 27")
    return out


def source(method, spelling):
    arg, con = SPELLINGS[spelling]
    decls = [f"  {decl} x{i};" for i, (decl, _, _, _) in enumerate(TYPES)]
    lines = ["typedef enum bit [1:0] {A, B, C, D} mode_e;", "class base;", *decls,
             "  static int s;"]
    if method == "function":
        lines += ["  function void go();", *body(arg, con), "  endfunction", "endclass"]
        call = ["    static base o = new;", "    o.go();"]
    elif method == "task":
        lines += ["  task go();", *body(arg, con), "  endtask", "endclass"]
        call = ["    static base o = new;", "    o.go();"]
    elif method == "constructor":
        lines += ["  function new();", *body(arg, con), "  endfunction", "endclass"]
        call = ["    static base o = new;"]
    else:
        lines += ["endclass", "class derived extends base;", "  function void go();",
                  *body(arg, con), "  endfunction", "endclass"]
        call = ["    static derived o = new;", "    o.go();"]
    lines += ["module top;", "  initial begin", *call, "  end", "endmodule"]
    return lines


def header(name, method, spelling):
    arg, con = SPELLINGS[spelling]
    named = {"": "by its own name", "this.": "through this", "super.": "through super"}
    description = (f"18.12: class properties as std::randomize variables in {METHODS[method]}, "
                   f"named {named[arg]} in the call and {named[con]} in the with block")
    # An explicit member access in the argument, as distinct from a
    # constraint, gets the 18.12 diagnostic. Keep the source and the
    # simulation oracle for the run with -Wno-error=nonstandard-randomize.
    reject = arg == "this."
    kind = "elaboration" if reject else "simulation"
    lines = ["/*", f":name: {name}", f":description: {description}", ":tags: proc class random",
            f":type: {kind}", ":lrm: 1800-2023 18.12 8.11 8.15", ":oracle: spec",
            ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
            f":generator: gen_std_randomize_property_matrix.py@{VERSION if reject else 2}",
            ":top_module: top"]
    if reject:
        body_lines = source(method, spelling)
        index = next(i for i, line in enumerate(body_lines) if "std::randomize(" in line)
        line = len(lines) + 5 + index
        column = body_lines[index].index("this.") + 1
        lines += [":should_fail_because: the argument is a member access (18.12)",
                  f":expected_error: {line}:{column}: error: element select or member access "
                  "in std::randomize argument is non-standard [-Wnonstandard-randomize]"]
    else:
        lines.append(f":expected_stdout: @{name}.expected")
    return lines + ["*/",
            "// Generated by tools/gen_std_randomize_property_matrix.py; change the generator, "
            "not this file."]


def files():
    out = {}
    for method in METHODS:
        for spelling in cases(method):
            name = f"{PREFIX}{method}_{spelling}"
            text = header(name, method, spelling) + source(method, spelling)
            out[f"{name}.sv"] = "\n".join(text) + "\n"
            out[f"{name}.expected"] = "\n".join(expected()) + "\n"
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
