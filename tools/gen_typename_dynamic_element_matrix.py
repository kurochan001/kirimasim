#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generate $typename of elements of dynamic objects as constants (20.6.1, #171).

20.6.1 says that when $typename is used as an elaboration-time constant, its
expression shall contain no hierarchical reference and no reference to an
element of a dynamic object. slang ee345d42 checked only the first rule; the
pinned slang patch for #171 rejects the second as well.

Axes: the element (an element and a range of a dynamic array, an element of
a queue and of an associative array, an element of a dynamic array that is
itself an element of a fixed-size array, a non-static class property through
a handle and through the implicit this); the place that needs a constant (a
localparam of a module, of a package and of a class, a generate condition,
a packed dimension through $bits, a parameter value of an instance). The
legal neighbours run: elements of fixed-size arrays, whole dynamic arrays, a
static class property, and $typename of dynamic elements in procedural code
of a module and of a class method, which is not an elaboration-time constant.
The expected values below follow from the standard.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "values"
PREFIX = "typename_dynamic_element"
GENERATOR = "gen_typename_dynamic_element_matrix.py"
VERSION = 1
MESSAGE = "references to elements of dynamic objects are not allowed in calls to '$typename'"

# tag: (description, reason, design lines, marked line, argument at the error)
ERRORS = {
    "localparam_dynamic_array": (
        "a localparam of a module is $typename of an element of a dynamic array",
        "the localparam B is $typename of dyn[0], an element of a dynamic array",
        ["module top;",
         "  byte dyn [];",
         "  localparam string B = $typename(dyn[0]);",
         '  initial $display("B=%s", B);',
         "endmodule"],
        "  localparam string B = $typename(dyn[0]);", "dyn[0]"),
    "generate_queue": (
        "a generate condition compares $typename of an element of a queue",
        "the generate condition uses $typename of q[0], an element of a queue",
        ["module top;",
         "  int q [$];",
         '  if ($typename(q[0]) == "int") begin : g',
         '    initial $display("int");',
         "  end",
         "endmodule"],
        '  if ($typename(q[0]) == "int") begin : g', "q[0]"),
    "package_associative": (
        "a localparam of a package is $typename of an element of an associative array",
        "the localparam K of the package is $typename of aa[\"k\"], an element of an"
        " associative array",
        ["package names_p;",
         "  int aa [string];",
         '  localparam string K = $typename(aa["k"]);',
         "endpackage",
         "module top;",
         '  initial $display("K=%s", names_p::K);',
         "endmodule"],
        '  localparam string K = $typename(aa["k"]);', 'aa["k"]'),
    "localparam_handle_property": (
        "a localparam of a module is $typename of a class property through a handle",
        "the localparam X is $typename of obj.x, a property of a class object",
        ["class item_c;",
         "  int x;",
         "endclass",
         "module top;",
         "  item_c obj;",
         "  localparam string X = $typename(obj.x);",
         '  initial $display("X=%s", X);',
         "endmodule"],
        "  localparam string X = $typename(obj.x);", "obj.x"),
    "class_localparam_property": (
        "a localparam of a class is $typename of a property of the class",
        "the localparam X of the class is $typename of x, a property of the class object",
        ["class item_c;",
         "  int x;",
         "  localparam string X = $typename(x);",
         "  function string get();",
         "    return X;",
         "  endfunction",
         "endclass",
         "module top;",
         "  item_c obj = new;",
         '  initial $display("X=%s", obj.get());',
         "endmodule"],
        "  localparam string X = $typename(x);", "x)"),
    "packed_dimension_range": (
        "a packed dimension takes $bits of $typename of a range of a dynamic array",
        "the packed dimension of v uses $typename of dyn[0:1], a range of a dynamic array",
        ["module top;",
         "  byte dyn [];",
         "  logic [$bits($typename(dyn[0:1])) - 1:0] v;",
         '  initial $display("%0d", $bits(v));',
         "endmodule"],
        "  logic [$bits($typename(dyn[0:1])) - 1:0] v;", "dyn[0:1]"),
    "localparam_nested_dynamic": (
        "a localparam is $typename of an element of a dynamic array inside a fixed-size array",
        "the localparam N is $typename of d2[1][0], an element of the dynamic array d2[1]",
        ["module top;",
         "  byte d2 [2][];",
         "  localparam string N = $typename(d2[1][0]);",
         '  initial $display("N=%s", N);',
         "endmodule"],
        "  localparam string N = $typename(d2[1][0]);", "d2[1][0]"),
    "instance_parameter": (
        "a parameter value of an instance is $typename of an element of a dynamic array",
        "the parameter T of u is $typename of dyn[0], an element of a dynamic array",
        ["module sub #(parameter string T = \"none\");",
         '  initial $display("T=%s", T);',
         "endmodule",
         "module top;",
         "  byte dyn [];",
         "  sub #(.T($typename(dyn[0]))) u();",
         "endmodule"],
        "  sub #(.T($typename(dyn[0]))) u();", "dyn[0]"),
}

# tag: (description, design lines, expected stdout lines)
LEGAL = {
    "fixed_neighbours": (
        "localparams are $typename of a fixed-size array element and of whole dynamic arrays",
        ["module top;",
         "  byte fixed [2];",
         "  byte dyn [];",
         "  byte d2 [2][];",
         "  localparam string A = $typename(fixed[0]);",
         "  localparam string D = $typename(dyn);",
         "  localparam string E = $typename(d2[1]);",
         '  initial $display("A=%s D=%s E=%s", A, D, E);',
         "endmodule"],
        ["A=byte D=byte$[] E=byte$[]"]),
    "static_property": (
        "a localparam is $typename of a static class property through a handle",
        ["class item_c;",
         "  static int sx;",
         "endclass",
         "module top;",
         "  item_c obj;",
         "  localparam string S = $typename(obj.sx);",
         '  initial $display("S=%s", S);',
         "endmodule"],
        ["S=int"]),
    "procedural": (
        "procedural code of a module and of a class method uses $typename of dynamic elements",
        ["class item_c;",
         "  int x;",
         "  int arr [];",
         "  function string names();",
         '    return {$typename(x), " ", $typename(arr[0])};',
         "  endfunction",
         "endclass",
         "module top;",
         "  byte dyn [];",
         "  int q [$];",
         "  item_c obj = new;",
         "  initial begin",
         "    dyn = new[1];",
         '    $display("%s %s", $typename(dyn[0]), $typename(q[0]));',
         '    $display("%s %s", $typename(obj.x), obj.names());',
         "  end",
         "endmodule"],
        ["byte int", "int int int"]),
}


def header(name, description, kind, extra):
    lines = ["/*", f":name: {name}", f":description: {description} (20.6.1)",
             ":tags: values", f":type: {kind}", ":lrm: 1800-2023 20.6.1",
             ":oracle: spec", ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
             ":issue: 171", f":generator: {GENERATOR}@{VERSION}", ":top_module: top"]
    return lines + extra + ["*/", f"// Generated by tools/{GENERATOR}; change the generator,"
                            " not this file."]


def files():
    out = {}
    for tag, (description, reason, design, marked, argument) in ERRORS.items():
        name = f"{PREFIX}_{tag}"
        # The error is at the argument of $typename in the marked line.
        top = len(header(name, description, "elaboration", ["", ""]))
        line = top + design.index(marked) + 1
        column = marked.index(argument) + 1
        extra = [f":should_fail_because: {reason}",
                 f":expected_error: {line}:{column}: error: {MESSAGE}"]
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
