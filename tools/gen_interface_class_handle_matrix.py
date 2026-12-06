#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Class-handle members of a virtual interface (IEEE 1800-2023 25.9, 8.4;
the P5.4 clocking and virtual interface proposal, item 3; TEST_SUITE.md).

  tools/gen_interface_class_handle_matrix.py           # writes the files
  tools/gen_interface_class_handle_matrix.py --check   # exit 1 if a file differs

The rule: a member of the instance a handle holds is reached through the
handle when the statement runs, for every variable whose type a static
hierarchical reference supports (the proposal's item 3), and a class
handle is such a type. A write stores the handle in that instance's
variable; a read, a method call and a write of a property go to the
object the variable holds; a nonblocking assignment updates it in the
NBA region; null clears it.

The matrix: where the virtual interface handle lives (a module
variable, a class property, a task's argument) x whether it selects a
modport x one instance or two (the handle moved from the first to the
second). Each test runs the six accesses in turn, and the generator
computes the expected lines from the rule; no other simulator's output
is used. All are simulation tests in tests/suite/hier/.
"""
import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "hier"
PREFIX = "interface_class_handle_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1
PLACES = ("module", "class", "argument")
MODPORTS = ("none", "tb")
INSTANCES = ("one", "two")

HEAD = """class proxy;
  int id;
  function new(int i);
    id = i;
  endfunction
  function int twice();
    return 2 * id;
  endfunction
endclass
interface bus(input logic clk);
  proxy px;
  modport tb(input clk, output px);
endinterface"""


def accesses(inst, first, second):
    """The six accesses on the instance `inst` with the objects numbered
    first and second; (lines, expected)."""
    lines = [
        f"    v.px = p{first};",
        f'    $display("write %0d", {inst}.px.id);',
        f'    $display("read %0d", v.px == p{first});',
        '    $display("call %0d", v.px.twice());',
        "    v.px.id = v.px.id + 10;",
        f'    $display("property %0d", p{first}.id);',
        f"    v.px <= p{second};",
        '    $display("before %0d", v.px.id);',
        "    #1;",
        '    $display("after %0d", v.px.id);',
        "    v.px = null;",
        f'    $display("null %0d", {inst}.px == null);',
    ]
    expected = [f"write {first}", "read 1", f"call {2 * first}", f"property {first + 10}",
                f"before {first + 10}", f"after {second}", "null 1"]
    return lines, expected


def design(place, modport, instances):
    kind = "virtual bus" + (".tb" if modport == "tb" else "")
    steps, expected = accesses("a", 1, 2)
    if instances == "two":
        more, more_expected = accesses("b", 3, 4)
        steps += ["    v = b;", *more,
                  '    $display("a %0d b %0d", a.px == null, b.px == null);']
        expected += more_expected + ["a 1 b 1"]
    body = []
    if place == "class":
        body += ["class holder;", f"  {kind} v;", "  task run(proxy p1, proxy p2, proxy p3, proxy p4);",
                 *steps, "  endtask", "endclass"]
    top = ["module top;", "  logic clk;", "  bus a(clk);", "  bus b(clk);"]
    # The class is declared in the module, so its task names the instances
    # a and b as the module's other places do.
    top += ["  " + line for line in body]
    if place == "argument":
        top += [f"  task automatic run({kind} v, proxy p1, proxy p2, proxy p3, proxy p4);",
                *steps, "  endtask"]
    elif place == "module":
        top += [f"  {kind} v;", "  task automatic run(proxy p1, proxy p2, proxy p3, proxy p4);",
                *steps, "  endtask"]
    top += ["  initial begin", "    static proxy p1 = new(1), p2 = new(2), p3 = new(3), p4 = new(4);"]
    if place == "class":
        top += ["    static holder h = new;", "    h.v = a;", "    h.run(p1, p2, p3, p4);"]
    elif place == "argument":
        top += ["    run(a, p1, p2, p3, p4);"]
    else:
        top += ["    v = a;", "    run(p1, p2, p3, p4);"]
    top += ["  end", "endmodule"]
    return [HEAD, *top], expected


def header(name, place, modport, instances):
    where = {"module": "a module variable", "class": "a class property",
             "argument": "a task's argument"}[place]
    description = (f"25.9: a class-handle member through a virtual interface held in {where}, "
                   f"{'with modport tb' if modport == 'tb' else 'without a modport'}, "
                   f"{'two instances' if instances == 'two' else 'one instance'}")
    return ["/*", f":name: {name}", f":description: {description}", ":tags: hier interface class",
            ":type: simulation", ":lrm: 1800-2023 25.9 8.4 10.4.2", ":oracle: spec",
            ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
            f":generator: gen_interface_class_handle_matrix.py@{VERSION}", ":top_module: top",
            f":expected_stdout: @{name}.expected", "*/",
            "// Generated by tools/gen_interface_class_handle_matrix.py; change the generator, "
            "not this file."]


def files():
    out = {}
    for place in PLACES:
        for modport in MODPORTS:
            for instances in INSTANCES:
                name = f"{PREFIX}{place}_{modport}_{instances}"
                lines, expected = design(place, modport, instances)
                out[f"{name}.sv"] = "\n".join(header(name, place, modport, instances) + lines) + "\n"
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
