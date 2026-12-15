#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generate type operators on elements of dynamic objects (6.23, #82).

6.23 says that the expression of a type operator shall not contain a
hierarchical reference or a reference to an element of a dynamic object
(A.10, note 21, says the same of type_reference). Class objects are dynamic
objects (8.19), so a non-static property of a class object is one of its
elements, as it is for $typename (20.6.1), which uses the same words. slang
ee345d42 checked only hierarchical references; the pinned slang patch for
#82 also rejects elements and slices of dynamic arrays, queues and
associative arrays and non-static class properties, wherever they appear in
the expression, with the helper that its $typename check uses.

Axes: the element (an element of a dynamic array, of a queue and of an
associative array, a slice of a dynamic array, an element of a dynamic
array inside a fixed-size array, a member of an element, an element used
as an index, a non-static class property); the spelling of a property (its
name alone, through a handle); the place of the type operator (a variable
declaration, a cast, a type parameter, a typedef, a type comparison of a
generate condition); the container (a module, an automatic function, a
class method, a package). The legal neighbours run: elements of fixed-size
arrays, a member of a fixed-size array element, whole dynamic arrays and
queues, a method of a dynamic array, a type comparison on a fixed-size
element, static class properties by name and through a handle, and a
parameter of a class. The expected values below follow from the standard.

Version 2 adds the class properties and parameters, and moves the queue of
whole_queue_class from a property into the method: as a non-static property
it is an element of the class object.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "values"
PREFIX = "type_operator_dynamic_element"
GENERATOR = "gen_type_operator_dynamic_element_matrix.py"
VERSION = 1
MESSAGE = "'type' expression cannot contain references to elements of dynamic objects"

