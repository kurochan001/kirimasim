#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generate ==? and !=? between handles (11.4.6, #287).

The last paragraph of 11.4.6 makes the wildcard equality operators equivalent to
the logical equality operators when the operands are class handles, interface
class handles, chandles or the literal null. Table 11-1 gives them integral
operands, the general rule; the paragraph is the specific one.

Axes of the legal tests: the pair of types (one class, a base and a derived
class in either order, an interface class and a class that implements it, two
interface classes, chandles); where the operands are (variables, properties of
an object, elements of an array and of a queue, results of functions); where
the expression is (procedures, a static and an automatic task, a method, a
branch of a fork, always_comb, an if, a conditional operator, an assertion). A
constraint is not among them: 18.3 bars four-state operators there. Each test
prints ==?, !=?, == and != for equal handles, different handles and null on
either side; the last two are the values the first two have to have. A chandle
that is not null comes from DPI-C code.

Illegal neighbours: events, virtual interfaces, strings, reals, unpacked arrays,
a handle and an integral value, a class handle and a chandle, and handles of
classes that are not related.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "values"
PREFIX = "wildcard_handle_"
VERSION = 1
MARK = "<^>"
CLASSES = ["interface class icls;", "  pure virtual function int id();", "endclass",
           "interface class jcls extends icls;", "endclass", "class base implements jcls;",
           "  virtual function int id();", "    return 1;", "  endfunction", "endclass",
           "class derived extends base;", "endclass"]

# Pairs of types: tag -> (description, type of a, type of b).
PAIRS = {
    "class": ("handles of one class", "base", "base"),
    "derived_left": ("a handle of a derived class and one of its base", "derived", "base"),
    "derived_right": ("a handle of a base class and one of a derived class", "base", "derived"),
    "interface_left": ("an interface class handle and a class handle", "icls", "base"),
    "interface_right": ("a class handle and an interface class handle", "base", "icls"),
    "interface_both": ("handles of two interface classes", "icls", "jcls"),
}
# Operands: tag -> (description, declarations, a, b); {A} and {B} are the types.
OPERANDS = {
    "variable": ("variables", ["{A} a;", "{B} b;"], "a", "b"),
    "property": ("properties of an object",
                 ["class box;", "  {A} a;", "  {B} b;", "endclass", "box k = new;"], "k.a", "k.b"),
    "element": ("elements of unpacked arrays", ["{A} a [2];", "{B} b [2];"], "a[1]", "b[0]"),
    "queue": ("elements of queues", ["{A} a [$] = '{{null}};", "{B} b [$] = '{{null}};"], "a[0]",
              "b[0]"),
}
# Places: tag -> (description, lines; {line} prints once with a and b set).
PLACES = {
    "static_task": ("a static task", ["task run;", "  {show}", "endtask",
                                      "initial begin", "  {set}", "  run();", "end"]),
    "automatic_task": ("an automatic task", ["task automatic run(base x, derived y);",
                                             "  $display(\"%b %b\", x ==? y, x !=? y);", "endtask",
                                             "initial begin", "  {set}", "  run(a, b);", "end"]),
    "method": ("a method", ["class user;", "  function void run(base x, derived y);",
                            "    $display(\"%b %b\", x ==? y, x !=? y);", "  endfunction",
                            "endclass", "user u = new;", "initial begin", "  {set}",
                            "  u.run(a, b);", "end"]),
    "fork": ("a branch of a fork", ["initial begin", "  {set}", "  fork", "    {show}", "  join",
                                    "end"]),
    "always_comb": ("an always_comb procedure", ["logic e, n;", "always_comb begin",
                                                 "  e = a ==? b;", "  n = a !=? b;", "end",
                                                 "initial begin", "  {set}",
                                                 "  #1 $display(\"%b %b\", e, n);", "end"]),
    "condition": ("an if and a conditional operator",
                  ["initial begin", "  {set}", "  if (a ==? b) $write(\"1 \"); else $write(\"0 \");",
                   "  $display(\"%s\", (a !=? b) ? \"1\" : \"0\");", "end"]),
    "assertion": ("immediate assertions", ["initial begin", "  {set}",
                                           "  assert (a ==? b) $write(\"1 \"); else $write(\"0 \");",
                                           "  assert (a !=? b) $display(\"1\"); else $display(\"0\");",
                                           "end"]),
    "function_result": ("operands that functions return",
                        ["function automatic base left(); return a; endfunction",
                         "function automatic derived right(); return b; endfunction",
                         "initial begin", "  {set}",
                         "  $display(\"%b %b\", left() ==? right(), left() !=? right());", "end"]),
}
OPERATORS = ("==?", "!=?", "==", "!=")


