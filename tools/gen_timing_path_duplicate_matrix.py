#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generate module paths declared more than once (30.4.4.3, 30.4.4.4, #200).

30.4.4.3 lets an edge-sensitive path be declared more than once only when its
edge or its condition makes each declaration unique, and requires all the
edge-sensitive paths to one port to reference it in the same way: as the
entire port, a bit-select or a part-select. 30.4.4.4 forbids an ifnone
condition and an unconditional simple path for the same module path. slang
ee345d42 reported all of these as the warning dup-timing-path; the pinned
slang patch for #200 makes them errors.

Axes: the rule (same edge and no condition, same edge and the same
condition, references of different kinds, ifnone with an unconditional
path in either order); the place of the reference (the output and the
input terminal); the kind of reference (entire port, bit-select,
part-select); the connection (parallel => and full *>) and the width
(scalar and vector ports). The legal neighbours run: different edges,
different conditions, different bits, the same part-select with different
edges, ifnone next to conditional paths, and two identical simple paths,
which the standard does not forbid and slang keeps a warning. Path delays
do not change final values, so each run prints the outputs after all of
them. The expected values below follow from the standard.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "syntax"
PREFIX = "timing_path_duplicate"
GENERATOR = "gen_timing_path_duplicate_matrix.py"
VERSION = 1
NOT_UNIQUE = ("edge-sensitive path has the same edge and condition as a previous declaration"
              " of the same path")
SELECT = ("edge-sensitive paths to the same port must all reference it as the entire port,"
          " a bit-select, or a part-select")
IFNONE = "module path cannot have both an ifnone condition and an unconditional declaration"
DUPLICATE = "duplicate timing path [-Wdup-timing-path]"

# tag: (description, reason, first path, second path, start of the second
# path's input terminal, message)
ERRORS = {
    "same_edge_bit_select": (
        "an edge-sensitive parallel path to a bit-select is declared twice with the same edge",
        "the path from clk to q[0] is declared twice with posedge and no condition",
        "(posedge clk => (q[0] : a)) = 1;", "(posedge clk => (q[0] : a)) = 2;",
        "clk =>", NOT_UNIQUE),
    "same_edge_entire_port": (
        "an edge-sensitive full path to an entire vector port is declared twice with the same edge",
        "the path from clk to q is declared twice with negedge and no condition",
        "(negedge clk *> (q : a)) = 1;", "(negedge clk *> (q : a)) = 2;",
        "clk *>", NOT_UNIQUE),
    "same_condition_scalar": (
        "an edge-sensitive path to a scalar port is declared twice with the same edge and condition",
        "the path from clk to y is declared twice with posedge and the condition en",
        "if (en) (posedge clk => (y : a)) = (2, 3);", "if (en) (posedge clk => (y : a)) = (6, 7);",
        "clk =>", NOT_UNIQUE),
    "same_condition_part_select": (
        "an edge-sensitive full path to a part-select is declared twice with the same edge and an"
        " equal compound condition",
        "the path from clk to q[3:2] is declared twice with posedge and the condition en && a",
        "if (en && a) (posedge clk *> (q[3:2] : a)) = 1;",
        "if (en && a) (posedge clk *> (q[3:2] : a)) = 2;", "clk *>", NOT_UNIQUE),
    "entire_and_bit_output": (
        "edge-sensitive paths reference an output as the entire port and as a bit-select",
        "the output q is referenced as the entire port and as the bit-select q[1]",
        "(posedge clk *> (q : a)) = 1;", "(negedge clk => (q[1] : a)) = 2;",
        "clk =>", SELECT),
    "part_and_bit_output": (
        "conditional edge-sensitive paths reference an output as a part-select and a bit-select",
        "the output q is referenced as the part-select q[3:0] and as the bit-select q[0]",
        "if (en) (posedge clk *> (q[3:0] : a)) = 1;", "if (!en) (posedge clk => (q[0] : a)) = 2;",
        "clk =>", SELECT),
    "entire_and_part_output": (
        "edge-sensitive paths reference an output as the entire port and as a part-select",
        "the output q is referenced as the entire port and as the part-select q[1:0]",
        "(posedge clk *> (q : a)) = 1;", "(negedge clk *> (q[1:0] : a)) = 2;",
        "clk *>", SELECT),
    "entire_and_bit_input": (
        "edge-sensitive paths reference an input as the entire port and as a bit-select",
        "the input c is referenced as the entire port and as the bit-select c[0]",
        "(posedge c *> (y : a)) = 1;", "(negedge c[0] *> (y : a)) = 2;",
        "c[0] *>", SELECT),
    "ifnone_then_unconditional": (
        "a scalar simple path has an ifnone delay and then an unconditional delay",
        "the path from a to y has both ifnone and an unconditional declaration",
        "ifnone (a => y) = 2;", "(a => y) = 1;", "a => y", IFNONE),
    "unconditional_then_ifnone": (
        "a full simple path has an unconditional delay and then an ifnone delay",
        "the path from a to y has both an unconditional declaration and ifnone",
        "(a *> y) = 1;", "ifnone (a *> y) = 2;", "a *> y", IFNONE),
    "ifnone_vector_parallel": (
        "a parallel path between vector ports has an unconditional delay and an ifnone delay",
        "the path from d to q has both an unconditional declaration and ifnone",
        "(d => q) = 1;", "ifnone (d => q) = 3;", "d => q", IFNONE),
}

