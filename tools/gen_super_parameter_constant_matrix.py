#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generate value parameters read through super where a constant is needed (8.15, #176).

8.15 says that an expression that uses super to access a value parameter or a
local value parameter of the base class is not a constant expression.
slang ee345d42 resolved super.W like the class-scoped name of the parameter
and accepted it as a constant; the pinned slang patch for #176 (and #121)
rejects it wherever a constant expression is required.

Axes: the place that needs a constant (a packed dimension of a method's
variable and of a class property, an unpacked dimension of a property, a
parameter value of a specialization, a replication count, the width of an
indexed part-select, a size cast); the spelling (super.W, this.super.L of a
local value parameter, a range of super.V, a member of super.S); the
container (a class of the compilation unit, a class of a package, a derived
class that is itself parameterized). The legal neighbour runs: the
class-scoped name of the parameter and the inherited name are constants, and
super.W in an ordinary expression, a case item and $bits is legal.
The expected values below follow from the standard.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "proc"
PREFIX = "super_parameter_constant"
GENERATOR = "gen_super_parameter_constant_matrix.py"
VERSION = 1

BASE = ["class base_c #(int W = 4);",
        "endclass"]
MODULE = ["module top;",
          "  derived_c d = new;",
          '  initial $display("%0d", d.f());',
          "endmodule"]


def derived(body):
    return BASE + ["class derived_c extends base_c #(3);"] + body + ["endclass"] + MODULE


# tag: (description, reason, design lines, marked line, start of the name, parameter)
ERRORS = {
    "method_packed": (
        "a packed dimension of a variable of a method reads super.W",
        "the packed dimension of v in f is bounded by super.W",
        derived(["  function int f();",
                 "    logic [super.W-1:0] v;",
                 "    return $bits(v);",
                 "  endfunction"]),
        "    logic [super.W-1:0] v;", "super", "W"),
    "property_packed": (
        "a packed dimension of a class property reads super.W",
        "the packed dimension of the property p is bounded by super.W",
        derived(["  logic [super.W-1:0] p;",
                 "  function int f();",
                 "    return $bits(p);",
                 "  endfunction"]),
        "  logic [super.W-1:0] p;", "super", "W"),
    "property_unpacked": (
        "an unpacked dimension of a class property reads super.W",
        "the unpacked dimension of the property a is super.W",
        derived(["  int a [super.W];",
                 "  function int f();",
                 "    return $size(a);",
                 "  endfunction"]),
        "  int a [super.W];", "super", "W"),
    "specialization": (
        "a parameter value of a class specialization reads super.W",
        "the parameter value of holder_c in the type of h is super.W",
        ["class holder_c #(int N = 1);",
         "  logic [N-1:0] v;",
         "endclass"]
        + derived(["  holder_c #(super.W) h;",
                   "  function int f();",
                   "    return 0;",
                   "  endfunction"]),
        "  holder_c #(super.W) h;", "super", "W"),
    "replication": (
        "a replication count in a method reads super.W",
        "the replication count in f is super.W",
        derived(["  function int f();",
                 "    logic [7:0] y;",
                 "    y = {super.W{1'b1}};",
                 "    return y;",
                 "  endfunction"]),
        "    y = {super.W{1'b1}};", "super", "W"),
    "part_select_width": (
        "the width of an indexed part-select in a method reads super.W",
        "the width of the part-select of x in f is super.W",
        derived(["  function int f();",
                 "    logic [7:0] x = 8'hff;",
                 "    logic [7:0] y;",
                 "    y = x[0 +: super.W];",
                 "    return y;",
                 "  endfunction"]),
        "    y = x[0 +: super.W];", "super", "W"),
    "size_cast": (
        "a size cast in a method reads super.W",
        "the size of the cast in f is super.W",
        derived(["  function int f();",
                 "    logic [7:0] x = 8'hff;",
                 "    logic [7:0] y;",
                 "    y = super.W'(x);",
                 "    return y;",
                 "  endfunction"]),
        "    y = super.W'(x);", "super", "W"),
    "this_super_localparam": (
        "a packed dimension in a method of a parameterized class reads this.super.L",
        "the packed dimension of v in f is bounded by this.super.L, a local value parameter"
        " of the base class",
        ["class base_c #(int W = 4);",
         "  localparam int L = W * 2;",
         "endclass",
         "class derived_c #(int K = 2) extends base_c #(K);",
         "  function int f();",
         "    logic [this.super.L-1:0] v;",
         "    return $bits(v);",
         "  endfunction",
         "endclass",
         "module top;",
         "  derived_c #(3) d = new;",
         '  initial $display("%0d", d.f());',
         "endmodule"],
        "    logic [this.super.L-1:0] v;", "this", "L"),
    "packed_range": (
        "a packed dimension in a method reads a range of super.V",
        "the packed dimension of v in f is bounded by super.V[3:1]",
        ["class base_c #(logic [3:0] V = 4'b1010);",
         "endclass",
         "class derived_c extends base_c;",
         "  function int f();",
         "    logic [super.V[3:1]:0] v;",
         "    return $bits(v);",
         "  endfunction",
         "endclass"] + MODULE,
        "    logic [super.V[3:1]:0] v;", "super", "V"),
    "packed_member": (
        "a packed dimension in a method reads a member of super.S",
        "the packed dimension of v in f is bounded by super.S.b",
        ["typedef struct packed { logic [3:0] a; logic [3:0] b; } pair_t;",
         "class base_c #(pair_t S = '{4'd2, 4'd5});",
         "endclass",
         "class derived_c extends base_c;",
         "  function int f();",
         "    logic [super.S.b:0] v;",
         "    return $bits(v);",
         "  endfunction",
         "endclass"] + MODULE,
        "    logic [super.S.b:0] v;", "super", "S"),
    "package_class": (
        "a packed dimension of a variable of a method of a class in a package reads super.W",
        "the packed dimension of v in f is bounded by super.W",
        ["package classes_p;",
         "  class base_c #(int W = 4);",
         "  endclass",
         "  class derived_c extends base_c #(3);",
         "    function int f();",
         "      logic [super.W-1:0] v;",
         "      return $bits(v);",
         "    endfunction",
         "  endclass",
         "endpackage",
         "module top;",
         "  classes_p::derived_c d = new;",
         '  initial $display("%0d", d.f());',
         "endmodule"],
        "      logic [super.W-1:0] v;", "super", "W"),
}

