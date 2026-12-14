#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix tests of the implicit sensitivity of always_comb
and always_latch, of TEST_SUITE.md ("Mechanism matrix"), in
tests/suite/proc/.

  tools/gen_comb_sensitivity_matrix.py           # writes the files
  tools/gen_comb_sensitivity_matrix.py --check   # exit 1 if a file differs from what it would write

The block runs again when a variable it reads changes: in the block, in
the functions it calls (and those they call), in the arguments of the
tasks it calls, and in the expressions of its immediate assertions. What
the body of a called task reads is no part of the sensitivity, nor what
the action blocks of its assertions read, in the block or in a function
it calls, nor what a function called from an action block reads
(9.2.2.2.1, 16.3; SCHEDULER_SPEC.md 6.3). A reference to a class object,
the handle and the indices of the reference included, and a method call of
one add nothing, apart from what the arguments of the call read (9.2.2.2.1;
UNSPECIFIED_BEHAVIOR D4), in the block and in a function it calls.
always_latch has the same sensitivity (9.2.2.3).

The axes: the block (always_comb, always_latch); where it reads v (the
places above). Each test changes v once, after the block ran at time 0,
and prints how many times it ran: 2 if v is in the sensitivity, 1 if
not. The cells of class objects change the property, or the handle,
instead of v where the place says so.

The expected outputs follow from the rules above, computed below.
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / "tests" / "suite" / "proc"
PREFIX = "comb_sensitivity_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

F = ["function automatic logic [7:0] f(logic [7:0] x);", "  return x + v;", "endfunction"]
CLASS = ["class C;", "  logic [7:0] v = 8'd0;",
         "  function logic [7:0] get(logic [7:0] x);", "    return x + v;", "  endfunction",
         "endclass"]
# A class with an unpacked array property, and one whose property is an
# array of handles of C, both elements set by its constructor, so that no
# static initializer reads another (UNSPECIFIED_BEHAVIOR J3).
CLASS_ARRAY = ["class C;", "  logic [7:0] w[2] = '{8'd0, 8'd0};", "endclass"]
CLASS_HANDLES = CLASS + ["class D;", "  C hs[2];", "  function new();", "    hs[0] = new;",
                         "    hs[1] = new;", "  endfunction", "endclass"]
