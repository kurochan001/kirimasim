#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generate event formals used outside event expressions (16.8.1, #195).

16.8.1 b) says that each reference to a formal argument of type event of a
sequence shall be in a place where an event expression may be written, and
16.12.18 applies the rule to properties. slang ee345d42 reported such a
reference only when an assertion instantiated the declaration; the pinned
slang patch for #195 reports it in the declaration itself.

Axes: the place of the reference (a Boolean of a sequence, the antecedent
and the consequent of an implication, the triggered method, a disable iff
condition); the declaration (sequence, property); the container (a module,
a package, an interface, a generate block). An instantiated declaration
was reported before and stays an error. The legal neighbours run the
formal as the clock of a sequence and of a property with the actual
posedge clk. Three more only elaborate, as the simulator does not run them
yet: the actuals negedge clk and a named event, and a sequence that passes
its event formal on to the event formal of another sequence. The expected
values below follow from the standard.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "proc"
PREFIX = "assertion_event_formal"
GENERATOR = "gen_assertion_event_formal_matrix.py"
VERSION = 1
MESSAGE = "argument of type 'event' can only be used in places where event expressions are allowed"
SIGNALS = "  logic clk = 1'b0, a = 1'b1, b = 1'b1;"

# tag: (description, reason, design lines, marked line, reference at the error)
ERRORS = {
    "sequence_boolean": (
        "a sequence uses its event formal as a Boolean",
        "the event formal ev is a Boolean of the sequence s",
        ["module top;", SIGNALS,
         "  sequence s(event ev); a ##1 ev; endsequence",
         "endmodule"],
        "  sequence s(event ev); a ##1 ev; endsequence", "ev;"),
    "property_antecedent": (
        "a property uses its event formal as the antecedent of an implication",
        "the event formal ev is the antecedent of the property p",
        ["module top;", SIGNALS,
         "  property p(event ev); @(posedge clk) ev |-> b; endproperty",
         "endmodule"],
        "  property p(event ev); @(posedge clk) ev |-> b; endproperty", "ev |->"),
    "sequence_triggered": (
        "a sequence calls the triggered method of its event formal",
        "the event formal ev is the operand of triggered in the sequence s",
        ["module top;", SIGNALS,
         "  sequence s(event ev); @(posedge clk) a ##1 ev.triggered; endsequence",
         "endmodule"],
        "  sequence s(event ev); @(posedge clk) a ##1 ev.triggered; endsequence",
        "ev.triggered"),
    "property_disable_iff": (
        "a property uses its event formal as its disable iff condition",
        "the event formal ev is the disable iff condition of the property p",
        ["module top;", SIGNALS,
         "  property p(event ev); @(posedge clk) disable iff (ev) a; endproperty",
         "endmodule"],
        "  property p(event ev); @(posedge clk) disable iff (ev) a; endproperty", "ev) a"),
    "package_sequence": (
        "a sequence of a package uses its event formal as a Boolean",
        "the event formal ev is a Boolean of the sequence s of the package",
        ["package checks_p;",
         "  sequence s(event ev, bit x); x ##1 ev; endsequence",
         "endpackage",
         "module top;",
         '  initial $display("top");',
         "endmodule"],
        "  sequence s(event ev, bit x); x ##1 ev; endsequence", "ev;"),
    "interface_consequent": (
        "a property of an interface uses its event formal as the consequent of an implication",
        "the event formal ev is the consequent of the property p of the interface",
        ["interface checks_if(input logic clk);",
         "  logic a = 1'b1;",
         "  property p(event ev); @(posedge clk) a |-> ev; endproperty",
         "endinterface",
         "module top;",
         "  logic clk = 1'b0;",
         "  checks_if i(clk);",
         "endmodule"],
        "  property p(event ev); @(posedge clk) a |-> ev; endproperty", "ev;"),
    "generate_sequence": (
        "a sequence of a generate block uses its event formal as a Boolean",
        "the event formal ev is a Boolean of the sequence s of the generate block",
        ["module top;", SIGNALS,
         "  if (1) begin : g",
         "    sequence s(event ev); a ##1 ev; endsequence",
         "  end",
         "endmodule"],
        "    sequence s(event ev); a ##1 ev; endsequence", "ev;"),
    "instantiated_boolean": (
        "a covered sequence uses its event formal as a Boolean, which stays an error",
        "the event formal ev is a Boolean of the sequence s, which c1 instantiates",
        ["module top;", SIGNALS,
         "  sequence s(event ev); @(posedge clk) a ##1 ev; endsequence",
         "  c1: cover property (s(posedge clk));",
         "endmodule"],
        "  sequence s(event ev); @(posedge clk) a ##1 ev; endsequence", "ev;"),
}