# tag: (description, paths, whether slang warns about the second path)
LEGAL = {
    "different_edges": (
        "an edge-sensitive path to a bit-select is declared with posedge and with negedge",
        ["(posedge clk => (q[0] : a)) = 1;", "(negedge clk => (q[0] : a)) = 2;"], False),
    "different_conditions": (
        "an edge-sensitive path to an entire port is declared under two different conditions",
        ["if (en) (posedge clk *> (q : a)) = 1;", "if (!en) (posedge clk *> (q : a)) = 2;"],
        False),
    "different_bits": (
        "edge-sensitive paths with the same edge go to two different bit-selects",
        ["(posedge clk => (q[0] : a)) = 1;", "(posedge clk => (q[1] : a)) = 2;"], False),
    "same_part_select": (
        "edge-sensitive paths reference the same part-select with different edges",
        ["(posedge clk *> (q[1:0] : a)) = 1;", "(negedge clk *> (q[1:0] : a)) = 2;"], False),
    "ifnone_and_condition": (
        "a scalar simple path has a conditional delay and an ifnone delay",
        ["if (en) (a => y) = 1;", "ifnone (a => y) = 2;"], False),
    "ifnone_and_two_conditions": (
        "a vector parallel path has two conditional delays and an ifnone delay",
        ["if (en) (d => q) = 1;", "if (!en) (d => q) = 2;", "ifnone (d => q) = 3;"], False),
    "identical_simple_paths": (
        "a simple path is declared twice without conditions, which slang reports as a warning",
        ["(a => y) = 1;", "(a => y) = 2;"], True),
}


def design(paths):
    return (["`timescale 1ns/1ns",
             "module path_cell(input wire clk, input wire en, input wire a, input wire [1:0] c,",
             "                 input wire [3:0] d, output wire [3:0] q, output wire y);",
             "  assign q = d;",
             "  assign y = a;",
             "  specify"]
            + ["    " + path for path in paths]
            + ["  endspecify",
               "endmodule",
               "module top;",
               "  reg clk = 1'b0, en = 1'b1, a = 1'b1;",
               "  reg [1:0] c = 2'b01;",
               "  reg [3:0] d = 4'h5;",
               "  wire [3:0] q;",
               "  wire y;",
               "  path_cell u(.clk(clk), .en(en), .a(a), .c(c), .d(d), .q(q), .y(y));",
               "  initial begin",
               "    #10 clk = 1'b1;",
               "    #10 clk = 1'b0;",
               '    #30 $display("q=%h y=%b", q, y);',
               "  end",
               "endmodule"])


def header(name, description, kind, extra):
    lines = ["/*", f":name: {name}", f":description: {description} (30.4.4)",
             ":tags: syntax specify", f":type: {kind}", ":lrm: 1800-2023 30.4.4.3 30.4.4.4",
             ":oracle: spec", ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
             ":issue: 200", f":generator: {GENERATOR}@{VERSION}", ":top_module: top"]
    return lines + extra + ["*/", f"// Generated by tools/{GENERATOR}; change the generator,"
                            " not this file."]


def files():
    out = {}
    for tag, (description, reason, first, second, terminal, message) in ERRORS.items():
        name = f"{PREFIX}_{tag}"
        lines = design([first, second])
        marked = "    " + second
        # The error is at the input terminal of the second declaration.
        top = len(header(name, description, "elaboration", ["", ""]))
        line = top + lines.index(marked) + 1
        column = marked.index(terminal) + 1
        extra = [f":should_fail_because: {reason}",
                 f":expected_error: {line}:{column}: error: {message}"]
        out[name + ".sv"] = "\n".join(header(name, description, "elaboration", extra)
                                      + lines) + "\n"
    for tag, (description, paths, warns) in LEGAL.items():
        name = f"{PREFIX}_{tag}"
        lines = design(paths)
        extra = [f":expected_stdout: @{name}.expected", f":expected_stderr: @{name}.stderr"]
        out[name + ".sv"] = "\n".join(header(name, description, "simulation", extra)
                                      + lines) + "\n"
        out[name + ".expected"] = "q=5 y=1\n"
        stderr = ""
        if warns:
            # slang reports the second declaration at its input terminal.
            marked = "    " + paths[1]
            line = len(header(name, description, "simulation", extra)) + lines.index(marked) + 1
            stderr = f"{name}.sv:{line}:{marked.index('a =>') + 1}: warning: {DUPLICATE}\n"
        out[name + ".stderr"] = stderr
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
