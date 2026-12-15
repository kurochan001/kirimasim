#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generate traversals whose index variable has another integral type (7.9.8, #245).

7.9.8 asks only that the argument of first(), last(), next() and prev() be
assignment compatible with the index type of the array. When it is integral
and smaller than the index type, the method returns -1 and the index it
finds is truncated to fit the argument; otherwise the method returns 1 as in
7.9.4 to 7.9.7. slang ee345d42 bound the argument as a ref of the index type
and rejected any type that is not equivalent; the slang fork patch for #245
accepts an integral argument of another size or signedness.

Axes: the type of the argument (8-bit two- and four-state vectors, byte,
shortint, a 4-bit vector, int unsigned, longint, and int as the control);
the place of the argument and its container: a module variable in an
initial procedure, a local of an automatic task, a class property in a
method, a member of an unpacked structure in a function, an element of an
unpacked array in a package function. Each design runs first(), last(), and
next() and prev() from 0, on an int-indexed array whose keys fit none of
the smaller types, so every smaller argument truncates. The illegal
neighbours stay errors: an enum or string argument (not assignment
compatible, 6.19.3 and 6.16), a const variable, an expression and a
part-select (not passable by reference, 13.5.2), and an array with a
wildcard index type (7.8.1, 7.9.4).
The expected values are computed below from 7.9.4 to 7.9.8, independently
of SIR.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "containers"
PREFIX = "assoc_traversal_argument_width_"
VERSION = 1

INDEX_WIDTH = 32  # the arrays are int-indexed
KEYS = (100001, -70005, 70003)  # written in this order
# tag: declared type, width, signed
TYPES = {
    "bit8": ("bit [7:0]", 8, False),
    "logic8": ("logic [7:0]", 8, False),
    "byte": ("byte", 8, True),
    "shortint": ("shortint", 16, True),
    "bit4": ("bit [3:0]", 4, False),
    "int_unsigned": ("int unsigned", 32, False),
    "longint": ("longint", 64, True),
    "int": ("int", 32, True),
}
PLACES = ("module_variable", "task_local", "class_property", "struct_member",
          "array_element")


def fit(value, width, signed):
    """The key as the argument holds it: truncated or extended to its type."""
    value &= (1 << width) - 1 if width < 64 else (1 << 64) - 1
    if signed and value >> (width - 1):
        value -= 1 << width
    return value


def expected(tag):
    _, width, signed = TYPES[tag]
    status = -1 if width < INDEX_WIDTH else 1
    after = min(k for k in KEYS if k > 0)
    before = max(k for k in KEYS if k < 0)
    found = [("first", min(KEYS)), ("last", max(KEYS)), ("next", after), ("prev", before)]
    return [f"{method}: {status} {fit(key, width, signed)}" for method, key in found]


def body(ref, pad):
    lines = [f"{pad}aa[{k}] = {i + 1};" for i, k in enumerate(KEYS)]
    lines += [f"{pad}r = aa.first({ref});", f'{pad}$display("first: %0d %0d", r, {ref});',
              f"{pad}r = aa.last({ref});", f'{pad}$display("last: %0d %0d", r, {ref});',
              f"{pad}{ref} = 0;", f"{pad}r = aa.next({ref});",
              f'{pad}$display("next: %0d %0d", r, {ref});',
              f"{pad}{ref} = 0;", f"{pad}r = aa.prev({ref});",
              f'{pad}$display("prev: %0d %0d", r, {ref});']
    return lines


def test(place, tag):
    decl, width, signed = TYPES[tag]
    name = f"{PREFIX}{place}_{tag}"
    where = {"module_variable": "a module variable in an initial procedure",
             "task_local": "a local of an automatic task",
             "class_property": "a class property in a method",
             "struct_member": "a member of an unpacked structure in a function",
             "array_element": "an element of an unpacked array in a package function"}[place]
    lines = header(name, f"first, last, next and prev of an int-indexed associative array write"
                   f" their index to {decl}, {where}", stdout=True)
    if place == "module_variable":
        lines += ["module top;", "  int aa[int];", f"  {decl} k;", "  int r;", "  initial begin"]
        lines += body("k", "    ") + ["  end", "endmodule"]
    elif place == "task_local":
        lines += ["module top;", "  task automatic run();", "    int aa[int];", f"    {decl} k;",
                  "    int r;"] + body("k", "    ") + ["  endtask", "  initial run();",
                                                        "endmodule"]
    elif place == "class_property":
        lines += ["class walker_c;", "  int aa[int];", f"  {decl} k;", "  function void run();",
                  "    int r;"] + body("k", "    ")
        lines += ["  endfunction", "endclass", "module top;", "  initial begin",
                  "    automatic walker_c w = new;", "    w.run();", "  end", "endmodule"]
    elif place == "struct_member":
        lines += ["module top;", "  function automatic void run();", "    int aa[int];",
                  f"    struct {{ int tag; {decl} k; }} st;", "    int r;"]
        lines += body("st.k", "    ") + ["  endfunction", "  initial run();", "endmodule"]
    else:
        lines += ["package pkg;", "  function automatic void run();", "    int aa[int];",
                  f"    {decl} ks[2];", "    int r;"] + body("ks[1]", "    ")
        lines += ["  endfunction", "endpackage", "module top;", "  initial pkg::run();",
                  "endmodule"]
    return {name + ".sv": "\n".join(lines) + "\n",
            name + ".expected": "\n".join(expected(tag)) + "\n", name + ".stderr": ""}


