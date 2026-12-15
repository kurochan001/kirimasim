#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix tests of the checks of a class's constraint blocks
(RANDOMIZE_SPEC.md, "Checks of a class's constraint blocks"; TEST_SUITE.md,
"Mechanism matrix") in tests/suite/proc/.

  tools/gen_constraint_block_check_matrix.py           # writes the files
  tools/gen_constraint_block_check_matrix.py --check   # exit 1 if a file differs from what it would write

The rules (18.5.9, 18.5.13.1; RANDOMIZE_SPEC.md, added 2026-12-15, #183,
#184):

- An item of a solve ... before list written in parentheses is an error,
  at the parenthesis: the list holds names of random variables.
- A soft constraint that reads no random variable is an error, at its
  expression. A random variable is a rand or randc property of the class
  that is not a class handle, read directly or through rand handles only.
- Both are checked whether or not the class is randomized.
- slang rejects a dist that reads no random variable, soft or not
  (18.5.3), so that form is not among these.

The axes: the form (four of a parenthesized item, six of a soft
constraint that reads no random variable), and where the block is (in the
class, declared extern and defined outside it, in a derived class). One
design holds the legal neighbours, randomized: a soft constraint that
reads a random variable beside a state variable, through this, through a
rand handle, on the size and the elements of a rand array, under an
implication, in a derived class on a variable of the base, and solve ...
before without parentheses.
The expected outputs follow from the rules above, without reading
kirimasim's code.
"""

import argparse
import sys
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / "tests" / "suite" / "proc"
PREFIX = "constraint_block_check_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

SOLVE = ("a solve before list names random variables, which are not written in parentheses "
         "(IEEE 1800-2023 18.5.9)")
SOFT = ("a soft constraint must constrain a random variable, and this one reads none "
        "(IEEE 1800-2023 18.5.13.1)")

# (key, the constraint's body, the text the error is at, its message, why).
FORMS = [
    ("solve_first", "solve (x) before y;", "(x)", SOLVE, "a solve before item is in parentheses"),
    ("solve_after", "solve x before (y);", "(y)", SOLVE, "a solve before item is in parentheses"),
    ("solve_double", "solve ((x)) before y;", "((x))", SOLVE,
     "a solve before item is in parentheses"),
    ("solve_list", "solve x, (z) before y;", "(z)", SOLVE, "a solve before item is in parentheses"),
    ("soft_state", "soft mode == 2;", "mode == 2", SOFT, "a soft constraint reads only a state variable"),
    ("soft_implication", "x > 0 -> soft mode == 1;", "mode == 1", SOFT,
     "a soft constraint reads only a state variable"),
    ("soft_if", "if (x > 0) soft mode == 1;", "mode == 1", SOFT,
     "a soft constraint reads only a state variable"),
    ("soft_foreach", "foreach (fixed[i]) soft fixed[i] == 1;", "fixed[i] == 1", SOFT,
     "a soft constraint reads only a state array"),
    ("soft_handle", "soft plain.v == 1;", "plain.v", SOFT,
     "a soft constraint reads a rand member through a handle that is not rand"),
    ("soft_rand_handle", "soft held != null;", "held != null", SOFT,
     "a soft constraint reads only a rand handle, which is not a random variable"),
]
PLACES = ["class", "extern", "derived"]

ITEM = ["class item;", "  rand bit [3:0] v;", "endclass"]
MEMBERS = ["  rand bit [3:0] x, y, z;", "  bit [3:0] mode = 2;", "  bit [3:0] fixed[2];",
           "  item plain = new;", "  rand item held = new;"]


def header(name, description, kind, after):
    return ["/*", f":name: {name}", f":description: {description}", ":tags: proc",
            f":type: {kind}", ":lrm: 1800-2023 18.5.9 18.5.13.1", ":oracle: spec", ":spec_check: ai",
            ":fourstate: no", ":nondeterministic: no",
            f":generator: gen_constraint_block_check_matrix.py@{VERSION}"] + after


def error_test(form, place):
    key, body, at_text, message, why = form
    name = f"{PREFIX}{key}_{place}"
    if place == "class":
        design = ITEM + ["class sample;"] + MEMBERS + [f"  constraint c {{ {body} }}",
                                                       "endclass"]
    elif place == "extern":
        design = ITEM + ["class sample;"] + MEMBERS + ["  extern constraint c;", "endclass",
                                                       f"constraint sample::c {{ {body} }}"]
    else:
        design = ITEM + ["class base;"] + MEMBERS + ["endclass", "class sample extends base;",
                                                     f"  constraint c {{ {body} }}", "endclass"]
    design += ["module top;", "  sample s = new;", "  initial $display(\"ok=%0d\", s.randomize());",
               "endmodule"]
    row = next(k for k, line in enumerate(design) if body in line)
    column = design[row].index(at_text) + 1
    where = {"class": "in a class", "extern": "in an extern constraint block",
             "derived": "in a derived class"}[place]
    after = [f":should_fail_because: {why}"]
    lines_before = len(header(name, "", "", after + ["", "", ""]))
    after += [f":expected_error: {lines_before + row + 1}:{column}: error: {message}", "*/",
              "// Generated by tools/gen_constraint_block_check_matrix.py; change the generator, "
              "not this file."]
    lines = header(name, f"illegal: {why}, {where}", "elaboration", after) + design
    assert lines[lines_before + row] == design[row], name
    return name, lines


def legal_test():
    name = f"{PREFIX}legal"
    lines = header(name, "the legal neighbours of the checks of a class's constraint blocks: soft "
                   "constraints that read a random variable, and solve before without parentheses",
                   "simulation", [":top_module: top",
                    f":expected_stdout: @{name}.expected", "*/",
                    "// Generated by tools/gen_constraint_block_check_matrix.py; change the "
                    "generator, not this file."])
    lines += ITEM + [
        "class sample;", "  rand bit [3:0] value, other;", "  rand bit [3:0] arr[];",
        "  rand item held = new;", "  bit [3:0] mode = 2;",
        "  constraint mixed { soft value == mode + 1; }",
        "  constraint through_this { soft this.other == 7; }",
        "  constraint size { soft arr.size() == 2; }",
        "  constraint elements { foreach (arr[i]) soft arr[i] == i + 4; }",
        "  constraint through_handle { soft held.v == 5; }",
        "  constraint implied { mode > 0 -> soft value != 0; }",
        "  constraint order { solve value before other; }", "endclass",
        "class child extends sample;", "  constraint from_base { soft value == 9; }", "endclass",
        "module top;", "  sample s = new;", "  child c = new;", "  int ok;", "  initial begin",
        "    ok = s.randomize();",
        '    $display("ok=%0d value=%0d other=%0d size=%0d arr=%0d,%0d held=%0d", ok, s.value, '
        "s.other, s.arr.size(), s.arr[0], s.arr[1], s.held.v);",
        "    ok = c.randomize();", '    $display("ok=%0d child value=%0d", ok, c.value);',
        "  end", "endmodule"]
    return name, lines, ["ok=1 value=3 other=7 size=2 arr=4,5 held=5", "ok=1 child value=9"]


def files():
    out = {}
    for form in FORMS:
        for place in PLACES:
            name, lines = error_test(form, place)
            out[f"{name}.sv"] = "\n".join(lines) + "\n"
    name, lines, stdout = legal_test()
    out[f"{name}.sv"] = "\n".join(lines) + "\n"
    out[f"{name}.expected"] = "\n".join(stdout) + "\n"
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    bad = 0
    out = files()
    for name, text in out.items():
        path = OUT / name
        if args.check:
            if not path.exists() or path.read_text(encoding="utf-8") != text:
                print(f"gen_constraint_block_check_matrix: {name} is out of date; run "
                      "tools/gen_constraint_block_check_matrix.py", file=sys.stderr)
                bad += 1
        else:
            path.write_text(text, encoding="utf-8")
    if args.check:
        for path in sorted(OUT.glob(f"{PREFIX}*")):
            if path.name not in out:
                print(f"gen_constraint_block_check_matrix: {path.name} is not generated; "
                      "remove it", file=sys.stderr)
                bad += 1
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
