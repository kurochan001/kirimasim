#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generate foreach loops that name no loop variable, as constants (12.7.3, #126).

12.7.3 lets a foreach loop leave out loop variables, so that the dimensions
without one are not iterated, and lets the trailing commas be left out, so
a[], a[,] and a[, ,] are the same loop over a two- or three-dimensional
array. A named loop variable iterates its dimension, and the body runs once
for each combination of the named dimensions. The clause does not speak of
a loop with no loop variable at all; nothing is iterated, so the body runs
zero times (decided by the maintainer on 2026-11-14 in #126; the run time
and slang's a[] already gave zero).

slang ee345d42 gave one for a[,] and a[, ,] in constant evaluation; the
slang fork patch for #126 makes it zero. So each count is computed twice: by
a constant function whose result is a parameter (slang's constant
evaluation) and by the same function called at run time.

Axes: five array shapes (fixed two- and three-dimensional, a dynamic array
of fixed arrays, a queue of queues, an associative array of queues); every
spelling with no loop variable and the spellings that name some (controls);
the container of the constant: a module localparam, a module parameter, a
package localparam, a named block in the function, a generate block, and a
class method called only at run time (a control without a constant).
The illegal neighbours stay errors: a loop with no brackets, which the
syntax of 12.7.3 requires even when no variable is named, and a variable
named past the last dimension, which makes more loop variables than
dimensions. kirimasim does not run an associative foreach that names the
key and leaves a later variable out (a[k,]) yet, so that spelling is not in
the matrix. The expected counts below follow from the standard,
independently of SIR.
"""

import argparse
import sys
from math import prod
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "proc"
VERSION = 1

# shape: declaration, statements that size the array, the sizes of its
# dimensions, and the spellings: (loop list, the dimensions it names)
SHAPES = {
    "fixed2": ("int a[2][3];", [], (2, 3),
               [("[]", ()), ("[,]", ()), ("[i,]", (0,)), ("[,j]", (1,)), ("[i,j]", (0, 1))]),
    "fixed3": ("int a[2][3][2];", [], (2, 3, 2),
               [("[]", ()), ("[,]", ()), ("[, ,]", ()), ("[i, ,]", (0,)), ("[,j,]", (1,)),
                ("[, ,k]", (2,)), ("[i,j,k]", (0, 1, 2))]),
    "dynamic_outer": ("int a[][3];", ["a = new[4];"], (4, 3),
                      [("[]", ()), ("[,]", ()), ("[i,]", (0,)), ("[i,j]", (0, 1))]),
    "queue_outer": ("int a[$][$];", ["a.push_back('{1, 2});", "a.push_back('{3, 4});"], (2, 2),
                    [("[]", ()), ("[,]", ()), ("[i,]", (0,)), ("[i,j]", (0, 1))]),
    "assoc_outer": ("int a[string][$];",
                    ["a[\"x\"] = '{1, 2};", "a[\"y\"] = '{3, 4};", "a[\"z\"] = '{5, 6};"],
                    (3, 2), [("[]", ()), ("[,]", ()), ("[k,j]", (0, 1))]),
}
SHAPE_TEXT = {"fixed2": "a fixed two-dimensional array", "fixed3": "a fixed three-dimensional array",
              "dynamic_outer": "a dynamic array of fixed arrays",
              "queue_outer": "a queue of queues",
              "assoc_outer": "an associative array of queues"}
CONTAINERS = ("module_localparam", "module_parameter", "package", "named_block", "generate",
              "class_method")


def count(sizes, named):
    """12.7.3: no loop variable, no iteration; else the named dimensions multiply."""
    return prod(sizes[d] for d in named) if named else 0


def counter(shape, indent, named_block, method=False):
    decl, setup, _, spellings = SHAPES[shape]
    pad = " " * indent
    lifetime = "" if method else "automatic "
    lines = [f"{pad}function {lifetime}int count(int which);", f"{pad}  {decl}",
             f"{pad}  int n = 0;"] + [f"{pad}  {s}" for s in setup]
    inner = pad + ("    " if named_block else "  ")
    if named_block:
        lines.append(f"{pad}  begin : walk")
    lines.append(f"{inner}case (which)")
    lines += [f"{inner}  {i}: foreach (a{loop}) n++;" for i, (loop, _) in enumerate(spellings)]
    lines.append(f"{inner}endcase")
    if named_block:
        lines.append(f"{pad}  end")
    lines += [f"{pad}  return n;", f"{pad}endfunction"]
    return lines


def test(container, shape):
    _, _, sizes, spellings = SHAPES[shape]
    name = f"foreach_no_loop_variable_{container}_{shape}"
    how = {"module_localparam": "for a module localparam",
           "module_parameter": "for a module parameter",
           "package": "for a package localparam",
           "named_block": "with the loops in a named block, for a localparam",
           "generate": "for a localparam of a generate block"}
    how = (f"counted by a constant function {how[container]} and at run time"
           if container in how else "counted by a class method at run time")
    keyword = "parameter" if container == "module_parameter" else "localparam"
    params = [f"  {keyword} int P{i} = count({i});" for i in range(len(spellings))]
    prefix = {"package": "pkg::", "generate": "g."}.get(container, "")
    body, expected = [], []
    for i, (loop, named) in enumerate(spellings):
        n = count(sizes, named)
        if container == "class_method":
            body.append(f'    $display("a{loop}: %0d", c.count({i}));')
            expected.append(f"a{loop}: {n}")
        else:
            call = "pkg::count" if container == "package" else "count"
            body.append(f'    $display("a{loop}: %0d %0d", {prefix}P{i}, {call}({i}));')
            expected.append(f"a{loop}: {n} {n}")
    lines = ["/*", f":name: {name}",
             f":description: foreach over {SHAPE_TEXT[shape]} with no loop variable runs no"
             f" iteration, {how} (#126)",
             ":tags: proc foreach", ":type: simulation", ":lrm: 1800-2023 12.7.3 13.4.3",
             ":oracle: spec", ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
             ":issue: 126", f":generator: gen_foreach_no_loop_variable_matrix.py@{VERSION}",
             ":top_module: top", f":expected_stdout: @{name}.expected",
             f":expected_stderr: @{name}.stderr", "*/",
             "// Generated by tools/gen_foreach_no_loop_variable_matrix.py; edit the generator."]
    if container == "package":
        lines += ["package pkg;"] + counter(shape, 2, False) + params + ["endpackage"]
        lines += ["module top;", "  initial begin"] + body + ["  end", "endmodule"]
    elif container == "class_method":
        lines += ["class counter_c;"] + counter(shape, 2, False, method=True)
        lines += ["endclass", "module top;", "  initial begin", "    automatic counter_c c = new;"]
        lines += body + ["  end", "endmodule"]
    elif container == "generate":
        lines += ["module top;"] + counter(shape, 2, False) + ["  if (1) begin : g"]
        lines += ["  " + p for p in params] + ["  end", "  initial begin"] + body
        lines += ["  end", "endmodule"]
    else:
        lines += ["module top;"] + counter(shape, 2, container == "named_block") + params
        lines += ["  initial begin"] + body + ["  end", "endmodule"]
    return {name + ".sv": "\n".join(lines) + "\n",
            name + ".expected": "\n".join(expected) + "\n", name + ".stderr": ""}


# tag, why, the loop, the text the error points at, the message
ILLEGAL = [
    ("no_brackets", "a foreach loop needs the brackets even with no loop variable",
     "foreach (a) n++;", ")", "expected '['"),
    ("past_last_dimension", "the loop names a variable past the last of the three dimensions"
     " of int a[2][3]", "foreach (a[, , , m]) n++;", ", , , m",
     "too many loop variables for array of type 'int$[2][3]'"),
]


def illegal_test(tag, why, loop, marker, message):
    name = f"foreach_no_loop_variable_illegal_{tag}"
    head = ["/*", f":name: {name}", f":description: illegal: {why} (#126)",
            ":tags: proc foreach", ":type: elaboration", ":lrm: 1800-2023 12.7.3",
            ":oracle: spec", ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
            ":issue: 126", f":generator: gen_foreach_no_loop_variable_matrix.py@{VERSION}",
            ":top_module: top", f":should_fail_because: {why}", None, "*/",
            "// Generated by tools/gen_foreach_no_loop_variable_matrix.py; edit the generator."]
    src = ["module top;", "  function automatic int count();", "    int a[2][3];",
           "    int n = 0;", f"    {loop}", "    return n;", "  endfunction",
           "  localparam int P = count();", "  initial $display(\"%0d\", P);", "endmodule"]
    line = len(head) + 1 + src.index(f"    {loop}")
    column = 4 + loop.index(marker) + 1
    head[head.index(None)] = f":expected_error: {line}:{column}: error: {message}"
    return {name + ".sv": "\n".join(head + src) + "\n"}


def files():
    out = {name: text for container in CONTAINERS for shape in SHAPES
           for name, text in test(container, shape).items()}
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
                print(f"{name}: run tools/gen_foreach_no_loop_variable_matrix.py", file=sys.stderr)
                bad = True
        else:
            path.write_text(text, encoding="utf-8")
    return int(bad)


if __name__ == "__main__":
    sys.exit(main())
