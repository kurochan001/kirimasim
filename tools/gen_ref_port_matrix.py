#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of ref ports (23.3.3.2; TEST_SUITE.md, "Mechanism
matrix").

  tools/gen_ref_port_matrix.py           # writes the files
  tools/gen_ref_port_matrix.py --check   # exit 1 if a file differs

The rule (1800-2023 23.3.3.2): a reference to a ref port is a hierarchical
reference to the variable that the instance connects. There is one variable
with two names, so that a write through either is read, and is an event,
through the other in the same time step.

The axes: the type of the port (integral, enumeration, packed structure,
real, string, class handle, named event, unpacked structure, fixed array,
queue, associative array) x what is connected (a whole variable, an element
of an array, an element of an array of arrays, a member of a structure, a
member of an element, and each of a variable and an element through the ref
port of an instance around) x the kind of the instance (module, interface,
program). All are simulation tests in tests/suite/hier/.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "hier"
PREFIX = "ref_port_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

# The type; two values; what $display shows of X, and of each value; and the
# event expression of X, or none where the type is not singular.
TYPES = {
    "integral": ("logic [11:0]", "12'h0a5", "12'hx3z", '"%h", X', "0a5", "x3z", "X"),
    "enumeration": ("colour", "RED", "BLUE", '"%s", X.name()', "RED", "BLUE", "X"),
    "packed_structure": ("pair", "'{3, 9}", "'{4, 1}", '"%0d,%0d", X.a, X.b', "3,9", "4,1", "X"),
    "real": ("real", "1.5", "-2.25", '"%0.2f", X', "1.50", "-2.25", "X"),
    "string": ("string", '"one"', '"two"', '"%s", X', "one", "two", "X"),
    "class_handle": ("item", "one", "two", '"%0d", X.n', "1", "2", "X"),
    "structure": ("record", "'{7, \"in\"}", "'{8, \"out\"}", '"%0d,%s", X.a, X.s', "7,in",
                  "8,out", "X.s"),
    "array": ("row", "'{1, 2, 3}", "'{4, 5, 6}", '"%0d,%0d,%0d", X[0], X[1], X[2]', "1,2,3",
              "4,5,6", "X[2]"),
    "queue": ("list", "{1}", "{2, 3}", '"%0d:%0d", X.size(), X[$]', "1:1", "2:3", "X.size()"),
    "associative": ("table_t", "'{5: 50}", "'{6: 60, 7: 70}", '"%0d:%0d", X.num(), X.exists(6)',
                    "1:0", "2:1", "X.num()"),
}
TYPEDEFS = {
    "enumeration": "typedef enum logic [1:0] {NONE, RED, BLUE} colour;",
    "packed_structure": "typedef struct packed { logic [3:0] a, b; } pair;",
    "class_handle": "package made; class item; int n; function new(int n); this.n = n; endfunction "
                    "endclass\n  item one = new(1), two = new(2); endpackage\nimport made::*;",
    "structure": "typedef struct { int a; string s; } record;",
    "array": "typedef int row[3];",
    "queue": "typedef int list[$];",
    "associative": "typedef int table_t[int];",
}
WHAT = {"integral": "an integral value", "enumeration": "an enumeration",
        "packed_structure": "a packed structure", "real": "a real number", "string": "a string",
        "class_handle": "a class handle", "event": "a named event",
        "structure": "an unpacked structure", "array": "a fixed array", "queue": "a queue",
        "associative": "an associative array"}
# The declaration of the variable around, the connection, and whether the
# instance is inside another one whose ref port it takes.
PLACES = {
    "variable": ("T v;", "v", False),
    "element": ("T v[3];", "v[1]", False),
    "element_of_arrays": ("T v[2][2:4];", "v[1][3]", False),
    "member": ("struct { int n; T f; } v;", "v.f", False),
    "member_of_element": ("struct { T f; T g; } v[2];", "v[1].g", False),
    "variable_through": ("T v;", "v", True),
    "element_through": ("T v[3];", "v[2]", True),
}
WHERE = {"variable": "a variable", "element": "an element of an array",
         "element_of_arrays": "an element of an array of arrays",
         "member": "a member of a structure", "member_of_element": "a member of an element",
         "variable_through": "a variable, through the ref port of an instance around",
         "element_through": "an element, through the ref port of an instance around"}
KINDS = ("module", "interface", "program")