# a is high at the edges of 15 and 20, b at those of 25 and 30.
STIMULUS = ["  always #5 clk = ~clk;",
            "  initial begin",
            "    #12 a = 1'b1;",
            "    #10 a = 1'b0; b = 1'b1;",
            "    #10 b = 1'b0;",
            "    #30 $finish;",
            "  end"]
RUN_SIGNALS = ["`timescale 1ns/1ns", "module top;", "  logic clk = 1'b0, a = 1'b0, b = 1'b0;"]
SEQUENCE = ["  sequence s(event ev);", "    @(ev) a ##1 b;", "  endsequence"]

# tag: (description, type, design lines, expected stdout lines)
LEGAL = {
    "posedge_clock": (
        "a covered sequence uses its event formal as its clock, with posedge clk",
        "simulation",
        RUN_SIGNALS + SEQUENCE
        + ['  c1: cover property (s(posedge clk)) $display("%0t cover", $time);']
        + STIMULUS + ["endmodule"],
        ["25 cover"]),
    "negedge_clock": (
        "a covered sequence uses its event formal as its clock, with negedge clk",
        "elaboration",
        RUN_SIGNALS + SEQUENCE
        + ['  c1: cover property (s(negedge clk)) $display("%0t cover", $time);']
        + STIMULUS + ["endmodule"],
        None),
    "named_event_clock": (
        "a covered sequence uses its event formal as its clock, with a named event",
        "elaboration",
        RUN_SIGNALS + ["  event tick;", "  always @(posedge clk) -> tick;"] + SEQUENCE
        + ['  c1: cover property (s(tick)) $display("%0t cover", $time);']
        + STIMULUS + ["endmodule"],
        None),
    "property_clock": (
        "a covered property uses its event formal as its clock",
        "simulation",
        RUN_SIGNALS + ["  property p(event ev);", "    @(ev) a ##1 b;", "  endproperty",
                       '  c1: cover property (p(posedge clk)) $display("%0t property", $time);']
        + STIMULUS + ["endmodule"],
        ["25 property"]),
    "forwarded_clock": (
        "a sequence passes its event formal on to the event formal of another sequence",
        "elaboration",
        ["module top;", SIGNALS,
         "  sequence s_ev(event ev); @(ev) a ##1 b; endsequence",
         "  sequence s_fwd(event ev); s_ev(ev); endsequence",
         "  c1: cover property (s_fwd(posedge clk));",
         "endmodule"],
        None),
}


def header(name, description, kind, extra):
    lines = ["/*", f":name: {name}", f":description: {description} (16.8.1)",
             ":tags: proc assert", f":type: {kind}", ":lrm: 1800-2023 16.8.1 16.12.18",
             ":oracle: spec", ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
             ":issue: 195", f":generator: {GENERATOR}@{VERSION}", ":top_module: top"]
    return lines + extra + ["*/", f"// Generated by tools/{GENERATOR}; change the generator,"
                            " not this file."]


def files():
    out = {}
    for tag, (description, reason, design, marked, reference) in ERRORS.items():
        name = f"{PREFIX}_{tag}"
        # The error is at the reference to the event formal.
        top = len(header(name, description, "elaboration", ["", ""]))
        line = top + design.index(marked) + 1
        column = marked.index(reference) + 1
        extra = [f":should_fail_because: {reason}",
                 f":expected_error: {line}:{column}: error: {MESSAGE}"]
        out[name + ".sv"] = "\n".join(header(name, description, "elaboration", extra)
                                      + design) + "\n"
    for tag, (description, kind, design, stdout) in LEGAL.items():
        name = f"{PREFIX}_legal_{tag}"
        extra = []
        if stdout is not None:
            extra = [f":expected_stdout: @{name}.expected", f":expected_stderr: @{name}.stderr"]
            out[name + ".expected"] = "\n".join(stdout) + "\n"
            out[name + ".stderr"] = ""
        out[name + ".sv"] = "\n".join(header(name, description, kind, extra) + design) + "\n"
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
