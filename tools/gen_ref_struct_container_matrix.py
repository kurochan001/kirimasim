#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix tests of ref structure arguments that reach dynamic
containers (TEST_SUITE.md, "Mechanism matrix") in tests/suite/proc/.

  tools/gen_ref_struct_container_matrix.py           # writes the files
  tools/gen_ref_struct_container_matrix.py --check   # exit 1 if a file differs

The rule: SIR_SPEC.md 8 with 13.5.2 and 7.10.3 of the standard. A ref or
const ref argument of an unpacked structure type is one reference for each
innermost member, whatever holds the structure and whatever the type of the
member is. gen_ref_struct_matrix.py has the members and the places without
dynamic containers.

The axes: the type (TYPES: members of packed, string, queue, dynamic array,
associative array and fixed-size array types, a nested structure, and an
array of queues, which goes the same way), the place of the actual (PLACES),
the use (USES: a function that writes, a const ref function, a task that
writes after a wait, and a formal passed on) and the lifetime of the actual.
One file for each type. Two more cases follow the reference itself: one to an
element of a queue stays with that element when others are put in front of it
(7.10.3), and one to a missing associative entry creates the entry (7.8.7).

The expected outputs follow from the rule: every use leaves in the actual
what it writes, and the element beside it keeps its value. Verilator 5.054
was run on the two programs of issue 313 only.
"""

import argparse
import sys
from dataclasses import dataclass
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / "tests" / "suite" / "proc"
NAME = "ref_struct_container"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1


@dataclass
class Form:
    """A type, how its value is made, the write through the reference, and
    what is printed of {0} with its text before and after the write."""
    what: str
    declare: str
    make: str
    write: str
    show: tuple
    before: str
    after: str
    dynamic: bool = True  # Whether a dynamic container can hold it today.


TYPES = {
    "packed": Form("packed members", "typedef struct { int n; logic [69:0] w; } item_t;",
                   "v = '{3, 70'h2a_0000_0000_0000_0001};", "x.n += 4; x.w[69:66] = 4'bx1z0;",
                   ("%0d %b", "{0}.n, {0}.w[69:64]"), "3 101010", "7 x1z010"),
    "string": Form("a string member", "typedef struct { int n; string s; } item_t;",
                   "v = '{3, \"ab\"};", "x.s = {x.s, \"c\"}; x.n++;",
                   ("%0d %s", "{0}.n, {0}.s"), "3 ab", "4 abc"),
    "queue": Form("a queue member", "typedef struct { int n; int q [$]; } item_t;",
                  "v = '{3, '{5, 6}};", "x.q.push_back(7); x.q[0] = 4; x.n++;",
                  ("%0d %0d %0d %0d", "{0}.n, {0}.q.size(), {0}.q[0], {0}.q[$]"),
                  "3 2 5 6", "4 3 4 7"),
    "dynamic": Form("a dynamic array member", "typedef struct { int n; byte d []; } item_t;",
                    "v = '{3, '{5, 6}};", "x.d = new [4] (x.d); x.d[3] = 9;",
                    ("%0d %0d %0d %0d", "{0}.n, {0}.d.size(), {0}.d[1], {0}.d[$size({0}.d) - 1]"),
                    "3 2 6 6", "3 4 6 9"),
    "associative": Form("an associative array member",
                        "typedef struct { int n; int a [string]; } item_t;",
                        "v.n = 3; v.a[\"k\"] = 5;", "x.a[\"m\"] = 8; x.a[\"k\"]++;",
                        ("%0d %0d %0d %0d", "{0}.n, {0}.a.num(), {0}.a[\"k\"], {0}.a.exists(\"m\")"),
                        "3 1 5 0", "3 2 6 1"),
    "fixed": Form("a fixed-size array member",
                  "typedef struct { int n; logic [3:0] f [2:1]; } item_t;",
                  "v = '{3, '{4'h5, 4'h6}};", "x.f[1] = 4'bz01x; x.n = 8;",
                  ("%0d %b %b", "{0}.n, {0}.f[2], {0}.f[1]"), "3 0101 0110", "8 0101 z01x", False),
    "nested": Form("a structure member with a queue",
                   "typedef struct { int n; struct { string q [$]; int z; } i; } item_t;",
                   "v = '{3, '{'{\"a\"}, 4}};", "x.i.q.push_front(\"b\"); x.i.z = 5;",
                   ("%0d %0d %s %0d", "{0}.n, {0}.i.q.size(), {0}.i.q[0], {0}.i.z"),
                   "3 1 a 4", "3 2 b 5"),
    "queues": Form("an array of queues instead of a structure", "typedef int item_t [2][$];",
                   "v[0] = '{3}; v[1] = '{5, 6};", "x[1].push_back(7); x[0][0] = 4;",
                   ("%0d %0d %0d", "{0}[0][0], {0}[1].size(), {0}[1][$]"), "3 2 6", "4 3 7", False),
}

# The place: its declaration, how it is filled from v, the actual, the element
# beside it, and whether a dynamic container holds the structure.
PLACES = {
    "variable": ("item_t g_;", "g_ = v;", "g_", None, False),
    "member": ("struct { item_t t; int z; } g_;", "g_.t = v;", "g_.t", None, False),
    "element": ("item_t g_ [3:1];", "g_[3] = v; g_[2] = v; i = 2;", "g_[i]", "g_[3]", False),
    "queue": ("item_t g_ [$];", "g_.push_back(v); g_.push_back(v); i = 1;", "g_[i]", "g_[0]",
              True),
    "dynamic": ("item_t g_ [];", "g_ = new [2]; g_[0] = v; g_[1] = v; i = 0;", "g_[i]", "g_[1]",
                True),
    "associative": ("item_t g_ [string];", "g_[\"a\"] = v; g_[\"b\"] = v;", "g_[\"a\"]",
                    "g_[\"b\"]", True),
}
USES = {"function": "f_write", "const": "f_read", "task": "t_write", "passed": "p_write"}


def subroutines(form):
    fmt, values = form.show
    return ["  function automatic void f_write(ref item_t x);", f"    {form.write}",
            "  endfunction", "  function automatic string f_read(const ref item_t x);",
            f"    return $sformatf(\"{fmt}\", {values.format('x')});", "  endfunction",
            "  task automatic t_write(ref item_t x);", "    i = 99;", "    #1;",
            f"    {form.write}", "  endtask", "  function automatic void p_write(ref item_t x);",
            "    f_write(x);", "  endfunction"]


def cell(form, place, use, lifetime):
    """The declaration, statements and expected lines of one case."""
    declare, fill, actual, beside, _ = PLACES[place]
    variable = f"{place}_{use}_{lifetime}"
    fix = lambda text: text.replace("g_", variable)
    tag = f"{place} {use} {lifetime}"
    fmt, values = form.show
    show = lambda what, where: (f'$display("{tag} {what}: {fmt}", {values.format(fix(where))});')
    code, lines = [fix(fill)], []
    if use == "const":
        code.append(f'$display("{tag} read: %s", f_read({fix(actual)}));')
        return fix(declare), code, [f"{tag} read: {form.before}"]
    code.append(f"{USES[use]}({fix(actual)});")
    # The index was evaluated once, at the call.
    where = actual
    if "g_[i]" in actual:
        index = {"element": "2", "queue": "1", "dynamic": "0"}[place]
        where = f"g_[{index}]"
    code.append(show("after", where))
    lines.append(f"{tag} after: {form.after}")
    if beside:
        code.append(show("beside", beside))
        lines.append(f"{tag} beside: {form.before}")
    return fix(declare), code, lines


def followed(form):
    """The reference itself: in front of its element, and to no entry."""
    fmt, values = form.show
    tasks = ["  item_t kept [$], made [int];", "  task automatic t_shift(ref item_t x);",
             "    item_t w;", "    kept.push_front(w);", "    #1;", "    kept.push_front(w);",
             f"    {form.write}", "  endtask", "  function automatic void f_touch(ref item_t x);",
             "    item_t w;", "    w = x;", "  endfunction"]
    code = ["kept.push_back(v);", "t_shift(kept[0]);",
            f'$display("shifted %0d: {fmt}", kept.size(), {values.format("kept[2]")});',
            "f_touch(made[4]);", '$display("made %0d %0d", made.num(), made.exists(4));']
    return tasks, code, [f"shifted 3: {form.after}", "made 1 1"]


def files():
    out = {}
    for kind, form in TYPES.items():
        name = f"{NAME}_{kind}"
        globals_, locals_, code, expected = [], [], [], []
        for place, (*_, dynamic) in PLACES.items():
            if dynamic and not form.dynamic:
                continue
            for use in USES:
                for lifetime in ("static", "automatic"):
                    declare, statements, lines = cell(form, place, use, lifetime)
                    (globals_ if lifetime == "static" else locals_).append(declare)
                    code += statements
                    expected += lines
        extra = ([], [], [])
        if form.dynamic:
            extra = followed(form)
        text = ["/*", f":name: {name}",
                f":description: ref and const ref arguments of a type with {form.what} refer to "
                "the actual wherever it is, also in a dynamic container", ":tags: proc",
                ":type: simulation", ":lrm: 1800-2023 13.5.2 7.10.3 7.8.7 7.2", ":oracle: spec",
                ":spec_check: ai", f":fourstate: {'yes' if kind in ('packed', 'fixed') else 'no'}",
                ":nondeterministic: no", ":issue: 313",
                f":generator: gen_ref_struct_container_matrix.py@{VERSION}",
                f":expected_stdout: @{name}.expected", "*/",
                "// Generated by tools/gen_ref_struct_container_matrix.py; change the generator, "
                "not this file.", "`timescale 1ns/1ns", "module top;", f"  {form.declare}",
                "  int i;", *(f"  {d}" for d in globals_), *subroutines(form), *extra[0],
                "  task automatic run();", "    item_t v;", *(f"    {d}" for d in locals_),
                f"    {form.make}", *(f"    {c}" for c in code + extra[1]), "  endtask",
                "  initial run();", "endmodule", ""]
        out[f"{name}.sv"] = "\n".join(text)
        out[f"{name}.expected"] = "\n".join(expected + extra[2]) + "\n"
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    bad = 0
    for name, text in files().items():
        path = OUT / name
        if args.check:
            if not path.exists() or path.read_text(encoding="utf-8") != text:
                print(f"gen_ref_struct_container_matrix: tests/suite/proc/{name} is out of date; "
                      "run tools/gen_ref_struct_container_matrix.py", file=sys.stderr)
                bad += 1
        else:
            path.write_text(text, encoding="utf-8")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
