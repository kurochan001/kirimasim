#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of rand_mode and constraint_mode (P5.3:
docs/notes/p5-randomization-proposal.md; TEST_SUITE.md, "Mechanism matrix").

  tools/gen_random_mode_matrix.py           # writes the files
  tools/gen_random_mode_matrix.py --check   # exit 1 if a file differs

The rules (1800-2023 18.8, 18.9; SIR_SPEC.md 5.11): the mode of a random
variable and of a constraint block is state of each object, active (1)
when the object is made. v.rand_mode(b) and c.constraint_mode(b) set it
from the least significant bit of b, as the object method's bit argument
takes it; v.rand_mode() and c.constraint_mode() give 1 or 0. Setting one
mode leaves every other variable's and block's, and other objects'. A
shallow copy copies the modes. A block hidden by one of the same name in
a derived class shares its mode, through a handle of either class.
obj.rand_mode(b) and obj.constraint_mode(b) set every variable's or
block's mode of the object's own class chain, whatever the handle's
class, and not those of the objects its rand handles hold.

The axes: the subject (a rand vector, enumeration, packed structure or
class handle; a constraint block; a variable a base class declares; a
block a derived class hides) x where the calls are (a method through
this, implicitly or written; an initial procedure through a handle; an
automatic task and function; a fork branch; a package function). Each
test prints the mode after new and after setting 0, 1, 2 and 3, then the
modes of the subject's neighbours, which stay 1. Two more tests per
subject check another object and a shallow copy. The whole-object forms
are a second matrix: the method (rand_mode, constraint_mode) x where the
call is (through the object's handle, a base class's handle, in a method
through this implicitly or written). All are simulation tests in
tests/suite/proc/.
"""

import argparse
import itertools
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "proc"
PREFIX = "random_mode_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 2

SUBJECTS = ("vector", "enum", "struct", "handle", "block", "inherited", "hidden")
PLACES = ("method", "this", "initial", "task", "fork", "package")
SETTINGS = (0, 1, 2, 3)


def classes(subject):
    """The package's classes; the class `item` is the one the tests make."""
    lines = ["  typedef enum bit [1:0] {A, B, C} e_t;",
             "  typedef struct packed { bit [3:0] hi; bit [3:0] lo; } s_t;",
             "  class leaf; int v; endclass"]
    if subject in ("vector", "enum", "struct", "handle"):
        decl = {"vector": "rand bit [7:0] x;", "enum": "rand e_t x;", "struct": "rand s_t x;",
                "handle": "rand leaf x;"}[subject]
        lines += ["  class item;", "    rand bit n0;", f"    {decl}", "    rand bit n1;",
                  "    constraint k { n0 == n1; }"]
    elif subject == "block":
        lines += ["  class item;", "    rand bit [7:0] v;", "    constraint n0 { v > 0; }",
                  "    constraint x { v < 8'd5; }", "    constraint n1 { v != 3; }"]
    elif subject == "inherited":
        lines += ["  class base;", "    rand bit n0;", "    rand bit [7:0] x;", "    rand bit n1;",
                  "  endclass", "  class item extends base;", "    rand bit [3:0] y;"]
    else:  # hidden: item's block x hides base's.
        lines += ["  class base;", "    rand bit [7:0] v;", "    constraint n0 { v > 0; }",
                  "    constraint x { v < 8'd5; }", "    constraint n1 { v != 3; }",
                  "  endclass", "  class item extends base;", "    constraint x { v < 8'd9; }"]
    return lines


def method_name(subject):
    return "constraint_mode" if subject in ("block", "hidden") else "rand_mode"


def neighbours(subject):
    return ("n0", "n1", "y") if subject == "inherited" else ("n0", "n1")


