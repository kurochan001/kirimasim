#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generate constant calls of functions with initialized static locals (13.4.3, #68).

13.4.3 says that a constant function call leaves the initial values of the
variables it uses untouched, for simulation and for every other call made at
elaboration, and that the variables are initialized as they would be for
normal simulation. slang ee345d42 skipped the initializer of a static local
in a constant call (static-skipped) and started it from 0; the pinned slang
patch for #68 evaluates the initializer on each constant call.

Axes: where the constant call is (a localparam, a packed dimension, a
generate condition, a call nested in another constant function); the
container of the function (a static function of a module, an automatic
function with an explicit static local, a package function, a static class
method); the initializer (a literal, a constant function call, a parameter).
Each test prints the constants and then calls the same function at run time,
one call per statement: the first run-time call starts from the initializer
again, and the second goes on from the first, as a static variable does.
An initializer that reads the call's own argument keeps slang's warning: the
variable is initialized once before any call, from the argument's initial
value 0, so the constant and the run-time call agree. An initializer that
reads a module variable makes the function not a constant function, and the
call is an error. The expected values below follow from the standard.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "values"
PREFIX = "constant_call_static_initializer"
GENERATOR = "gen_constant_call_static_initializer_matrix.py"
VERSION = 1

# tag: (description, design lines, expected stdout lines,
#       expected stderr lines as (marked line, word at the position, text))
CASES = {
    "localparam_module": (
        "two localparams call a static function of the module",
        ["module top;",
         "  function int bump(int n);",
         "    static int acc = 10;",
         "    acc = acc + n;",
         "    return acc;",
         "  endfunction",
         "  localparam int P1 = bump(1);",
         "  localparam int P2 = bump(2);",
         "  int a, b;",
         "  initial begin",
         "    a = bump(5);",
         "    b = bump(5);",
         '    $display("P1=%0d P2=%0d", P1, P2);',
         '    $display("run %0d %0d", a, b);',
         "  end",
         "endmodule"],
        ["P1=11 P2=12", "run 15 20"], []),
    "localparam_automatic": (
        "two localparams call an automatic function with an explicit static local",
        ["module top;",
         "  function automatic int bump(int n);",
         "    static int acc = 10;",
         "    acc = acc + n;",
         "    return acc;",
         "  endfunction",
         "  localparam int P1 = bump(1);",
         "  localparam int P2 = bump(2);",
         "  int a, b;",
         "  initial begin",
         "    a = bump(5);",
         "    b = bump(5);",
         '    $display("P1=%0d P2=%0d", P1, P2);',
         '    $display("run %0d %0d", a, b);',
         "  end",
         "endmodule"],
        ["P1=11 P2=12", "run 15 20"], []),
    "package_function": (
        "two localparams of a module call a package function",
        ["package counter_p;",
         "  function automatic int next();",
         "    static int s = 5;",
         "    s = s + 1;",
         "    return s;",
         "  endfunction",
         "endpackage",
         "module top;",
         "  localparam int Q = counter_p::next();",
         "  localparam int R = counter_p::next();",
         "  int a, b;",
         "  initial begin",
         "    a = counter_p::next();",
         "    b = counter_p::next();",
         '    $display("Q=%0d R=%0d", Q, R);',
         '    $display("run %0d %0d", a, b);',
         "  end",
         "endmodule"],
        ["Q=6 R=6", "run 6 7"], []),
    "class_static_method": (
        "two localparams call a static method of a class",
        ["class counter_c;",
         "  static function int next();",
         "    static int s = 5;",
         "    s = s + 1;",
         "    return s;",
         "  endfunction",
         "endclass",
         "module top;",
         "  localparam int Q = counter_c::next();",
         "  localparam int R = counter_c::next();",
         "  int a, b;",
         "  initial begin",
         "    a = counter_c::next();",
         "    b = counter_c::next();",
         '    $display("Q=%0d R=%0d", Q, R);',
         '    $display("run %0d %0d", a, b);',
         "  end",
         "endmodule"],
        ["Q=6 R=6", "run 6 7"], []),
    "packed_dimension": (
        "a packed dimension calls a static function of the module",
        ["module top;",
         "  function int width();",
         "    static int w = 3;",
         "    w = w + 1;",
         "    return w;",
         "  endfunction",
         "  logic [width():0] v;",
         "  int a, b;",
         "  initial begin",
         "    a = width();",
         "    b = width();",
         '    $display("bits=%0d", $bits(v));',
         '    $display("run %0d %0d", a, b);',
         "  end",
         "endmodule"],
        ["bits=5", "run 4 5"], []),
    "generate_condition": (
        "the condition of a generate if calls a static function of the module",
        ["module top;",
         "  function int f();",
         "    static int base = 40;",
         "    base = base + 2;",
         "    return base;",
         "  endfunction",
         "  int a, b;",
         "  if (f() == 42) begin : hit",
         '    initial $display("hit");',
         "  end else begin : miss",
         '    initial $display("miss");',
         "  end",
         "  initial begin",
         "    #1;",
         "    a = f();",
         "    b = f();",
         '    $display("run %0d %0d", a, b);',
         "  end",
         "endmodule"],
        ["hit", "run 42 44"], []),
    "nested_call": (
        "a localparam calls a function that calls a static function of the module",
        ["module top;",
         "  function int f();",
         "    static int base = 40;",
         "    base = base + 2;",
         "    return base;",
         "  endfunction",
         "  function int g();",
         "    return f() * 2;",
         "  endfunction",
         "  localparam int G = g();",
         "  localparam int F = f();",
         "  int a, b;",
         "  initial begin",
         "    a = g();",
         "    b = f();",
         '    $display("G=%0d F=%0d", G, F);',
         '    $display("run %0d %0d", a, b);',
         "  end",
         "endmodule"],
        ["G=84 F=42", "run 84 44"], []),
    "initializer_call": (
        "the initializer of the static local calls a constant function",
        ["module top;",
         "  function int h(int k);",
         "    return k * 3;",
         "  endfunction",
         "  function int f();",
         "    static int s = h(2);",
         "    s = s + 1;",
         "    return s;",
         "  endfunction",
         "  localparam int S1 = f();",
         "  localparam int S2 = f();",
         "  int a, b;",
         "  initial begin",
         "    a = f();",
         "    b = f();",
         '    $display("S1=%0d S2=%0d", S1, S2);',
         '    $display("run %0d %0d", a, b);',
         "  end",
         "endmodule"],
        ["S1=7 S2=7", "run 7 8"], []),
    "initializer_parameter": (
        "the initializer of the static local reads a parameter of the module",
        ["module top #(parameter int P = 4);",
         "  function int f();",
         "    static int s = P + 1;",
         "    s = s * 2;",
         "    return s;",
         "  endfunction",
         "  localparam int S1 = f();",
         "  localparam int S2 = f();",
         "  int a, b;",
         "  initial begin",
         "    a = f();",
         "    b = f();",
         '    $display("S1=%0d S2=%0d", S1, S2);',
         '    $display("run %0d %0d", a, b);',
         "  end",
         "endmodule"],
        ["S1=10 S2=10", "run 10 20"], []),
    "initializer_argument": (
        "the initializer of the static local reads the argument of the call",
        ["module top;",
         "  function int f(int a);",
         "    static int x = a;",
         "    x = x + 1;",
         "    return x;",
         "  endfunction",
         "  localparam int X1 = f(5);",
         "  localparam int X2 = f(7);",
         "  int r1, r2;",
         "  initial begin",
         "    r1 = f(5);",
         "    r2 = f(7);",
         '    $display("X1=%0d X2=%0d", X1, X2);',
         '    $display("run %0d %0d", r1, r2);',
         "  end",
         "endmodule"],
        ["X1=1 X2=1", "run 1 2"],
        [("    static int x = a;", "a", "warning: static variable initialization is skipped in"
          " constant function calls [-Wstatic-skipped]")]),
}

