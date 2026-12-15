#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generate designs whose every module is instantiated (23.3.1, #79).

23.3.1 says that the top-level modules are the modules that no module
instantiation statement names, even one in a generate block that is not
instantiated, and that a design shall contain at least one of them. slang
ee345d42 only warned, without a location, when it found no module to
instantiate at the top, and the design was accepted; the pinned slang patch
for #79 reports an error at the module of the smallest name.

Axes: where the instantiation that closes the circle sits (a module body, a
conditional generate block whose condition is false, an else block, an
untaken case item, a loop of no iteration, a nested module); how it is
spelled (an instance, an array of instances, a parameter override, two
instances in one statement, a port connection); the circle (two modules,
one module that instantiates itself, a circle that a program joins). The
tests give no top module, so the top is the one the design implies. Legal
neighbours, the same with or without the patch: a top that instantiates a
chain, a top whose only instantiation is in a generate block that is not
instantiated (the module it names is still not a top-level module), a
circle below a top that it leaves out, and two top-level modules. The
expected values below follow from 23.3.1, independently of SIR.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "hier"
PREFIX = "top_level_absent_"
VERSION = 1
MESSAGE = ("the design has no top-level module: every module and program, including 'a', is "
           "named in a module instantiation")

# tag, description, design. "@" marks the name the error points at: the
# module of the smallest name among those instantiated.
ILLEGAL = [
    ("cycle", "two modules that instantiate each other in their bodies",
     ["module b;", "  a u ();", "endmodule", "module @a;", "  b u ();", "endmodule"]),
    ("self_if", "a module that instantiates itself in a conditional generate block",
     ["module @a #(parameter int N = 1);", "  if (N > 0) begin : g",
      "    a #(.N(N - 1)) u ();", "  end", "endmodule"]),
    ("if_false", "a circle closed in a conditional generate block whose condition is false",
     ["module @a;", "  b u ();", "endmodule", "module b;", "  if (0) begin : g",
      "    a u ();", "  end", "endmodule"]),
    ("else", "a circle closed in the else block of a conditional generate construct",
     ["module @a;", "  b u ();", "endmodule", "module b;", "  if (1) begin : g",
      "  end else begin : h", "    a u ();", "  end", "endmodule"]),
    ("case", "a circle closed in an untaken case generate item",
     ["module @a;", "  b u ();", "endmodule", "module b #(parameter int P = 1);", "  case (P)",
      "    0: begin : g", "      a u ();", "    end", "    default: begin : h", "    end",
      "  endcase", "endmodule"]),
    ("loop", "a circle closed in a loop generate construct of no iteration",
     ["module @a;", "  b u ();", "endmodule", "module b;",
      "  for (genvar i = 0; i < 0; i++) begin : g", "    a u ();", "  end", "endmodule"]),
    ("nested", "a circle closed in a nested module",
     ["module @a;", "  b u ();", "endmodule", "module b;", "  module inner;", "    a u ();",
      "  endmodule", "  inner i ();", "endmodule"]),
    ("array", "a circle closed by an array of instances",
     ["module @a;", "  b u ();", "endmodule", "module b;", "  a u [1:0] ();", "endmodule"]),
    ("override", "a circle closed by an instance with a parameter override",
     ["module @a #(parameter int W = 1);", "  b u ();", "endmodule", "module b;",
      "  a #(.W(2)) u ();", "endmodule"]),
    ("two_instances", "a circle closed by two instances in one statement",
     ["module @a;", "  b u ();", "endmodule", "module b;", "  a u1 (), u2 ();", "endmodule"]),
    ("port", "a circle closed by an instance with a port connection",
     ["module @a (input logic x);", "  b u ();", "endmodule", "module b;", "  logic y;",
      "  a u (.x(y));", "endmodule"]),
    ("program", "a circle of two modules, one of which instantiates a program",
     ["program p;", "endprogram", "module @a;", "  b u ();", "  p q ();", "endmodule",
      "module b;", "  a u ();", "endmodule"]),
]

# tag, description, design, expected output
LEGAL = [
    ("legal_chain", "a module that no instantiation names, over a chain of two",
     ["module t;", "  a u ();", "endmodule", "module a;", "  b v ();", "endmodule", "module b;",
      '  initial $display("%m");', "endmodule"], ["t.u.v"]),
    ("legal_generate", "a top whose only instantiation is in a generate block that is not "
     "instantiated",
     ["module t;", "  if (0) begin : g", "    a u ();", "  end", '  initial $display("%m");',
      "endmodule", "module a;", '  initial $display("%m");', "endmodule"], ["t"]),
    ("legal_cycle_below", "a circle of two modules below a top that instantiates one of them",
     ["module t;", "  a u ();", "endmodule", "module a;", "  b #(.N(0)) v ();", "endmodule",
      "module b #(parameter int N = 1);", "  if (N > 0) begin : g", "    a w ();", "  end",
      '  initial $display("%m");', "endmodule"], ["t.u.v"]),
    ("legal_two_tops", "two modules that no instantiation names",
     ["module t1;", "  a u ();", "endmodule", "module t2;", '  initial #1 $display("%m");',
      "endmodule", "module a;", '  initial $display("%m");', "endmodule"], ["t1.u", "t2"]),
]


def header(name, description, error):
    lines = ["/*", f":name: {name}", f":description: {description} (#79)",
             ":tags: hierarchy top", f":type: {'elaboration' if error else 'simulation'}",
             ":lrm: 1800-2023 23.3.1 27.3", ":oracle: spec", ":spec_check: ai",
             ":fourstate: no", ":nondeterministic: no", ":issue: 79",
             f":generator: gen_top_level_absent_matrix.py@{VERSION}"]
    if error:
        lines += [f":should_fail_because: {description}, so the design has no top-level module",
                  ":expected_error: {where}"]
    else:
        lines += [f":expected_stdout: @{name}.expected", f":expected_stderr: @{name}.stderr"]
    return lines + ["*/", "// Generated by tools/gen_top_level_absent_matrix.py; edit the "
                    "generator."]


def illegal(tag, description, design):
    name = PREFIX + tag
    rows = header(name, description, True) + design
    line = next(i for i, row in enumerate(rows) if "@" in row and not row.startswith(":"))
    column = rows[line].index("@") + 1
    rows[line] = rows[line].replace("@", "", 1)
    text = "\n".join(rows) + "\n"
    return {name + ".sv": text.replace("{where}", f"{line + 1}:{column}: error: {MESSAGE}")}


def legal(tag, description, design, output):
    name = PREFIX + tag
    text = "\n".join(header(name, description, False) + design) + "\n"
    return {name + ".sv": text, name + ".expected": "\n".join(output) + "\n", name + ".stderr": ""}


def files():
    out = {}
    for tag, description, design in ILLEGAL:
        out.update(illegal(tag, description, design))
    for tag, description, design, output in LEGAL:
        out.update(legal(tag, description, design, output))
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
                print(f"{name}: run tools/gen_top_level_absent_matrix.py", file=sys.stderr)
                bad = True
        else:
            path.write_text(text, encoding="utf-8")
    return int(bad)


if __name__ == "__main__":
    sys.exit(main())