def header(name, description, error=None, extra=()):
    lines = ["/*", f":name: {name}", f":description: {description}", ":tags: values class",
             f":type: {'elaboration' if error else 'simulation'}", ":lrm: 1800-2023 11.4.6 11.4.5",
             ":oracle: spec", ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
             ":issue: 287", f":generator: gen_wildcard_handle_matrix.py@{VERSION}",
             ":top_module: top", *extra]
    if error:
        lines += [f":should_fail_because: {description}", ":expected_error: {where}"]
    else:
        lines += [f":expected_stdout: @{name}.expected", f":expected_stderr: @{name}.stderr"]
    return lines + ["*/",
                    "// Generated by tools/gen_wildcard_handle_matrix.py; edit the generator."]


def legal(name, description, rows, output, extra=()):
    name = PREFIX + name
    return {name + ".sv": "\n".join(header(name, description, extra=extra) + rows) + "\n",
            name + ".expected": "\n".join(output) + "\n", name + ".stderr": ""}


def illegal(name, description, rows, message):
    name = PREFIX + "illegal_" + name
    rows = header(name, description, True) + rows
    line = next(i for i, row in enumerate(rows) if MARK in row)
    column = rows[line].index(MARK) + 1
    rows[line] = rows[line].replace(MARK, "", 1)
    text = "\n".join(rows) + "\n"
    return {name + ".sv": text.replace("{where}", f"{line + 1}:{column}: error: {message}")}


def show(a, b):
    """The four operators on a pair, and on null with each of the two."""
    values = ", ".join(f"{a} {op} {b}" for op in OPERATORS)
    nulls = ", ".join(f"{a} {op} null, null {op} {b}" for op in OPERATORS[:2])
    return [f'$display("%b%b%b%b %b%b%b%b", {values}, {nulls});']


def shown(a, b):
    """What show prints when the operands name the objects a and b (None: null)."""
    def bits(*values):
        return "".join(str(int(v)) for v in values)
    return (bits(a == b, a != b, a == b, a != b) + " " +
            bits(a is None, b is None, a is not None, b is not None))


