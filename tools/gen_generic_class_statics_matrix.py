#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of static properties of parameterized classes (P5.1:
docs/notes/p5-generic-class-statics-proposal.md; TEST_SUITE.md, "Mechanism
matrix").

  tools/gen_generic_class_statics_matrix.py           # writes the files
  tools/gen_generic_class_statics_matrix.py --check   # exit 1 if a file differs

The rules (1800-2023 8.25, 8.9, 6.21): each specialization of a
parameterized class has static properties of its own, shared by every
use of that specialization (a scoped name, a typedef of it, a method of
it, a handle of it) and by no other specialization; the default
specialization is the one with the default parameter values. Static
initializers run before any initial procedure.

The axes: where the generic class is declared (a package, the
compilation unit, a module) x how the property is reached (a scoped name
with parameters, a typedef, unqualified inside a static method of the
specialization, through a handle) x what tells the specializations apart
(a value parameter, a type parameter, the default against an explicit
other value). Each class has a property with no initializer, one whose
initializer depends on the parameter, and a singleton that a static
method makes on first use and that the initializer of another property
asks for. Each design writes through one specialization and reads
through the others. One more design names its specializations only
inside a method body. All are simulation tests in tests/suite/proc/.

kirimasim's order of the initializers of two specializations
(UNSPECIFIED_BEHAVIOR J5: at the class's declaration, in the order of the
specializations' names) has a design of its own, with the oracle
`spec choice`.
"""

import argparse
import itertools
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "proc"
PREFIX = "generic_static_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

PLACES = ("package", "unit", "module")
REACHES = ("scoped", "typedef", "method", "handle")
# Each kind: the parameter list, two specializations A and B, the value
# of the parameter-dependent initializer for each, as printed.
KINDS = {
    "value": ("int N = 1", "#(3)", "#(5)", "N * 10", "30", "50"),
    "type": ("type T = int", "#(byte)", "#(longint)", "$bits(T)", "8", "64"),
    "default": ("int N = 7", "#()", "#(2)", "N + 100", "107", "102"),
}


def generic(params, depend):
    return [f"class gen #({params});",
            "  static int plain;",
            f"  static int sized = {depend};",
            "  static gen #(PARAMS) only;",
            "  static int asked = get().tag;",
            "  int tag;",
            "  static function gen #(PARAMS) get();",
            "    if (only == null) begin only = new; only.tag = sized + 1; end",
            "    return only;",
            "  endfunction",
            "  static function int read_plain(); return plain; endfunction",
            "  static function void write_plain(int v); plain = v; endfunction",
            "endclass"]


def source(place, reach, kind):
    params, a, b, depend, va, vb = KINDS[kind]
    names = [p.split("=")[0].split()[-1] for p in params.split(",")]
    cls = [line.replace("PARAMS", ", ".join(names)) for line in generic(params, depend)]
    qual = {"package": "p::", "unit": "", "module": ""}[place]
    sa, sb = f"{qual}gen {a}", f"{qual}gen {b}"
    lines = []
    if place == "package":
        lines += ["package p;"] + [f"  {c}" for c in cls] + ["endpackage"]
    elif place == "unit":
        lines += cls
    lines += ["module top;"]
    if place == "module":
        lines += [f"  {c}" for c in cls]
    lines += [f"  typedef {sa} ta;", f"  typedef {sb} tb;", f"  {sa} ha;", f"  {sb} hb;"]
    def get(spec, alias, handle, prop):
        if reach == "scoped":
            return f"{spec}::{prop}"
        if reach == "typedef":
            return f"{alias}::{prop}"
        if reach == "handle":
            return f"{handle}.{prop}"
        return f"{alias}::read_plain()" if prop == "plain" else f"{alias}::{prop}"
    def put(spec, alias, handle, value):
        if reach == "scoped":
            return f"{spec}::plain = {value};"
        if reach == "typedef":
            return f"{alias}::plain = {value};"
        if reach == "handle":
            return f"{handle}.plain = {value};"
        return f"{alias}::write_plain({value});"
    lines += ["  initial begin", "    ha = new; hb = new;",
              f"    $display(\"sized %0d %0d\", {get(sa, 'ta', 'ha', 'sized')}, "
              f"{get(sb, 'tb', 'hb', 'sized')});",
              f"    $display(\"asked %0d %0d\", {get(sa, 'ta', 'ha', 'asked')}, "
              f"{get(sb, 'tb', 'hb', 'asked')});",
              f"    {put(sa, 'ta', 'ha', 4)}",
              f"    $display(\"plain %0d %0d\", {get(sa, 'ta', 'ha', 'plain')}, "
              f"{get(sb, 'tb', 'hb', 'plain')});",
              f"    {put(sb, 'tb', 'hb', 9)}",
              f"    $display(\"plain %0d %0d\", {get(sa, 'ta', 'ha', 'plain')}, "
              f"{get(sb, 'tb', 'hb', 'plain')});",
              f"    $display(\"same %0d %0d\", ta::get() == ta::get(), ta::get() == {sa}::only);",
              "  end", "endmodule"]
    expected = [f"sized {va} {vb}", f"asked {int(va) + 1} {int(vb) + 1}", "plain 4 0", "plain 4 9",
                "same 1 1"]
    return lines, expected


def late_source():
    # The specializations are named only inside a method of another class.
    lines = ["class gen #(int N = 1); static int sized = N * 2; static int plain; endclass",
             "class user;",
             "  static function int sum(); gen#(11)::plain = 1; "
             "return gen#(11)::sized + gen#(12)::sized + gen#(11)::plain + gen#(12)::plain; endfunction",
             "endclass",
             "module top;", "  initial $display(\"sum %0d\", user::sum());", "endmodule"]
    return lines, ["sum 47"]


def order_source():
    # Each initializer appends to a log in the package; J5 orders them by
    # the specializations' names, the standard does not.
    lines = ["package p;", "  string log;",
             "  function automatic int note(string s); log = {log, s}; return 0; endfunction",
             "  class gen #(int N = 1); static int x = note($sformatf(\"[%0d]\", N)); endclass",
             "endpackage",
             "module top;", "  typedef p::gen#(2) two;", "  typedef p::gen#(1) one;",
             "  initial $display(\"%s %0d %0d\", p::log, one::x, two::x);", "endmodule"]
    return lines, "[1][2] 0 0", "[2][1] 0 0"


def header(name, description, choice=False):
    return ["/*", f":name: {name}", f":description: {description}", ":tags: proc class",
            ":type: simulation", ":lrm: 1800-2023 8.25 8.9 6.21",
            ":oracle: spec choice" if choice else ":oracle: spec", ":spec_check: ai",
            ":fourstate: no", f":nondeterministic: {'yes' if choice else 'no'}",
            f":generator: gen_generic_class_statics_matrix.py@{VERSION}", ":top_module: top",
            f":expected_stdout: @{name}.expected", "*/",
            "// Generated by tools/gen_generic_class_statics_matrix.py; change the generator, "
            "not this file."]


def files():
    out = {}
    for place, reach, kind in itertools.product(PLACES, REACHES, KINDS):
        name = f"{PREFIX}{kind}_{reach}_{place}"
        where = {"package": "a package", "unit": "the compilation unit",
                 "module": "a module"}[place]
        how = {"scoped": "a scoped name", "typedef": "a typedef", "method": "static methods",
               "handle": "a handle"}[reach]
        lines, expected = source(place, reach, kind)
        text = header(name, f"static properties of two specializations by a {kind} parameter "
                            f"of a class declared in {where}, reached through {how}") + lines
        out[f"{name}.sv"] = "\n".join(text) + "\n"
        out[f"{name}.expected"] = "\n".join(expected) + "\n"
    name = f"{PREFIX}late"
    lines, expected = late_source()
    out[f"{name}.sv"] = "\n".join(header(name, "specializations named only inside a method "
                                               "body") + lines) + "\n"
    out[f"{name}.expected"] = "\n".join(expected) + "\n"
    name = f"{PREFIX}order"
    lines, mine, other = order_source()
    out[f"{name}.sv"] = "\n".join(header(name, "the order of the static initializers of two "
                                               "specializations", choice=True) + lines) + "\n"
    out[f"{name}.expected"] = f"{mine}\n---\n{other}\n"
    out[f"{name}.choice"] = f"{mine}\n"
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
