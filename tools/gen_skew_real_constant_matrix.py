#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generate clocking skews that are real numbers without a unit (14.3, #195).

14.3 says that a clocking skew is a time literal or a constant expression
that evaluates to a non-negative integer. slang ee345d42 reported negative
skews (invalid-clocking-delay, which kirimasim makes an error, CLI.md 2.1)
but accepted a real number such as #1.5; the pinned slang patch for #195
reports a real value that is not a whole number unless it is written as a
time literal.

Axes: the skew (input, output, default input, default output); the spelling
(a real literal, a parenthesized division of a time literal, a real
localparam, a shortreal cast); the container (a module, an interface, a
default clocking block). The legal neighbours run and read a clocking input
and drive a clocking output: a time literal with a fraction, default skews
written as time literals, an integer localparam, and a time literal in an
interface. Skews of other legal forms are in gen_standard_diagnostic_matrix.py.
The expected values below follow from the standard.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "cb"
PREFIX = "skew_real_constant"
GENERATOR = "gen_skew_real_constant_matrix.py"
VERSION = 1
MESSAGE = ("clocking skew must be a time literal or a constant expression that evaluates to a"
           " non-negative integer [-Winvalid-clocking-delay]")


def module(items, clocking="clocking cb @(posedge clk);", drives=True):
    """A module whose clocking block holds the items. x is 1 long before any
    sample, and the output y is driven early, so no skew changes the result."""
    body = ["  initial begin", "    x = 1'b1;", "    @(cb);"]
    if drives:
        body += ["    cb.y <= 1'b1;"]
    body += ["    repeat (2) @(cb);",
             '    #1 $display("x=%b y=%b", cb.x, y);' if drives else
             '    #1 $display("x=%b", cb.x);',
             "    $finish;", "  end"]
    return (["`timescale 1ns/1ps", "module top;", "  logic clk = 1'b0, x = 1'b0, y = 1'b0;",
             "  always #5 clk = ~clk;", "  " + clocking]
            + ["    " + item for item in items] + ["  endclocking"] + body + ["endmodule"])


def interface(skew):
    return ["`timescale 1ns/1ps",
            "interface sync_if(input logic clk);",
            "  logic x = 1'b0;",
            "  clocking cb @(posedge clk);",
            f"    input {skew} x;",
            "  endclocking",
            "endinterface",
            "module top;",
            "  logic clk = 1'b0;",
            "  sync_if i(clk);",
            "  always #5 clk = ~clk;",
            "  initial begin",
            "    i.x = 1'b1;",
            "    repeat (3) @(i.cb);",
            '    #1 $display("x=%b", i.cb.x);',
            "    $finish;",
            "  end",
            "endmodule"]


# tag: (description, reason, design lines, marked line)
ERRORS = {
    "input_literal": (
        "an input skew of a module's clocking block is the real literal 1.5",
        "the input skew 1.5 is neither a time literal nor an integer",
        module(["input #1.5 x;", "output y;"]), "    input #1.5 x;"),
    "default_input": (
        "the default input skew of a module's clocking block is the real literal 0.5",
        "the default input skew 0.5 is neither a time literal nor an integer",
        module(["default input #0.5;", "input x;", "output y;"]), "    default input #0.5;"),
    "default_output": (
        "the default output skew of a module's clocking block is the real literal 1.5",
        "the default output skew 1.5 is neither a time literal nor an integer",
        module(["default output #1.5;", "input x;", "output y;"]),
        "    default output #1.5;"),
    "output_division": (
        "an output skew of a module's clocking block is a time literal divided by 2",
        "the output skew 1ns/2 is an expression of the real value 0.5, not a time literal",
        module(["input x;", "output #(1ns/2) y;"]), "    output #(1ns/2) y;"),
    "real_localparam": (
        "an input skew of a module's clocking block is a real localparam of 1.5",
        "the input skew P is the real value 1.5, neither a time literal nor an integer",
        module(["input #P x;", "output y;"])[:3] + ["  localparam real P = 1.5;"]
        + module(["input #P x;", "output y;"])[3:], "    input #P x;"),
    "shortreal_cast": (
        "an input skew of a module's clocking block is a shortreal cast of 2.5",
        "the input skew is the shortreal value 2.5, neither a time literal nor an integer",
        module(["input #(shortreal'(2.5)) x;", "output y;"]),
        "    input #(shortreal'(2.5)) x;"),
    "default_clocking": (
        "an input skew of a default clocking block is the real literal 2.5",
        "the input skew 2.5 is neither a time literal nor an integer",
        module(["input #2.5 x;", "output y;"], clocking="default clocking cb @(posedge clk);"),
        "    input #2.5 x;"),
    "interface_input": (
        "an input skew of an interface's clocking block is the real literal 0.25",
        "the input skew 0.25 is neither a time literal nor an integer",
        interface("#0.25"), "    input #0.25 x;"),
}

# tag: (description, design lines, expected stdout lines)
LEGAL = {
    "time_literal": (
        "an input skew of a module's clocking block is the time literal 1.5ns",
        module(["input #1.5ns x;", "output y;"]), ["x=1 y=1"]),
    "default_time_literals": (
        "the default skews of a module's clocking block are the time literals 500ps and 1ns",
        module(["default input #500ps output #1ns;", "input x;", "output y;"]), ["x=1 y=1"]),
    "integer_localparam": (
        "the skews of a module's clocking block are an integer localparam and 0",
        module(["input #S x;", "output #0 y;"])[:3] + ["  localparam int S = 2;"]
        + module(["input #S x;", "output #0 y;"])[3:], ["x=1 y=1"]),
    "interface_time_literal": (
        "an input skew of an interface's clocking block is the time literal 250ps",
        interface("#250ps"), ["x=1"]),
}


def header(name, description, kind, extra):
    lines = ["/*", f":name: {name}", f":description: {description} (14.3)",
             ":tags: cb", f":type: {kind}", ":lrm: 1800-2023 14.3",
             ":oracle: spec", ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
             ":issue: 195", f":generator: {GENERATOR}@{VERSION}", ":top_module: top"]
    return lines + extra + ["*/", f"// Generated by tools/{GENERATOR}; change the generator,"
                            " not this file."]


def files():
    out = {}
    for tag, (description, reason, design, marked) in ERRORS.items():
        name = f"{PREFIX}_{tag}"
        # The error is at the # of the skew.
        top = len(header(name, description, "elaboration", ["", ""]))
        line = top + design.index(marked) + 1
        column = marked.index("#") + 1
        extra = [f":should_fail_because: {reason}",
                 f":expected_error: {line}:{column}: error: {MESSAGE}"]
        out[name + ".sv"] = "\n".join(header(name, description, "elaboration", extra)
                                      + design) + "\n"
    for tag, (description, design, stdout) in LEGAL.items():
        name = f"{PREFIX}_legal_{tag}"
        extra = [f":expected_stdout: @{name}.expected", f":expected_stderr: @{name}.stderr"]
        out[name + ".sv"] = "\n".join(header(name, description, "simulation", extra)
                                      + design) + "\n"
        out[name + ".expected"] = "\n".join(stdout) + "\n"
        out[name + ".stderr"] = ""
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