def legal_files():
    out = {}
    states = [("first", "first"), ("first", "second"), ("first", None), (None, "second"),
              (None, None)]
    for pair, (text, left, right) in PAIRS.items():
        for where, (place, declare, a, b) in OPERANDS.items():
            rows = CLASSES + ["module top;"]
            rows += ["  " + row.format(A=left, B=right) for row in declare]
            rows += ["  derived first = new, second = new;", "  initial begin"]
            lines = []
            for x, y in states:
                rows.append(f"    {a} = {x or 'null'}; {b} = {y or 'null'};")
                rows += ["    " + row for row in show(a, b)]
                lines.append(shown(x, y))
            rows += ["  end", "endmodule"]
            out.update(legal(f"{pair}_{where}", f"==? and !=? on {text}, {place}", rows, lines))
    for tag, (text, body) in PLACES.items():
        for state, setup, output in (("same", "b = new; a = b;", "1 0"),
                                     ("other", "b = new; a = new;", "0 1")):
            rows = CLASSES + ["module top;", "  base a;", "  derived b;"]
            rows += ["  " + row.replace("{set}", setup)
                     .replace("{show}", '$display("%b %b", a ==? b, a !=? b);') for row in body]
            rows.append("endmodule")
            out.update(legal(f"in_{tag}_{state}", f"==? and !=? on class handles in {text}", rows,
                             [output]))
    # chandles: null without C code, others from DPI-C.
    out.update(legal(
        "chandle_null", "==? and !=? on chandles that are null",
        ["module top;", "  chandle a, b;", "  initial begin"] + ["    " + r for r in show("a", "b")] +
        ["  end", "endmodule"], [shown(None, None)]))
    out[PREFIX + "chandle.c"] = (
        "// Copyright (c) 2026 The kirimasim Authors\n"
        "// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception\n"
        "// Generated by tools/gen_wildcard_handle_matrix.py; edit the generator.\n"
        "static int objects[2];\nvoid *object(int i) {\n    return &objects[i & 1];\n}\n")
    rows = ["module top;", "  import \"DPI-C\" function chandle object(int i);", "  chandle a, b;",
            "  initial begin"]
    lines = []
    for x, y in ((0, 0), (0, 1), (0, None), (None, 1), (None, None)):
        rows.append(f"    a = {'null' if x is None else f'object({x})'}; "
                    f"b = {'null' if y is None else f'object({y})'};")
        rows += ["    " + row for row in show("a", "b")]
        lines.append(shown(x, y))
    rows += ["  end", "endmodule"]
    out.update(legal("chandle", "==? and !=? on chandles from DPI-C code", rows, lines,
                     [f":dpi_c: @{PREFIX}chandle.c"]))
    # null with null: a constant expression as well.
    out.update(legal(
        "null_both", "==? and !=? on two literals null",
        ["module top;", "  localparam bit E = null ==? null;", "  localparam bit N = null !=? null;",
         '  initial $display("%b %b %b %b", null ==? null, null !=? null, E, N);', "endmodule"],
        ["1 0 1 0"]))
    return out


# Illegal operands: tag -> (description, lines before top, declarations, a, b, types in the message).
ILLEGAL = {
    "event": ("events", [], ["event a, b;"], "a", "b", ("event", "event")),
    "event_null": ("an event and null", [], ["event a;"], "a", "null", ("event", "null")),
    "virtual_interface": ("virtual interfaces", ["interface bus_if;", "endinterface"],
                          ["virtual bus_if a, b;"], "a", "b",
                          ("virtual interface bus_if", "virtual interface bus_if")),
    "string": ("strings", [], ["string a, b;"], "a", "b", ("string", "string")),
    "real": ("reals", [], ["real a, b;"], "a", "b", ("real", "real")),
    "class_int": ("a class handle and an integer", ["class k;", "endclass"], ["k a;", "int b;"],
                  "a", "b", ("k", "int")),
    "class_chandle": ("a class handle and a chandle", ["class k;", "endclass"],
                      ["k a;", "chandle b;"], "a", "b", ("k", "chandle")),
    "unrelated_classes": ("handles of classes that are not related",
                          ["class k;", "endclass", "class l;", "endclass"], ["k a;", "l b;"], "a",
                          "b", ("k", "l")),
}


def illegal_files():
    out = {}
    for tag, (text, before, declare, a, b, types) in ILLEGAL.items():
        for name, op in (("equal", "==?"), ("differ", "!=?")):
            rows = before + ["module top;"] + ["  " + row for row in declare]
            rows += ["  logic r;", f"  initial r = {a} {MARK}{op} {b};", "endmodule"]
            out.update(illegal(f"{tag}_{name}", f"{op} on {text}", rows,
                               f"invalid operands to binary expression ('{types[0]}' and "
                               f"'{types[1]}')"))
    return out


def files():
    return legal_files() | illegal_files()


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    bad = False
    for name, text in files().items():
        path = OUT / name
        if args.check:
            if not path.exists() or path.read_text(encoding="utf-8") != text:
                print(f"{name}: run tools/gen_wildcard_handle_matrix.py", file=sys.stderr)
                bad = True
        else:
            path.write_text(text, encoding="utf-8")
    return int(bad)


if __name__ == "__main__":
    sys.exit(main())
