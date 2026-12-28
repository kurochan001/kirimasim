#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of ref arguments of calls in sequence match items
(TEST_SUITE.md, "Mechanism matrix").

  tools/gen_match_item_ref_matrix.py           # writes the files
  tools/gen_match_item_ref_matrix.py --check   # exit 1 if a file differs

The rules (1800-2023 13.5.2, 16.5.1, 16.11; ASSERTION_COVERAGE_SPEC.md, "Calls
in match items"): a subroutine that a match item calls runs in the Reactive
region. An argument passed by value is the sample of that tick; one passed by
reference is the variable, which has the value of now and which a ref formal
may change.

The axes: the variable x the subroutine and where the property is. The
variable changes at each tick, so the sample is its value before that. All are simulation tests in tests/suite/proc/.
"""

import argparse
import itertools
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "proc"
PREFIX = "match_item_ref_"
# The version of the rules above (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

# name: (the description, the declarations, statements before the clock runs,
# the variable, the type of the formal).
VARIABLES = {
    "scalar": ("a variable", ["int v = 0;"], "", "v", "int"),
    "element": ("an element of an array", ["int v[1:3] = '{0, 0, 0};"], "", "v[2]", "int"),
    "indexed": ("an element at a variable index", ["int v[1:3] = '{0, 0, 0};", "int at = 3;"], "",
                "v[at]", "int"),
    "member": ("a member of a structure", ["struct {int n; int m;} v = '{0, 0};"], "", "v.m",
               "int"),
    "queue": ("an entry of a queue", ["int v[$] = '{9, 0};"], "", "v[1]", "int"),
    "associative": ("an entry of an associative array", ["int v[string];"], 'v["k"] = 0;',
                    'v["k"]', "int"),
    "static_property": ("a static property of a class",
                        ["class holder; static int n = 0; endclass"], "", "holder::n", "int"),
}
# name: (the description, whether the formal is const, the declarations of the
# subroutine, the call). HEAD is the list of formals and BODY its statement.
# An element of a container takes no nonblocking assignment (6.21).
BLOCKING = ("queue", "associative")
CALLEES = {
    "function": ("an automatic function", False,
                 ["function automatic void act(HEAD); BODY endfunction"], "act"),
    "const_function": ("an automatic function with a const ref formal", True,
                       ["function automatic void act(HEAD); BODY endfunction"], "act"),
    "task": ("a task", False, ["task automatic act(HEAD); BODY endtask"], "act"),
    "method": ("a method of an object", False,
               ["class actor; function void act(HEAD); BODY endfunction endclass",
                "actor doer = new;"], "doer.act"),
    "static_method": ("a static method", True,
                      ["class actor; static function void act(HEAD); BODY endfunction endclass"],
                      "actor::act"),
}
# name: (the description, the opening and the closing of the scope).
PLACES = {
    "module": ("a module", ["module top;"], ["endmodule"]),
    "generate": ("a generate block", ["module top;", "if (1) begin : g"], ["end", "endmodule"]),
    "interface": ("an interface", ["interface bus;"],
                  ["endinterface", "module top;", "bus b();", "endmodule"]),
    "sequence": ("a named sequence", ["module top;"], ["endmodule"]),
}
TICKS = 4


def design(variable, callee, place):
    _, declared, first, name, formal = VARIABLES[variable]
    _, const, subroutine, call = CALLEES[callee]
    head = f"int tick, int given, {'const ' if const else ''}ref {formal} now"
    body = '$display("%0d: %0d %0d", tick, given, now);' + ("" if const else " now += 100;")
    # A static property is no operand of its own yet: the tick stands for it.
    sampled = variable != "static_property"
    items = f"{call}(count, {name if sampled else 'count'}, {name})"
    write = "=" if variable in BLOCKING else "<="
    text = [line.replace("HEAD", head).replace("BODY", body) for line in subroutine]
    spec = f"@(posedge clk) (a, {items})"
    if place == "sequence":
        text += [f"sequence s; {spec}; endsequence"]
        spec = "s"
    opening, closing = PLACES[place][1:]
    lines = [*opening, *(f"  {s}" for s in [
        "bit clk = 0, a = 1;", "int count = 0;", *declared, *text,
        "always @(posedge clk) begin", f"  count <= count + 1; {name} {write} {name} + 1;", "end",
        f"cover property ({spec});", "initial begin", *([f"  {first}"] if first else []),
        f"  repeat ({2 * TICKS}) #5 clk = !clk;", f'  $display("%0d", {name});', "end"]), *closing]
    stdout, value = [], 0
    for tick in range(TICKS):
        stdout.append(f"{tick}: {value if sampled else tick} {value + 1}")
        value += 1 if const else 101
    return lines, stdout + [str(value)]


def files():
    out = {}
    cells = [(v, c, "module") for v, c in itertools.product(VARIABLES, CALLEES)]
    cells += [("indexed", c, p) for c in ("function", "task") for p in PLACES if p != "module"]
    for variable, callee, place in cells:
        name = f"{PREFIX}{variable}_{callee}_{place}"
        lines, stdout = design(variable, callee, place)
        header = [
            "/*", f":name: {name}",
            f":description: A match item in {PLACES[place][0]} passes {VARIABLES[variable][0]} by "
            f"reference to {CALLEES[callee][0]}",
            ":tags: proc", ":type: simulation", ":lrm: 1800-2023 13.5.2 16.5.1 16.11",
            ":oracle: spec", ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
            f":generator: gen_match_item_ref_matrix.py@{VERSION}", ":top_module: top",
            f":expected_stdout: @{name}.expected", "*/",
            "// Generated by tools/gen_match_item_ref_matrix.py; change the generator, not this "
            "file."]
        out[f"{name}.sv"] = "\n".join(header + lines) + "\n"
        out[f"{name}.expected"] = "\n".join(stdout) + "\n"
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    made = files()
    old = {p.name for p in OUT.glob(PREFIX + "*")}
    if args.check:
        bad = sorted(old ^ made.keys())
        bad += [n for n in made.keys() & old if (OUT / n).read_text() != made[n]]
        for name in bad:
            print(f"differs: {name}")
        return 1 if bad else 0
    for name in old - made.keys():
        (OUT / name).unlink()
    for name, content in made.items():
        (OUT / name).write_text(content)
    print(f"wrote {len(made)} files")
    return 0


if __name__ == "__main__":
    sys.exit(main())