# tag: (description, reason, design lines, marked line, the element at the error)
ERRORS = {
    "dynamic_array_variable": (
        "a variable is declared with the type of an element of a dynamic array",
        "type(da[0]) refers to an element of the dynamic array da",
        ["module top;",
         "  byte da [];",
         "  var type(da[0]) v;",
         '  initial $display("%0d", $bits(v));',
         "endmodule"],
        "  var type(da[0]) v;", "da[0]"),
    "queue_cast": (
        "a cast takes the type of an element of a queue",
        "type(q[0]) refers to an element of the queue q",
        ["module top;",
         "  int q [$];",
         "  int x = 7;",
         "  initial $display(\"%0d\", type(q[0])'(x));",
         "endmodule"],
        "  initial $display(\"%0d\", type(q[0])'(x));", "q[0]"),
    "associative_type_parameter": (
        "a type parameter defaults to the type of an element of an associative array",
        "type(aa[1]) refers to an element of the associative array aa",
        ["module top;",
         "  bit [4:0] aa [int];",
         "  parameter type T = type(aa[1]);",
         "  T v;",
         '  initial $display("%0d", $bits(v));',
         "endmodule"],
        "  parameter type T = type(aa[1]);", "aa[1]"),
    "slice_typedef": (
        "a typedef takes the type of a slice of a dynamic array",
        "type(da[0:1]) refers to elements of the dynamic array da",
        ["module top;",
         "  byte da [];",
         "  typedef type(da[0:1]) pair_t;",
         '  initial $display("pair_t");',
         "endmodule"],
        "  typedef type(da[0:1]) pair_t;", "da[0:1]"),
    "nested_in_fixed_array": (
        "a variable takes the type of an element of a dynamic array inside a fixed-size array",
        "type(d2[1][0]) refers to an element of the dynamic array d2[1]",
        ["module top;",
         "  byte d2 [2][];",
         "  var type(d2[1][0]) v;",
         '  initial $display("%0d", $bits(v));',
         "endmodule"],
        "  var type(d2[1][0]) v;", "d2[1][0]"),
    "member_of_element": (
        "a variable takes the type of a member of an element of a dynamic array",
        "type(sd[0].m) refers to sd[0], an element of the dynamic array sd",
        ["module top;",
         "  typedef struct { int m; } s_t;",
         "  s_t sd [];",
         "  var type(sd[0].m) v;",
         '  initial $display("%0d", $bits(v));',
         "endmodule"],
        "  var type(sd[0].m) v;", "sd[0]"),
    "element_as_index": (
        "a variable takes the type of a fixed-size array element indexed by a dynamic element",
        "the index of fa[da[0]] refers to an element of the dynamic array da",
        ["module top;",
         "  byte fa [4];",
         "  int da [];",
         "  var type(fa[da[0]]) v;",
         '  initial $display("%0d", $bits(v));',
         "endmodule"],
        "  var type(fa[da[0]]) v;", "da[0]"),
    "automatic_function": (
        "a variable of an automatic function takes the type of an element of a local queue",
        "type(q[0]) refers to an element of the queue q",
        ["module top;",
         "  function automatic int width();",
         "    int q [$];",
         "    var type(q[0]) v;",
         "    return $bits(v);",
         "  endfunction",
         '  initial $display("%0d", width());',
         "endmodule"],
        "    var type(q[0]) v;", "q[0]"),
    "class_method": (
        "a variable of a class method takes the type of an element of a dynamic array property",
        "type(da[0]) refers to an element of the dynamic array da",
        ["class holder;",
         "  byte da [];",
         "  function int width();",
         "    var type(da[0]) v;",
         "    return $bits(v);",
         "  endfunction",
         "endclass",
         "module top;",
         "  holder h;",
         "  initial begin",
         "    h = new;",
         '    $display("%0d", h.width());',
         "  end",
         "endmodule"],
        "    var type(da[0]) v;", "da[0]"),
    "package_typedef": (
        "a typedef of a package takes the type of an element of a dynamic array",
        "type(pda[0]) refers to an element of the dynamic array pda",
        ["package holder_p;",
         "  byte pda [];",
         "  typedef type(pda[0]) elem_t;",
         "endpackage",
         "module top;",
         '  initial $display("%0d", $bits(holder_p::elem_t));',
         "endmodule"],
        "  typedef type(pda[0]) elem_t;", "pda[0]"),
    "generate_comparison": (
        "a generate condition compares the type of an element of a dynamic array",
        "type(da[0]) refers to an element of the dynamic array da",
        ["module top;",
         "  byte da [];",
         "  if (type(da[0]) == type(byte)) begin : g",
         '    initial $display("byte");',
         "  end",
         "endmodule"],
        "  if (type(da[0]) == type(byte)) begin : g", "da[0]"),
    "property_name": (
        "a variable of a class method takes the type of a non-static property named alone",
        "type(x) refers to x of the class object that the method runs on",
        ["class holder;",
         "  bit [4:0] x;",
         "  function int width();",
         "    var type(x) v;",
         "    return $bits(v);",
         "  endfunction",
         "endclass",
         "module top;",
         "  holder h;",
         "  initial begin",
         "    h = new;",
         '    $display("%0d", h.width());',
         "  end",
         "endmodule"],
        "    var type(x) v;", "x"),
    "property_handle": (
        "a variable of a class method takes the type of a non-static property through a handle",
        "type(o.x) refers to x of the class object that the handle o names",
        ["class holder;",
         "  bit [4:0] x;",
         "  function int width(holder o);",
         "    var type(o.x) v;",
         "    return $bits(v);",
         "  endfunction",
         "endclass",
         "module top;",
         "  holder h;",
         "  initial begin",
         "    h = new;",
         '    $display("%0d", h.width(h));',
         "  end",
         "endmodule"],
        "    var type(o.x) v;", "o.x"),
    "property_module_handle": (
        "a variable of a module takes the type of a non-static property through a handle",
        "type(h.x) refers to x of the class object that the handle h names",
        ["class holder;",
         "  bit [4:0] x;",
         "endclass",
         "module top;",
         "  holder h;",
         "  var type(h.x) v;",
         '  initial $display("%0d", $bits(v));',
         "endmodule"],
        "  var type(h.x) v;", "h.x"),
}

