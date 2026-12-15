#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generate sequences that can never match where a property needs a match (16.12.22, #195).

16.12.22 requires a sequence used as a property to be nondegenerate and to
admit no empty match, the antecedent of |-> to be nondegenerate, and the
antecedent of |=> to admit at least one match. A sequence that can never be
matched breaks all three. Degeneracy is defined on the structure of the
sequence (F.5.2): a word whose letters satisfy every boolean matches a
sequence with a false boolean, so 1'b0 is nondegenerate, while
(a ##1 b) intersect (a ##2 b) is not, its operands having different
lengths. 16.14.3 makes the operand of cover sequence a sequence, not a
property, so none of the restrictions applies there. slang gave only its
seq-no-match warning in all of these places; the slang fork patch "Report
sequences that never match where a property needs a match" makes it an
error in the three positions and keeps the warning for cover sequence and
for sequences that fail only by a false boolean.

Axes of the illegal cases: the position (the whole property, the
consequent of |->, the antecedent of |->, the antecedent of |=>) x the
spelling (the sequence written in place, a named sequence, a named sequence
with arguments) x the container of the assertion (a module, an interface,
a program, a generate block). The shape of the sequence (an intersect of
different lengths, a within whose inner sequence is the longer, a fusion
with an empty match (16.9.2.1), and a concatenation with such an intersect
inside) turns with the cells. Legal neighbours, accepted with and without
the patch: the same shapes under cover sequence, sequences in the four
positions that fail only by a false boolean, and nondegenerate sequences of
the same shapes in the four positions.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "proc"
VERSION = 1
PREFIX = "sequence_nondegenerate"
GENERATOR = f"gen_{PREFIX}_matrix.py"
MESSAGE = "sequence must admit at least one match"
# shape: description, the sequence over x, y, z, and the text the error points at.
SHAPES = {
    "intersect": ("an intersect of sequences of different lengths",
                  "(x ##1 y) intersect (x ##2 y)", "(x ##1 y) intersect"),
    "within": ("a within whose inner sequence is longer than the outer",
               "(x ##3 y) within (x ##1 y)", "(x ##3 y) within"),
    "empty_fusion": ("a fusion with a sequence that admits only an empty match",
                     "x ##0 y[*0]", "x ##0"),
    "nested": ("a concatenation holding an intersect of different lengths",
               "x ##1 ((y ##1 z) intersect (y ##2 z))", "(y ##1 z) intersect"),
}
# Nondegenerate sequences of the same shapes.
GOOD = {
    "intersect": "(x ##1 y) intersect (x ##[1:2] y)",
    "within": "(x ##1 y) within (x ##3 y)",
    "empty_fusion": "x ##0 y[*1]",
    "nested": "x ##1 ((y ##1 z) intersect (y ##[1:2] z))",
}
# Sequences that fail to match only by a false boolean.
FALSE = ("1'b0", "x ##1 1'b0", "(x ##1 y) intersect (1'b0 ##1 y)", "1'b0 ##0 y")
POSITIONS = {
    "property": ("used as the property", "{}"),
    "consequent": ("used as the consequent of |->", "c |-> ({})"),
    "overlap": ("used as the antecedent of |->", "({}) |-> c"),
    "nonoverlap": ("used as the antecedent of |=>", "({}) |=> c"),
}
SPELLINGS = {"inline": "written in place", "named": "through a named sequence",
             "named_arg": "through a named sequence with arguments"}
CONTAINERS = {"module": ("a module", "assert"), "interface": ("an interface", "assume"),
              "program": ("a program", "cover"), "generate": ("a generate block", "assert")}


def operands(sequence, spelling):
    """The sequence over the signals a, b and c, and the declaration of the
    named sequence it goes through."""
    if spelling == "inline":
        text = sequence.replace("x", "a").replace("y", "b").replace("z", "c")
        return text, []
    if spelling == "named":
        body = sequence.replace("x", "a").replace("y", "b").replace("z", "c")
        return "s_nd", [f"sequence s_nd; {body}; endsequence"]
    return "s_nd(a, b, c)", [f"sequence s_nd(x, y, z); {sequence}; endsequence"]


def design(container, decls, item):
    """A design whose container holds the declarations and the item."""
    inner = ["logic a = 1, b = 1, c = 1;"] + decls + [item]
    if container == "module":
        return (["module top;", "  logic clk = 0;"] + ["  " + line for line in inner]
                + ["endmodule"])
    if container == "generate":
        return (["module top;", "  logic clk = 0;", "  for (genvar g = 0; g < 1; g++) begin : gb"]
                + ["    " + line for line in inner] + ["  end", "endmodule"])
    keyword = "interface" if container == "interface" else "program"
    return ([f"{keyword} unit(input logic clk);"] + ["  " + line for line in inner]
            + [f"end{keyword}", "module top;", "  logic clk = 0;", "  unit u(clk);",
               "endmodule"])


def header(name, description, lrm, extra):
    return ["/*", f":name: {name}", f":description: {description} (#195)",
            ":tags: assertion sequence", ":type: elaboration", f":lrm: 1800-2023 {lrm}",
            ":oracle: spec", ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
            ":issue: 195", f":generator: {GENERATOR}@{VERSION}", ":top_module: top"] + extra + [
            "*/", f"// Generated by tools/{GENERATOR}; edit the generator."]


def illegal(position, spelling, container, shape):
    description, sequence, needle = SHAPES[shape]
    used, decls = operands(sequence, spelling)
    where, directive = CONTAINERS[container]
    item = f"{directive} property (@(posedge clk) {POSITIONS[position][1].format(used)});"
    name = f"{PREFIX}_{position}_{spelling}_{container}"
    text = (f"{description[0].upper()}{description[1:]}, {SPELLINGS[spelling]}, "
            f"{POSITIONS[position][0]} of {directive} property in {where}")
    lines = header(name, text, "16.12.22", [":should_fail_because: x", ":expected_error: x"])
    lines += design(container, decls, item)
    if spelling == "inline":
        needle = needle.replace("x", "a").replace("y", "b").replace("z", "c")
        number = next(i for i, line in enumerate(lines, 1) if line.strip() == item)
    else:
        if spelling == "named":
            needle = needle.replace("x", "a").replace("y", "b").replace("z", "c")
        number = next(i for i, line in enumerate(lines, 1)
                      if line.strip().startswith("sequence s_nd"))
    column = lines[number - 1].index(needle) + 1
    reason = {"property": "a sequence used as a property shall be nondegenerate (16.12.22 a)",
              "consequent": "a sequence used as a property shall be nondegenerate (16.12.22 a)",
              "overlap": "the antecedent of |-> shall be nondegenerate (16.12.22 b)",
              "nonoverlap": "the antecedent of |=> shall admit at least one match"
                            " (16.12.22 c)"}[position]
    extra = [f":should_fail_because: {reason}, and this sequence can never match",
             f":expected_error: {number}:{column}: error: {MESSAGE}"]
    lines = header(name, text, "16.12.22", extra) + design(container, decls, item)
    return {name + ".sv": "\n".join(lines) + "\n"}


def legal(name, text, container, decls, item):
    lines = header(name, text, "16.12.22 16.14.3 F.5.2", []) + design(container, decls, item)
    return {name + ".sv": "\n".join(lines) + "\n"}


def files():
    out = {}
    shapes = tuple(SHAPES)
    for p, position in enumerate(POSITIONS):
        for s, spelling in enumerate(SPELLINGS):
            for c, container in enumerate(CONTAINERS):
                out.update(illegal(position, spelling, container, shapes[(s + c) % len(shapes)]))
    for h, shape in enumerate(SHAPES):
        for c, container in enumerate(CONTAINERS):
            spelling = tuple(SPELLINGS)[(h + c) % len(SPELLINGS)]
            used, decls = operands(SHAPES[shape][1], spelling)
            text = (f"{SHAPES[shape][0][0].upper()}{SHAPES[shape][0][1:]}, {SPELLINGS[spelling]},"
                    f" under cover sequence in {CONTAINERS[container][0]}")
            out.update(legal(f"{PREFIX}_legal_cover_{shape}_{container}", text, container, decls,
                             f"cover sequence (@(posedge clk) {used});"))
    for p, position in enumerate(POSITIONS):
        for c, container in enumerate(CONTAINERS):
            where, directive = CONTAINERS[container]
            false = FALSE[(p + c) % len(FALSE)]
            used, decls = operands(false, "inline")
            text = (f"A sequence that fails only by a false boolean, {POSITIONS[position][0]} of "
                    f"{directive} property in {where}")
            item = f"{directive} property (@(posedge clk) {POSITIONS[position][1].format(used)});"
            out.update(legal(f"{PREFIX}_legal_false_{position}_{container}", text, container,
                             decls, item))
            shape = shapes[(p + c) % len(shapes)]
            spelling = tuple(SPELLINGS)[(p + c) % len(SPELLINGS)]
            used, decls = operands(GOOD[shape], spelling)
            text = (f"A nondegenerate neighbour of {SHAPES[shape][0]}, {SPELLINGS[spelling]}, "
                    f"{POSITIONS[position][0]} of {directive} property in {where}")
            item = f"{directive} property (@(posedge clk) {POSITIONS[position][1].format(used)});"
            out.update(legal(f"{PREFIX}_legal_good_{position}_{container}", text, container,
                             decls, item))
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