# tag, why, declarations, the call, the text the error points at, the message
ILLEGAL = [
    ("wildcard_index", "first() cannot be called on an array with a wildcard index type",
     ["int wa[*];", "int k;"], "r = wa.first(k);", "wa.first",
     "'first' cannot be called with an associative array with wildcard index type"),
    ("enum_variable", "an int cannot be assigned to the enum index variable without a cast",
     ["typedef enum {A, B} e_t;", "e_t e;"], "r = aa.first(e);", "e)",
     "argument of type 'e_t' connects to 'ref' port of inequivalent type 'int'"),
    ("string_variable", "an int cannot be assigned to the string index variable without a cast",
     ["string s;"], "r = aa.first(s);", "s)",
     "argument of type 'string' connects to 'ref' port of inequivalent type 'int'"),
    ("const_variable", "the index variable is const and cannot be written",
     ["const int c = 1;"], "r = aa.first(c);", "c)",
     "cannot bind const variable to 'ref' argument"),
    ("expression", "an expression cannot be passed by reference",
     ["bit [7:0] k;"], "r = aa.first(k + 1);", "k + 1",
     "invalid expression for pass by reference; only variables, class properties, and members"
     " of unpacked structs and arrays are allowed"),
    ("part_select", "a part-select of a vector cannot be passed by reference",
     ["bit [15:0] w;"], "r = aa.first(w[7:0]);", "w[7:0]",
     "invalid expression for pass by reference; only variables, class properties, and members"
     " of unpacked structs and arrays are allowed"),
]


def illegal_test(tag, why, declarations, call, marker, message):
    name = f"{PREFIX}illegal_{tag}"
    head = header(name, f"illegal: {why}", stdout=False, why=why)
    src = ["module top;", "  int aa[int];", "  int r;"] + [f"  {d}" for d in declarations]
    src += ["  initial begin", f"    {call}", "  end", "endmodule"]
    line = len(head) + 1 + src.index(f"    {call}")
    column = len("    ") + call.index(marker) + 1
    head[head.index(None)] = f":expected_error: {line}:{column}: error: {message}"
    return {name + ".sv": "\n".join(head + src) + "\n"}


def header(name, description, stdout, why=None):
    clauses = "7.9.4 7.9.5 7.9.6 7.9.7 7.9.8" + ("" if stdout else " 6.19.3 6.16 13.5.2 7.8.1")
    lines = ["/*", f":name: {name}", f":description: {description} (#245)",
             ":tags: containers associative", f":type: {'simulation' if stdout else 'elaboration'}",
             f":lrm: 1800-2023 {clauses}", ":oracle: spec", ":spec_check: ai", ":fourstate: no",
             ":nondeterministic: no", ":issue: 245",
             f":generator: gen_assoc_traversal_argument_width_matrix.py@{VERSION}",
             ":top_module: top"]
    if stdout:
        lines += [f":expected_stdout: @{name}.expected", f":expected_stderr: @{name}.stderr"]
    else:
        lines += [f":should_fail_because: {why}", None]
    return lines + ["*/", "// Generated by tools/gen_assoc_traversal_argument_width_matrix.py;"
                    " edit the generator."]


def files():
    out = {}
    for place in PLACES:
        for tag in TYPES:
            out.update(test(place, tag))
    for case in ILLEGAL:
        out.update(illegal_test(*case))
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
                print(f"{name}: run tools/gen_assoc_traversal_argument_width_matrix.py",
                      file=sys.stderr)
                bad = True
        else:
            path.write_text(text, encoding="utf-8")
    return int(bad)


if __name__ == "__main__":
    sys.exit(main())