# tag: (description, design lines, expected stdout lines)
LEGAL = {
    "fixed_element": (
        "a variable takes the type of an element of a fixed-size array",
        ["module top;",
         "  byte fa [2];",
         "  var type(fa[0]) v;",
         "  initial begin",
         "    v = 8'd9;",
         '    $display("%0d %0d", v, $bits(v));',
         "  end",
         "endmodule"],
        ["9 8"]),
    "fixed_element_member": (
        "a variable takes the type of a member of an element of a fixed-size array",
        ["module top;",
         "  typedef struct { int m; } s_t;",
         "  s_t sf [2];",
         "  var type(sf[1].m) v;",
         "  initial begin",
         "    v = 5;",
         '    $display("%0d %0d", v, $bits(v));',
         "  end",
         "endmodule"],
        ["5 32"]),
    "whole_dynamic_array": (
        "a variable takes the type of a whole dynamic array",
        ["module top;",
         "  int da [];",
         "  var type(da) v;",
         "  initial begin",
         "    v = new[3];",
         '    $display("%0d", v.size());',
         "  end",
         "endmodule"],
        ["3"]),
    "size_method": (
        "a variable takes the type of the size method of a dynamic array",
        ["module top;",
         "  int da [];",
         "  var type(da.size()) n;",
         "  initial begin",
         "    n = 4;",
         '    $display("%0d %0d", n, $bits(n));',
         "  end",
         "endmodule"],
        ["4 32"]),
    "whole_queue_class": (
        "a variable of a class method takes the type of a whole queue of the method",
        ["class holder;",
         "  function int count();",
         "    int q [$];",
         "    var type(q) w;",
         "    w.push_back(1);",
         "    w.push_back(2);",
         "    return w.size();",
         "  endfunction",
         "endclass",
         "module top;",
         "  holder h;",
         "  initial begin",
         "    h = new;",
         '    $display("%0d", h.count());',
         "  end",
         "endmodule"],
        ["2"]),
    "static_property_name": (
        "a variable of a class method takes the type of a static property named alone",
        ["class holder;",
         "  static bit [4:0] sx;",
         "  function int width();",
         "    var type(sx) v;",
         "    v = 5'd17;",
         "    return v + 100 * $bits(v);",
         "  endfunction",
         "endclass",
         "module top;",
         "  holder h;",
         "  initial begin",
         "    h = new;",
         '    $display("%0d", h.width());',
         "  end",
         "endmodule"],
        ["517"]),
    "static_property_handle": (
        "a variable of a class method takes the type of a static property through a handle",
        ["class holder;",
         "  static bit [4:0] sx;",
         "  function int width(holder o);",
         "    var type(o.sx) v;",
         "    v = 5'd17;",
         "    return v + 100 * $bits(v);",
         "  endfunction",
         "endclass",
         "module top;",
         "  holder h;",
         "  initial begin",
         "    h = new;",
         '    $display("%0d", h.width(h));',
         "  end",
         "endmodule"],
        ["517"]),
    "class_parameter": (
        "a variable of a class method takes the type of a parameter of the class",
        ["class holder #(parameter bit [5:0] W = 6'd9);",
         "  function int width();",
         "    var type(W) v;",
         "    v = W + 1;",
         "    return v + 100 * $bits(v);",
         "  endfunction",
         "endclass",
         "module top;",
         "  holder #(6'd20) h;",
         "  initial begin",
         "    h = new;",
         '    $display("%0d", h.width());',
         "  end",
         "endmodule"],
        ["621"]),
    "generate_comparison_fixed": (
        "a generate condition compares the type of an element of a fixed-size array",
        ["module top;",
         "  byte fa [2];",
         "  if (type(fa[0]) == type(byte)) begin : g",
         '    initial $display("byte");',
         "  end",
         "endmodule"],
        ["byte"]),
}


def header(name, description, kind, extra):
    lines = ["/*", f":name: {name}", f":description: {description} (6.23)",
             ":tags: values", f":type: {kind}", ":lrm: 1800-2023 6.23",
             ":oracle: spec", ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
             ":issue: 82", f":generator: {GENERATOR}@{VERSION}", ":top_module: top"]
    return lines + extra + ["*/", f"// Generated by tools/{GENERATOR}; change the generator,"
                            " not this file."]


def files():
    out = {}
    for tag, (description, reason, design, marked, element) in ERRORS.items():
        name = f"{PREFIX}_{tag}"
        # The error is at the element of the dynamic array.
        top = len(header(name, description, "elaboration", ["", ""]))
        line = top + design.index(marked) + 1
        column = marked.index(element) + 1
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
