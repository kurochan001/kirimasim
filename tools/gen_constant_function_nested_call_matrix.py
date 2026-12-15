#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generate constant calls of functions that call others where constants are required (13.4.3, #82).

13.4.3 says that a constant function shall not call constant functions in
any context that requires a constant expression, so a function whose body
does so is not a constant function, and a call of it where a constant
expression is required is an error. slang ee345d42 evaluated such calls;
the pinned slang patch for #82 rejects them.

Axes: the context in the body of the function f that holds the call of g
(the range of a local variable, a local parameter, an unpacked dimension, a
declaration in a named block, the width of a size cast, the bounds of a
part-select, the count of a replication); how g is named (a function of the
module, of a package with its scope, imported from a package, a static
method of a class, a function of the compilation unit); the constant
expression that calls f (a local parameter, a parameter, a packed
dimension, the condition of a generate construct); where f and g are
declared (a module, a package, a class, the compilation unit); and f calling
g through a function h that holds the call. Legal neighbours, the same with
or without the patch: f called at run time (except where g gives the bounds
of a part-select or the count of a replication, which the simulator does
not run yet), f calling g in an ordinary expression, f with $clog2 or a
parameter in its local range. An illegal
neighbour rejected before as well: a function declared in a generate block.
The expected values below follow from 13.4.3 and 11.4.12.1, independently
of SIR.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "values"
PREFIX = "constant_function_nested_call_"
VERSION = 1
G = "function automatic int g(input int a); return a + 1; endfunction"
STATIC_G = "static function int g(input int a); return a + 1; endfunction"

# tag, description, body of f with {g} for the call of g, value of f(5)
PLACES = [
    ("range", "the range of a local variable",
     ["logic [{g}(6):0] v;", "v = a;", "return v;"], 5),
    ("localparam", "the value of a local parameter",
     ["localparam int L = {g}(1);", "return a + L;"], 7),
    ("unpacked", "an unpacked dimension of a local array",
     ["int arr [{g}(1)];", "arr[0] = a;", "return arr[0] + $size(arr);"], 7),
    ("block", "the range of a variable of a named block",
     ["begin : b", "  logic [{g}(2):0] w;", "  w = a;", "  return w;", "end"], 5),
    ("cast", "the width of a size cast", ["return {g}(3)'(a + 16);"], 5),
    ("select", "the bounds of a part-select",
     ["logic [7:0] v;", "v = a + 16;", "return v[{g}(2):0];"], 5),
    ("replicate", "the count of a replication",
     ["logic [7:0] v;", "v = {{{g}(1){{a[3:0]}}}};", "return v;"], 85),
]

# tag, description, declarations before the module, lines in the module,
# spelling of the call of g
CALLEES = [
    ("module", "a function of the module", [], [G], "g"),
    ("package", "a package function named with its scope",
     ["package q;", "  " + G, "endpackage"], [], "q::g"),
    ("import", "a package function imported into the module",
     ["package q;", "  " + G, "endpackage"], ["import q::g;"], "g"),
    ("class", "a static method of a class",
     ["class K;", "  " + STATIC_G, "endclass"], [], "K::g"),
    ("unit", "a function of the compilation unit", [G], [], "g"),
]

# tag, description, line with the constant expression, line that shows it
CONTEXTS = [
    ("localparam", "a local parameter", "localparam int P = @{f}(5);",
     'initial $display("%0d", P);'),
    ("parameter", "a parameter", "parameter int P = @{f}(5);", 'initial $display("%0d", P);'),
    ("packed", "a packed dimension", "logic [@{f}(5):0] x;",
     'initial $display("%0d", $bits(x));'),
    ("generate", "the condition of a generate construct",
     "if (@{f}(5) > 0) begin : gb\n  end", 'initial $display("%0d", 1);'),
]
# Places whose run-time form the simulator reports as not supported yet.
RUNTIME_UNSUPPORTED = ("select", "replicate")
MESSAGE = ("cannot call '{name}' in a constant expression because it calls a function where a "
           "constant expression is required")


def function(name, body, static=False):
    opening = (f"static function int {name}(input int a);" if static else
               f"function automatic int {name}(input int a);")
    return [opening] + ["  " + row for row in body] + ["endfunction"]


def indent(rows, by="  "):
    return [by + row if row else row for row in "\n".join(rows).split("\n")]


def header(name, description, error):
    lines = ["/*", f":name: {name}", f":description: {description} (#82)", ":tags: values",
             f":type: {'elaboration' if error else 'simulation'}", ":lrm: 1800-2023 13.4.3",
             ":oracle: spec", ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
             ":issue: 82", f":generator: gen_constant_function_nested_call_matrix.py@{VERSION}",
             ":top_module: top"]
    if error:
        lines += [f":should_fail_because: {description}", ":expected_error: {where}"]
    else:
        lines += [f":expected_stdout: @{name}.expected", f":expected_stderr: @{name}.stderr"]
    return lines + ["*/", "// Generated by tools/gen_constant_function_nested_call_matrix.py; "
                    "edit the generator."]


def finish(name, rows, message=None, output=None):
    if message is None:
        text = "\n".join(rows) + "\n"
        return {name + ".sv": text, name + ".expected": "\n".join(output) + "\n",
                name + ".stderr": ""}
    rows = "\n".join(rows).split("\n")
    line = next(i for i, row in enumerate(rows) if "@" in row and not row.startswith(":"))
    column = rows[line].index("@") + 1
    rows[line] = rows[line].replace("@", "", 1)
    text = "\n".join(rows) + "\n"
    return {name + ".sv": text.replace("{where}", f"{line + 1}:{column}: error: {message}")}