def program(kind, name, place):
    """The source and the expected lines."""
    declared, connection, through = PLACES[place]
    # Nothing outside programs names what is in one (24.3).
    # The simulation ends with the last program (24.7), which waits for the
    # parent here.
    stay = ["  initial #9;"] if kind == "program" else []
    around = connection if kind == "program" else ("middle.inner" if through else "inner") + ".x"
    lines = ["`timescale 1ns/1ns"]
    if name == "event":
        # The second name of an event triggers it and waits for it.
        lines += [f"{kind} child(ref event x);",
                  '  initial begin @x $display("child sees it at %0t", $time); #1 -> x; end',
                  *stay, f"end{kind}"]
        body = ["  initial begin", f"    #1 -> {connection};",
                f"    @({connection}) $display(\"parent sees it at %0t\", $time);",
                *([] if kind == "program" else
                  [f"    #1 $display(\"%0d\", {connection} == {around});"]), "  end"]
        type_name = "event"
        expected = ["child sees it at 1", "parent sees it at 2",
                    *([] if kind == "program" else ["1"])]
    else:
        type_name, one, two, show, first, second, event = TYPES[name]
        if name in TYPEDEFS:
            lines.append(TYPEDEFS[name])
        shown = lambda x: "$display({}, " + show.replace("X", x).split(", ", 1)[1] + ")"
        line = lambda what, x: shown(x).format('"' + what + " " + show.split('"')[1] + '"')
        lines += [f"{kind} child(ref {type_name} x);",
                  "  initial begin",
                  f"    #1 {line('child reads', 'x')};",
                  f"    #1 x = {two};",
                  f"    @({event.replace('X', 'x')}) {line('child wakes to', 'x')};",
                  "  end", *stay, f"end{kind}"]
        body = ["  initial begin",
                f"    {connection} = {one};",
                f"    @({event.replace('X', connection)}) {line('parent wakes to', connection)};",
                f"    #1 {connection} = {one};",
                f"    #1 {around} = {two};",
                f"    {line('parent reads', connection)};",
                "  end"]
        expected = [f"child reads {first}", f"parent wakes to {second}", f"child wakes to {first}",
                    f"parent reads {second}"]
    if through:
        lines += [f"{kind if kind != 'program' else 'module'} outer(ref {type_name} y);",
                  "  child inner(y);", f"end{kind if kind != 'program' else 'module'}"]
    lines.append("module top;")
    lines.append("  " + declared.replace("T ", type_name + " "))
    lines.append(f"  {'outer middle' if through else 'child inner'}({connection});")
    lines += body
    lines.append("endmodule")
    return lines, expected


def header(name, description):
    return ["/*", f":name: {name}", f":description: {description}", ":tags: hier port ref",
            ":type: simulation", ":lrm: 1800-2023 23.3.3.2 6.22.2 23.2.2", ":oracle: spec",
            ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
            f":generator: gen_ref_port_matrix.py@{VERSION}", ":top_module: top",
            f":expected_stdout: @{name}.expected", "*/",
            "// Generated by tools/gen_ref_port_matrix.py; change the generator, not this file."]


def files():
    out = {}
    for kind in KINDS:
        for type_name in (*TYPES, "event"):
            for place, where in WHERE.items():
                if kind != "module" and (type_name, place) not in (
                        ("integral", "variable"), ("integral", "element"), ("queue", "variable"),
                        ("structure", "variable"), ("structure", "member_of_element"),
                        ("event", "variable"), ("array", "element_through")):
                    continue
                name = f"{PREFIX}{type_name}_{place}" + ("" if kind == "module" else f"_{kind}")
                lines, expected = program(kind, type_name, place)
                article = "an" if kind == "interface" else "a"
                text = header(name, f"A ref port of {article} {kind} for {WHAT[type_name]}, "
                                    f"connected to {where}") + lines
                out[f"{name}.sv"] = "\n".join(text) + "\n"
                out[f"{name}.expected"] = "\n".join(expected) + "\n"
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--out", type=Path, default=OUT, help=argparse.SUPPRESS)
    args = ap.parse_args()
    wanted = files()
    present = {p.name for p in args.out.glob(PREFIX + "*")} if args.out.exists() else set()
    stale = []
    for name, text in wanted.items():
        path = args.out / name
        if not path.exists() or path.read_text() != text:
            stale.append(path)
            if not args.check:
                path.write_text(text)
    for name in sorted(present - set(wanted)):
        stale.append(args.out / name)
        if not args.check:
            (args.out / name).unlink()
    if args.check and stale:
        for path in stale:
            print(f"out of date: {path.name}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