# tag: (description, reason, design lines, (line, word) of the error, message)
ERRORS = {
    "module_variable": (
        "the initializer of the static local reads a variable of the module",
        "the static local of f is initialized from the module variable g, so f is not a"
        " constant function",
        ["module top;",
         "  int g = 4;",
         "  function int f();",
         "    static int s = g;",
         "    return s;",
         "  endfunction",
         "  localparam int Y = f();",
         '  initial $display("Y=%0d", Y);',
         "endmodule"],
        ("    static int s = g;", "g"),
        "all identifiers that are not parameters or enums must be declared locally to a"
        " constant function"),
}


def header(name, description, kind, extra):
    lines = ["/*", f":name: {name}", f":description: {description} (13.4.3)",
             ":tags: values", f":type: {kind}", ":lrm: 1800-2023 13.4.3",
             ":oracle: spec", ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
             ":issue: 68", f":generator: {GENERATOR}@{VERSION}", ":top_module: top"]
    return lines + extra + ["*/", f"// Generated by tools/{GENERATOR}; change the generator,"
                            " not this file."]


def files():
    out = {}
    for tag, (description, design, stdout, stderr) in CASES.items():
        name = f"{PREFIX}_{tag}"
        extra = [f":expected_stdout: @{name}.expected", f":expected_stderr: @{name}.stderr"]
        lines = header(name, description, "simulation", extra) + design
        out[name + ".sv"] = "\n".join(lines) + "\n"
        out[name + ".expected"] = "\n".join(stdout) + "\n"
        top = len(header(name, description, "simulation", extra))
        out[name + ".stderr"] = "".join(
            f"{name}.sv:{top + design.index(marked) + 1}:{marked.rindex(word) + 1}: {text}\n"
            for marked, word, text in stderr)
    for tag, (description, reason, design, (marked, word), message) in ERRORS.items():
        name = f"{PREFIX}_{tag}"
        # The error is at the word in the marked line of the design.
        top = len(header(name, description, "elaboration", ["", ""]))
        line = top + design.index(marked) + 1
        column = marked.rindex(word) + 1
        extra = [f":should_fail_because: {reason}",
                 f":expected_error: {line}:{column}: error: {message}"]
        lines = header(name, description, "elaboration", extra) + design
        out[name + ".sv"] = "\n".join(lines) + "\n"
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