def design(place, callee, context, f_name="f"):
    """f and g in the module (or g where the callee puts it), f called in the context."""
    _, _, body, _ = place
    _, _, before, inside, spelling = callee
    _, _, use, show = context
    f = function("f", [row.format(g=spelling) for row in body])
    return before + ["module top;"] + indent(inside + f + [use.format(f=f_name), show]) + [
        "endmodule"]


def files():
    out = {}
    module, localparam = CALLEES[0], CONTEXTS[0]
    range_place = PLACES[0]
    # The place of the call of g in f.
    for place in PLACES:
        tag, description = place[0], place[1]
        name = f"{PREFIX}{tag}"
        text = (f"a local parameter set by a call of f, which calls a function in {description}")
        out.update(finish(name, header(name, text, True) + design(place, module, localparam),
                          MESSAGE.format(name="f")))
    # How g is named.
    for callee in CALLEES[1:]:
        name = f"{PREFIX}callee_{callee[0]}"
        text = (f"a local parameter set by a call of f, which calls {callee[1]} in the range of "
                "a local variable")
        out.update(finish(name, header(name, text, True) + design(range_place, callee,
                                                                  localparam),
                          MESSAGE.format(name="f")))
    # The constant expression that calls f.
    for context in CONTEXTS[1:]:
        name = f"{PREFIX}context_{context[0]}"
        text = (f"{context[1]} that calls f, which calls a function in the range of a local "
                "variable")
        out.update(finish(name, header(name, text, True) + design(range_place, module, context),
                          MESSAGE.format(name="f")))
    # Where f and g are declared.
    body = [row.format(g="g") for row in range_place[2]]
    holders = [
        ("package", "a package", ["package q;"] + indent([G] + function("f", body)) +
         ["endpackage"], "q::f"),
        ("class", "a class", ["class K;"] + indent([STATIC_G] + function("f", body, True)) +
         ["endclass"], "K::f"),
        ("unit", "the compilation unit", [G] + function("f", body), "f"),
    ]
    for tag, description, before, call in holders:
        name = f"{PREFIX}holder_{tag}"
        text = (f"a local parameter set by a call of f of {description}, which calls a function "
                "in the range of a local variable")
        rows = before + ["module top;", f"  localparam int P = @{call}(5);",
                         '  initial $display("%0d", P);', "endmodule"]
        out.update(finish(name, header(name, text, True) + rows, MESSAGE.format(name="f")))
    # f calls h in an ordinary expression, and h calls g in a constant context.
    name = f"{PREFIX}through_function"
    text = ("a local parameter set by a call of f, which calls h, which calls a function in the "
            "range of a local variable")
    rows = ["module top;"] + indent(
        [G] + function("h", body) + function("f", ["return @h(a) + 1;"]) +
        ["localparam int P = f(5);", 'initial $display("%0d", P);']) + ["endmodule"]
    out.update(finish(name, header(name, text, True) + rows, MESSAGE.format(name="h")))
    # Illegal neighbour, rejected before as well (13.4.3: not declared in a generate block).
    name = f"{PREFIX}neighbour_generate"
    text = "a local parameter set by a call of a function declared in a generate block"
    rows = ["module top;", "  if (1) begin : gb",
            "    function automatic int f(input int a); return a + 1; endfunction", "  end",
            "  localparam int P = @gb.f(5);", '  initial $display("%0d", P);', "endmodule"]
    out.update(finish(name, header(name, text, True) + rows,
                      "cannot call a function declared inside a generate block in a constant "
                      "expression"))
    # Legal neighbours: each f called at run time.
    for place in PLACES:
        tag, description, body_rows, value = place
        if tag in RUNTIME_UNSUPPORTED:
            continue
        name = f"{PREFIX}legal_runtime_{tag}"
        text = f"a run-time call of f, which calls a function in {description}"
        f = function("f", [row.format(g="g") for row in body_rows])
        rows = ["module top;"] + indent([G] + f + ['initial $display("%0d", f(5));']) + [
            "endmodule"]
        out.update(finish(name, header(name, text, False) + rows, output=[str(value)]))
    # Legal neighbours: constant functions.
    legal = [
        ("legal_ordinary", "a local parameter set by a call of f, which calls a function in an "
         "ordinary expression", [G] + function("f", ["return g(a) * 2;"]), 12),
        ("legal_system", "a local parameter set by a call of f, which calls $clog2 in the range "
         "of a local variable",
         function("f", ["logic [$clog2(64):0] v;", "v = a + 64;", "return v;"]), 69),
        ("legal_parameter", "a local parameter set by a call of f, which uses a parameter in the "
         "range of a local variable",
         ["localparam int W = 3;"] + function("f", ["logic [W:0] v;", "v = a + 16;",
                                                    "return v;"]), 5),
    ]
    for tag, text, rows, value in legal:
        name = PREFIX + tag
        rows = ["module top;"] + indent(rows + ["localparam int P = f(5);",
                                                'initial $display("%0d", P);']) + ["endmodule"]
        out.update(finish(name, header(name, text, False) + rows, output=[str(value)]))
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
                print(f"{name}: run tools/gen_constant_function_nested_call_matrix.py",
                      file=sys.stderr)
                bad = True
        else:
            path.write_text(text, encoding="utf-8")
    return int(bad)


if __name__ == "__main__":
    sys.exit(main())