def source(subject, place):
    m = method_name(subject)
    # The handle the calls go through outside the class: for a hidden
    # block, the settings go through the base class's handle and the
    # queries through item's, so both name the same mode.
    setter = "b" if subject == "hidden" else "o"
    body = classes(subject)
    if place in ("method", "this"):
        prefix = "this." if place == "this" else ""
        body += [f"    function void set(int v); {prefix}x.{m}(v); endfunction",
                 f"    function int get(); return {prefix}x.{m}(); endfunction"]
    body += ["  endclass"]
    if place == "package":
        body += [f"  function automatic void set(item h, int v); h.x.{m}(v); endfunction",
                 f"  function automatic int get(item h); return h.x.{m}(); endfunction"]
    text = ["package pk;", *body, "endpackage", "module top;", "  import pk::*;"]
    if place == "task":
        text += [f"  task automatic set(item h, int v); h.x.{m}(v); endtask",
                 f"  function automatic int get(item h); return h.x.{m}(); endfunction"]
    text += ["  item o = new;"] + (["  base b;"] if subject == "hidden" else [])
    sets, gets = {
        "method": (lambda v: f"o.set({v});", "o.get()"),
        "this": (lambda v: f"o.set({v});", "o.get()"),
        "initial": (lambda v: f"{setter}.x.{m}({v});", f"o.x.{m}()"),
        "task": (lambda v: f"set(o, {v});", "get(o)"),
        "fork": (lambda v: f"fork {setter}.x.{m}({v}); join", f"o.x.{m}()"),
        "package": (lambda v: f"set(o, {v});", "get(o)"),
    }[place]
    lines = ["  initial begin", "    int r[5];"]
    if subject == "hidden":
        lines.append("    b = o;")
    lines.append(f"    r[0] = {gets};")
    for i, v in enumerate(SETTINGS, 1):
        lines.append(f"    {sets(v)} r[{i}] = {gets};")
    lines.append('    $display("%0d %0d %0d %0d %0d", r[0], r[1], r[2], r[3], r[4]);')
    names = neighbours(subject)
    lines.append('    $display("' + " ".join(["%0d"] * len(names)) + '", ' +
                 ", ".join(f"o.{n}.{neighbour_method(subject, n)}()" for n in names) + ");")
    lines += ["  end", "endmodule"]
    expected = [" ".join(str(x) for x in [1] + [v & 1 for v in SETTINGS]),
                " ".join("1" for _ in names)]
    return text + lines, expected


def neighbour_method(subject, name):
    return "constraint_mode" if subject in ("block", "hidden") and name != "y" else "rand_mode"


def object_source(subject, kind):
    m = method_name(subject)
    text = ["package pk;", *classes(subject), "  endclass", "endpackage", "module top;",
            "  import pk::*;", "  item a = new, c = new;", "  initial begin"]
    if kind == "other":
        text += [f"    a.x.{m}(0);", f'    $display("%0d %0d", a.x.{m}(), c.x.{m}());']
        expected = ["0 1"]
    else:
        text += [f"    a.x.{m}(0);", "    c = new a;", f"    c.x.{m}(1);",
                 f'    $display("%0d %0d", a.x.{m}(), c.x.{m}());', f"    c = new a;",
                 f'    $display("%0d", c.x.{m}());']
        expected = ["0 1", "0"]
    text += ["  end", "endmodule"]
    return text, expected


OBJECT_PLACES = ("handle", "base", "implicit", "this")
OBJECT_CLASSES = [
    "class leaf;", "  rand bit q;", "  constraint lq { q == 1; }", "endclass",
    "class base;", "  rand bit [7:0] a;", "  rand bit [3:0] b;", "  constraint cb { a < 10; }",
    "  constraint shared { a > 1; }",
    "  function void set_modes(bit variables, int v);",
    "    if (variables) MODE_IMPLICIT(rand_mode, v); else MODE_IMPLICIT(constraint_mode, v);",
    "  endfunction", "endclass",
    "class derived extends base;", "  rand bit [3:0] d;", "  rand leaf h;",
    "  constraint cd { d < 3; }", "  constraint shared { a > 2; }", "endclass"]