# tag: (description, design lines, expected stdout lines)
LEGAL = {
    "neighbours": (
        "the class-scoped and inherited names of a base parameter are constants, and super.W"
        " is legal where no constant is needed",
        ["class base_c #(int W = 4, logic [3:0] V = 4'b1010);",
         "endclass",
         "class derived_c extends base_c #(3);",
         "  logic [base_c#(3)::W-1:0] p;",
         "  logic [W-1:0] q;",
         "  function int f();",
         "    int x;",
         "    x = super.W + super.V[1];",
         "    case (x)",
         "      super.W + 1: x = 10;",
         "      default: x = 20;",
         "    endcase",
         "    return x + $bits(p) + $bits(q) + $bits(super.W);",
         "  endfunction",
         "endclass",
         "module top;",
         "  derived_c d = new;",
         '  initial $display("f=%0d", d.f());',
         "endmodule"],
        ["f=48"]),
}


def header(name, description, kind, extra):
    lines = ["/*", f":name: {name}", f":description: {description} (8.15)",
             ":tags: proc class", f":type: {kind}", ":lrm: 1800-2023 8.15",
             ":oracle: spec", ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
             ":issue: 176 121", f":generator: {GENERATOR}@{VERSION}", ":top_module: top"]
    return lines + extra + ["*/", f"// Generated by tools/{GENERATOR}; change the generator,"
                            " not this file."]


def files():
    out = {}
    for tag, (description, reason, design, marked, start, parameter) in ERRORS.items():
        name = f"{PREFIX}_{tag}"
        # The error is at the start of the name that reads the parameter.
        top = len(header(name, description, "elaboration", ["", ""]))
        line = top + design.index(marked) + 1
        column = marked.index(start) + 1
        message = (f"reference to parameter '{parameter}' through 'super' is not allowed in a"
                   " constant expression")
        extra = [f":should_fail_because: {reason}",
                 f":expected_error: {line}:{column}: error: {message}"]
        out[name + ".sv"] = "\n".join(header(name, description, "elaboration", extra)
                                      + design) + "\n"
    for tag, (description, design, stdout) in LEGAL.items():
        name = f"{PREFIX}_{tag}"
        extra = [f":expected_stdout: @{name}.expected", f":expected_stderr: @{name}.stderr"]
        out[name + ".sv"] = "\n".join(header(name, description, "simulation", extra)
                                      + design) + "\n"
        out[name + ".expected"] = "\n".join(stdout) + "\n"
        out[name + ".stderr"] = ""
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    bad = False
    for name, text in files().items():
        path = OUT / name
        if args.check:
            if not path.exists() or path.read_text(encoding="utf-8") != text:
                print(f"{name}: run tools/{GENERATOR}", file=sys.stderr)
                bad = True
        else:
            path.write_text(text, encoding="utf-8")
    return int(bad)


if __name__ == "__main__":
    sys.exit(main())