# (name, the items of the module before the block, the statements of the
# block after runs++, whether v is in the sensitivity, what the
# description calls the place, the clauses[, the change at time 1])
PLACES = [
    ("block", [], ["y = a + v;"], True, "in the block", ["9.2.2.2.1"]),
    ("function", F, ["y = f(a);"], True, "in a function it calls", ["9.2.2.2.1"]),
    ("function_nested", F + ["function automatic logic [7:0] g(logic [7:0] x);",
                             "  return f(x);", "endfunction"],
     ["y = g(a);"], True, "in a function that a function it calls calls", ["9.2.2.2.1"]),
    ("task_argument", ["task automatic t(input logic [7:0] x, output logic [7:0] r);",
                       "  r = x;", "endtask"],
     ["t(v, y);"], True, "in an argument of a task it calls", ["9.2.2.2.1"]),
    ("task_body", ["task automatic t(input logic [7:0] x, output logic [7:0] r);",
                   "  r = x + v;", "endtask"],
     ["t(a, y);"], False, "in the body of a task it calls", ["9.2.2.2.1"]),
    ("task_body_function", F + ["task automatic t(input logic [7:0] x, output logic [7:0] r);",
                                "  r = f(x);", "endtask"],
     ["t(a, y);"], False, "in a function that a task it calls calls", ["9.2.2.2.1"]),
    ("assert_expression", [], ["y = a;", "assert (v != 8'd5);"], True,
     "in the expression of an immediate assertion", ["9.2.2.2.1", "16.3"]),
    ("assert_pass_action", [], ["y = a;", "assert (a != 8'd0) if (v == 8'd9) $display(\"v\");"],
     False, "in the pass action of an immediate assertion", ["9.2.2.2.1", "16.3"]),
    ("assert_fail_action", [],
     ["y = a;", "assert (a != 8'd0) else if (v == 8'd9) $display(\"v\");"], False,
     "in the fail action of an immediate assertion", ["9.2.2.2.1", "16.3"]),
    ("action_function", F, ["y = a;", "assert (a != 8'd0) else $display(\"%0d\", f(a));"],
     False, "in a function an action block calls", ["9.2.2.2.1", "16.3"]),
    ("deferred_action", [], ["y = a;", "assert #0 (a != 8'd0) else $display(\"%0d\", v);"],
     False, "in the action of a deferred assertion", ["9.2.2.2.1", "16.4"]),
    ("deferred_final_action", [],
     ["y = a;", "assert final (a != 8'd0) else $display(\"%0d\", v);"], False,
     "in the action of a final deferred assertion", ["9.2.2.2.1", "16.4"]),
    ("function_action", ["function automatic logic [7:0] h(logic [7:0] x);",
                         "  assert (x != 8'd0) else if (v == 8'd9) $display(\"v\");",
                         "  return x;", "endfunction"],
     ["y = h(a);"], False, "in an action block of an assertion in a function it calls",
     ["9.2.2.2.1", "16.3"]),
    ("class_property", CLASS + ["C h = new;"], ["y = a + h.v;"], False,
     "through a class handle, and the property changes", ["9.2.2.2.1", "8.4"], "h.v = 8'd3;"),
    ("class_handle", CLASS + ["C h = new, k = new;"], ["y = a + h.v;"], False,
     "through a class handle, and the handle changes", ["9.2.2.2.1", "8.4"], "begin k.v = 8'd3; h = k; end"),
    ("class_method", CLASS + ["C h = new;"], ["y = h.get(a);"], False,
     "in a method of a class object it calls, and the property changes", ["9.2.2.2.1", "8.10"],
     "h.v = 8'd3;"),
    ("class_method_argument", CLASS + ["C h = new;"], ["y = h.get(v);"], True,
     "in an argument of a method of a class object it calls", ["9.2.2.2.1", "8.10"]),
    ("class_handle_value", CLASS + ["C h = new, k = new;"], ["y = (h == k) ? 8'd1 : a;"], False,
     "as the value of a class handle, and the handle changes", ["9.2.2.2.1", "8.4"], "h = k;"),
    ("class_handle_other", CLASS + ["C h = new, k = new;"],
     ["y = h.get(a) + ((k != null) ? 8'd0 : 8'd1);"], False,
     "as the value of another class handle, and that handle changes", ["9.2.2.2.1", "8.4"],
     "k = null;"),
    ("class_property_index", CLASS_ARRAY + ["C h = new;"], ["y = a + h.w[v[0]];"], False,
     "as the index of an array property of a class object", ["9.2.2.2.1", "8.4"]),
    ("class_handle_index", CLASS_HANDLES + ["D d = new;"], ["y = a + d.hs[v[0]].v;"], False,
     "as the index of an array of class handles, through which it reads a property",
     ["9.2.2.2.1", "8.4"]),
    ("class_method_receiver_index", CLASS_HANDLES + ["D d = new;"], ["y = d.hs[v[0]].get(a);"],
     False, "as the index of an array of class handles, whose method it calls",
     ["9.2.2.2.1", "8.10"]),
    ("class_method_receiver_index_argument", CLASS_HANDLES + ["D d = new;"],
     ["y = d.hs[a[0]].get(v);"], True,
     "in an argument of a method it calls through an array of class handles",
     ["9.2.2.2.1", "8.10"]),
    ("function_class_property_index",
     CLASS_ARRAY + ["C h = new;", "function automatic logic [7:0] f(logic [7:0] x);",
                    "  return x + h.w[v[0]];", "endfunction"],
     ["y = f(a);"], False,
     "as the index of an array property of a class object, in a function it calls",
     ["9.2.2.2.1", "8.4"]),
]
BLOCKS = ["always_comb", "always_latch"]


def header(name, description, lrm):
    return [
        "/*",
        f":name: {name}",
        f":description: {description}",
        ":tags: proc",
        ":type: simulation",
        ":lrm: 1800-2023 " + " ".join(lrm),
        ":oracle: spec",
        ":spec_check: ai",
        ":fourstate: no",
        ":nondeterministic: no",
        f":generator: gen_comb_sensitivity_matrix.py@{VERSION}",
        ":issue: 21",
        ":top_module: top",
        f":expected_stdout: @{name}.expected",
        "*/",
        "// Generated by tools/gen_comb_sensitivity_matrix.py; change the generator, not this "
        "file.",
        "`timescale 1ns/1ns",
    ]


def case(block, place):
    pname, items, stmts, sensitive, where, clauses = place[:6]
    change = place[6] if len(place) > 6 else "v = 8'd3;"
    name = f"{PREFIX}{block}_{pname}"
    lines = ["module top;", "  logic [7:0] a = 8'd1, v = 8'd0, y;", "  int runs;"]
    lines += [f"  {x}" for x in items]
    lines += [f"  {block} begin", "    runs++;"] + [f"    {x}" for x in stmts] + ["  end"]
    lines += ["  initial begin", f"    #1 {change}", "    #1 $display(\"runs=%0d\", runs);", "  end",
              "endmodule"]
    lrm = clauses + (["9.2.2.3"] if block == "always_latch" else [])
    description = (f"{block} reads v {where}: a change of v runs it again"
                   if sensitive else f"{block} reads v {where}: a change of v does not run it")
    return name, header(name, description, lrm) + lines, [f"runs={2 if sensitive else 1}"]


def files():
    out = {}
    for block in BLOCKS:
        for place in PLACES:
            name, text, expected = case(block, place)
            out[f"{name}.sv"] = "\n".join(text) + "\n"
            out[f"{name}.expected"] = "\n".join(expected) + "\n"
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
                print(f"gen_comb_sensitivity_matrix: {path.relative_to(OUT.parent.parent.parent)} "
                      "is out of date; run tools/gen_comb_sensitivity_matrix.py", file=sys.stderr)
                bad += 1
        else:
            path.write_text(text, encoding="utf-8")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