def object_mode_source(method, place):
    variables = method == "rand_mode"
    prefix = "this." if place == "this" else ""
    classes = [line.replace("MODE_IMPLICIT(rand_mode, v)", f"{prefix}rand_mode(v)")
                   .replace("MODE_IMPLICIT(constraint_mode, v)", f"{prefix}constraint_mode(v)")
               for line in OBJECT_CLASSES]
    def set_(v):
        if place in ("implicit", "this"):
            return f"o.set_modes({int(variables)}, {v});"
        return f"{'b' if place == 'base' else 'o'}.{method}({v});"
    show = ('    $display("%0d %0d %0d %0d %0d %0d %0d %0d %0d", o.a.rand_mode(), '
            "o.b.rand_mode(), o.d.rand_mode(), o.h.rand_mode(), o.cb.constraint_mode(), "
            "o.cd.constraint_mode(), b.shared.constraint_mode(), o.h.q.rand_mode(), "
            "o.h.lq.constraint_mode());")
    text = classes + ["module top;", "  derived o = new;", "  base b;", "  initial begin",
                      "    b = o;", "    o.h = new;"]
    expected = []
    for v in (0, 1, 2, 3):
        text += [f"    {set_(v)}", show]
        bit = v & 1
        own = [bit] * 4 + [1] * 3 if variables else [1] * 4 + [bit] * 3
        expected.append(" ".join(str(x) for x in own + [1, 1]))
    text += ["  end", "endmodule"]
    return text, expected


def header(name, description, extra):
    return ["/*", f":name: {name}", f":description: {description}", ":tags: proc class random",
            ":type: simulation", ":lrm: 1800-2023 18.8 18.9 18.5.2", ":oracle: spec",
            ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
            f":generator: gen_random_mode_matrix.py@{VERSION}", ":top_module: top",
            *extra, "*/",
            "// Generated by tools/gen_random_mode_matrix.py; change the generator, not this file."]


SUBJECT_WORDS = {"vector": "a rand vector", "enum": "a rand enumeration",
                 "struct": "a rand packed structure", "handle": "a rand class handle",
                 "block": "a constraint block", "inherited": "a variable a base class declares",
                 "hidden": "a block a derived class hides"}
PLACE_WORDS = {"method": "in a method, implicitly through this",
               "this": "in a method, through this written", "initial": "through a handle",
               "task": "in an automatic task", "fork": "in a fork branch",
               "package": "in a package function"}


def files():
    out = {}
    for subject, place in itertools.product(SUBJECTS, PLACES):
        name = f"{PREFIX}{subject}_{place}"
        lines, expected = source(subject, place)
        text = header(name, f"the mode of {SUBJECT_WORDS[subject]}, {PLACE_WORDS[place]}",
                      [f":expected_stdout: @{name}.expected"]) + lines
        out[f"{name}.sv"] = "\n".join(text) + "\n"
        out[f"{name}.expected"] = "\n".join(expected) + "\n"
    for method, place in itertools.product(("rand_mode", "constraint_mode"), OBJECT_PLACES):
        name = f"{PREFIX}object_{method.split('_')[0]}_{place}"
        lines, expected = object_mode_source(method, place)
        where = {"handle": "through its handle", "base": "through a base class's handle",
                 "implicit": "in a method, through this implicitly",
                 "this": "in a method, through this written"}[place]
        text = header(name, f"obj.{method}(b) sets the object's own class chain, {where}",
                      [f":expected_stdout: @{name}.expected"]) + lines
        out[f"{name}.sv"] = "\n".join(text) + "\n"
        out[f"{name}.expected"] = "\n".join(expected) + "\n"
    for subject, kind in itertools.product(SUBJECTS, ("other", "copy")):
        name = f"{PREFIX}{subject}_{kind}"
        lines, expected = object_source(subject, kind)
        what = ("is the object's own" if kind == "other"
                else "is copied by a shallow copy")
        text = header(name, f"the mode of {SUBJECT_WORDS[subject]} {what}",
                      [f":expected_stdout: @{name}.expected"]) + lines
        out[f"{name}.sv"] = "\n".join(text) + "\n"
        out[f"{name}.expected"] = "\n".join(expected) + "\n"
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    wanted = files()
    present = {p.name for p in OUT.glob(PREFIX + "*")} if OUT.exists() else set()
    stale = []
    for name, text in wanted.items():
        path = OUT / name
        if not path.exists() or path.read_text() != text:
            stale.append(path)
            if not args.check:
                path.write_text(text)
    for name in sorted(present - set(wanted)):
        stale.append(OUT / name)
        if not args.check:
            (OUT / name).unlink()
    if args.check and stale:
        for path in stale:
            print(f"out of date: {path.relative_to(ROOT)}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
