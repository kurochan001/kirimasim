#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generate member initializers in structures that hold a union (7.2.2, #82).

7.2.2 lets members of unpacked structures have default values, except
members of unpacked structures that contain a union (and members of packed
structures). slang ee345d42 accepted an initializer in an unpacked
structure with a union member; the pinned slang patch for #82 rejects it.
The patch counts a union that is a member of the structure itself.

Axes: the union (a packed union through a typedef, an anonymous packed
union); the initialized member (another member before or after the union,
the union itself); the place of the structure type (a typedef of a module,
of a package and of an automatic function, an anonymous structure of a
module variable, a class property and an interface variable). The legal neighbours run: a structure without a union
with initializers, a structure with a union and no initializers, a
structure with a packed structure member and an initializer, and a class
property. Unpacked and tagged unions are left out: the simulator does not
support them yet. The expected values below follow from the standard.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "values"
PREFIX = "struct_union_member_initializer"
GENERATOR = "gen_struct_union_member_initializer_matrix.py"
VERSION = 1
MESSAGE = "members of an unpacked structure that contains a union can not have initializers"
UNION = "  typedef union packed { bit [3:0] p; bit [3:0] q; } u_t;"

# tag: (description, reason, design lines, marked line, the initializer at the error)
ERRORS = {
    "typedef_packed_union": (
        "a structure typedef with a packed union member initializes another member",
        "the structure s_t has the union member u and an initializer for a",
        ["module top;", UNION,
         "  typedef struct { u_t u; int a = 1; } s_t;",
         "  s_t s;",
         '  initial $display("%0d", s.a);',
         "endmodule"],
        "  typedef struct { u_t u; int a = 1; } s_t;", "= 1"),
    "anonymous_packed_union": (
        "an anonymous structure with an anonymous packed union member initializes a member",
        "the structure of s has the union member u and an initializer for c",
        ["module top;",
         "  struct { union packed { bit [3:0] x; bit [3:0] y; } u; int c = 2; } s;",
         '  initial $display("%0d", s.c);',
         "endmodule"],
        "  struct { union packed { bit [3:0] x; bit [3:0] y; } u; int c = 2; } s;", "= 2"),
    "union_member_itself": (
        "a structure typedef gives its union member an initializer",
        "the structure s_t has an initializer for its union member u",
        ["module top;", UNION,
         "  typedef struct { u_t u = 4'h3; int a; } s_t;",
         "  s_t s;",
         '  initial $display("%h", s.u);',
         "endmodule"],
        "  typedef struct { u_t u = 4'h3; int a; } s_t;", "= 4'h3"),
    "member_before_union": (
        "a structure typedef initializes a member declared before its union member",
        "the structure s_t has an initializer for a and the union member u after it",
        ["module top;", UNION,
         "  typedef struct { int a = 1; u_t u; } s_t;",
         "  s_t s;",
         '  initial $display("%0d", s.a);',
         "endmodule"],
        "  typedef struct { int a = 1; u_t u; } s_t;", "= 1"),
    "package_typedef": (
        "a structure typedef of a package with a union member initializes another member",
        "the structure s_t of the package has the union member u and an initializer for a",
        ["package shapes_p;", UNION,
         "  typedef struct { u_t u; int a = 3; } s_t;",
         "endpackage",
         "module top;",
         "  shapes_p::s_t s;",
         '  initial $display("%0d", s.a);',
         "endmodule"],
        "  typedef struct { u_t u; int a = 3; } s_t;", "= 3"),
    "function_typedef": (
        "a structure typedef of an automatic function with a union member initializes a member",
        "the structure s_t of the function has the union member u and an initializer for a",
        ["module top;",
         "  function automatic int first();",
         "  " + UNION,
         "    typedef struct { u_t u; int a = 7; } s_t;",
         "    s_t v;",
         "    return v.a;",
         "  endfunction",
         '  initial $display("%0d", first());',
         "endmodule"],
        "    typedef struct { u_t u; int a = 7; } s_t;", "= 7"),
    "class_property": (
        "an anonymous structure of a class property with a union member initializes a member",
        "the structure of s has the union member u and an initializer for a",
        ["typedef union packed { bit [3:0] p; bit [3:0] q; } u_t;",
         "class holder;",
         "  struct { u_t u; int a = 1; } s;",
         "endclass",
         "module top;",
         "  holder h;",
         "  initial begin",
         "    h = new;",
         '    $display("%0d", h.s.a);',
         "  end",
         "endmodule"],
        "  struct { u_t u; int a = 1; } s;", "= 1"),
    "interface_variable": (
        "an anonymous structure of an interface variable with a union member initializes a member",
        "the structure of s has the union member u and an initializer for a",
        ["interface shapes_if;", UNION,
         "  struct { u_t u; int a = 4; } s;",
         "endinterface",
         "module top;",
         "  shapes_if i();",
         '  initial $display("%0d", i.s.a);',
         "endmodule"],
        "  struct { u_t u; int a = 4; } s;", "= 4"),
}

# tag: (description, design lines, expected stdout lines)
LEGAL = {
    "no_union": (
        "a structure without a union initializes one of its members",
        ["module top;",
         "  typedef struct { int a = 1; int b; } s_t;",
         "  s_t s;",
         '  initial $display("%0d %0d", s.a, s.b);',
         "endmodule"],
        ["1 0"]),
    "union_without_initializers": (
        "a structure with a union member has no initializers",
        ["module top;", UNION,
         "  typedef struct { u_t u; int a; } s_t;",
         "  s_t s;",
         "  initial begin",
         "    s.u.p = 4'h6;",
         '    $display("%h %0d", s.u.q, s.a);',
         "  end",
         "endmodule"],
        ["6 0"]),
    "packed_struct_member": (
        "a structure with a packed structure member initializes another member",
        ["module top;",
         "  typedef struct packed { bit [3:0] x; } p_t;",
         "  typedef struct { p_t p; int a = 9; } s_t;",
         "  s_t s;",
         '  initial $display("%0d %h", s.a, s.p);',
         "endmodule"],
        ["9 0"]),
    "class_property": (
        "an anonymous structure of a class property without a union initializes a member",
        ["class holder;",
         "  struct { int a = 2; int b; } s;",
         "endclass",
         "module top;",
         "  holder h;",
         "  initial begin",
         "    h = new;",
         '    $display("%0d %0d", h.s.a, h.s.b);',
         "  end",
         "endmodule"],
        ["2 0"]),
}


def header(name, description, kind, extra):
    lines = ["/*", f":name: {name}", f":description: {description} (7.2.2)",
             ":tags: values", f":type: {kind}", ":lrm: 1800-2023 7.2.2",
             ":oracle: spec", ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
             ":issue: 82", f":generator: {GENERATOR}@{VERSION}", ":top_module: top"]
    return lines + extra + ["*/", f"// Generated by tools/{GENERATOR}; change the generator,"
                            " not this file."]


def files():
    out = {}
    for tag, (description, reason, design, marked, initializer) in ERRORS.items():
        name = f"{PREFIX}_{tag}"
        # The error is at the = of the initializer.
        top = len(header(name, description, "elaboration", ["", ""]))
        line = top + design.index(marked) + 1
        column = marked.index(initializer) + 1
        extra = [f":should_fail_because: {reason}",
                 f":expected_error: {line}:{column}: error: {MESSAGE}"]
        out[name + ".sv"] = "\n".join(header(name, description, "elaboration", extra)
                                      + design) + "\n"
    for tag, (description, design, stdout) in LEGAL.items():
        name = f"{PREFIX}_legal_{tag}"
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
