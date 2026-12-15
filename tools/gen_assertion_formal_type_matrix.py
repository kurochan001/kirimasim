#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generate typed formals of sequences and properties of illegal types (16.8.1, #195).

16.8.1 says that a typed formal argument of a sequence shall be of type
sequence or of a type that 16.6 allows, and 16.12.18 says the same of a
property, which may also take property; 16.8.2 asks it of local variable
formals. 16.6 allows types cast compatible with an integral type, which a
chandle, a class handle and a virtual interface are not. slang ee345d42
checked a formal's type only when an instance used it; the pinned slang
patch for #195 checks the declaration itself.

Axes: the declaration (sequence, property); the type (chandle, a class, a
typedef of a class, a virtual interface); the formal (typed, local input,
taking the type of the formal before it); the place (a module, a package,
an interface, a generate block) and whether an assertion instantiates the
declaration. A checker is left out: the simulator does not support checker
instances in modules yet. The legal neighbours run: formals of the
types bit, a logic vector, int and untyped, of the type sequence with an
event formal for the clock, and of the types property and sequence; one
more test only elaborates formals of the types real, byte and an enum. The
expected values below follow from the standard.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "proc"
PREFIX = "assertion_formal_type"
GENERATOR = "gen_assertion_formal_type_matrix.py"
VERSION = 1
MESSAGE = ("expression of type {} is not valid in concurrent assertions; type must be cast"
           " compatible with an integral type")
CLASS = "class item_c; int v; endclass"
SIGNALS = "  logic clk = 1'b0, a = 1'b1, b = 1'b1;"

# tag: (description, reason, design lines, marked line, formal at the error, printed type)
ERRORS = {
    "sequence_chandle": (
        "a sequence of a module has a formal of type chandle",
        "the formal h of the sequence s is a chandle",
        ["module top;", SIGNALS,
         "  sequence s(chandle h); a ##1 b; endsequence",
         "endmodule"],
        "  sequence s(chandle h); a ##1 b; endsequence", "h)", "'chandle'"),
    "property_class": (
        "a property of a module has a formal of a class type",
        "the formal h of the property p is a class handle",
        [CLASS, "module top;", SIGNALS,
         "  property p(item_c h); @(posedge clk) a; endproperty",
         "endmodule"],
        "  property p(item_c h); @(posedge clk) a; endproperty", "h)", "'item_c'"),
    "sequence_class_typedef": (
        "a sequence of a module has a formal of a typedef of a class",
        "the formal h of the sequence s is a class handle through a typedef",
        [CLASS, "module top;", SIGNALS,
         "  typedef item_c alias_t;",
         "  sequence s(alias_t h); a; endsequence",
         "endmodule"],
        "  sequence s(alias_t h); a; endsequence", "h)", "'alias_t' (aka 'item_c')"),
    "property_virtual_interface": (
        "a property of a module has a formal of a virtual interface type",
        "the formal vi of the property p is a virtual interface",
        ["interface item_if; logic x; endinterface", "module top;", SIGNALS,
         "  property p(virtual item_if vi); @(posedge clk) a; endproperty",
         "endmodule"],
        "  property p(virtual item_if vi); @(posedge clk) a; endproperty", "vi)",
        "'virtual interface item_if'"),
    "sequence_local_class": (
        "a sequence of a module has a local input formal of a class type",
        "the local formal h of the sequence s is a class handle",
        [CLASS, "module top;", SIGNALS,
         "  sequence s(local input item_c h); a; endsequence",
         "endmodule"],
        "  sequence s(local input item_c h); a; endsequence", "h)", "'item_c'"),
    "sequence_inherited_chandle": (
        "a sequence formal takes the type chandle of the formal before it",
        "the formal g of the sequence s takes the type chandle from h",
        ["module top;", SIGNALS,
         "  sequence s(chandle h, g); a; endsequence",
         "endmodule"],
        "  sequence s(chandle h, g); a; endsequence", "g)", "'chandle'"),
    "package_sequence": (
        "a sequence of a package has a formal of type chandle",
        "the formal h of the sequence s of the package is a chandle",
        ["package checks_p;",
         "  sequence s(chandle h, bit x); x; endsequence",
         "endpackage",
         "module top;",
         "  initial $display(\"top\");",
         "endmodule"],
        "  sequence s(chandle h, bit x); x; endsequence", "h,", "'chandle'"),
    "interface_property": (
        "a property of an interface has a formal of a class type",
        "the formal h of the property p of the interface is a class handle",
        [CLASS,
         "interface checks_if(input logic clk);",
         "  logic a = 1'b1;",
         "  property p(item_c h); @(posedge clk) a; endproperty",
         "endinterface",
         "module top;",
         "  logic clk = 1'b0;",
         "  checks_if i(clk);",
         "endmodule"],
        "  property p(item_c h); @(posedge clk) a; endproperty", "h)", "'item_c'"),
    "generate_property": (
        "a property of a generate block has a formal of type chandle",
        "the formal h of the property p of the generate block is a chandle",
        ["module top;", SIGNALS,
         "  if (1) begin : g",
         "    property p(chandle h); @(posedge clk) a; endproperty",
         "  end",
         "endmodule"],
        "    property p(chandle h); @(posedge clk) a; endproperty", "h)", "'chandle'"),
    "property_instantiated": (
        "an assertion instantiates a property with a formal of a class type",
        "the formal h of the property p is a class handle",
        [CLASS, "module top;", SIGNALS,
         "  item_c obj;",
         "  property p(item_c h); @(posedge clk) a; endproperty",
         "  a1: assert property (p(obj));",
         "endmodule"],
        "  property p(item_c h); @(posedge clk) a; endproperty", "h)", "'item_c'"),
}

STIMULUS = ["  always #5 clk = ~clk;",
            "  initial begin",
            "    #12 e = 1'b1;",
            "    #10 e = 1'b0; b = 1'b1; v = 4'd3;",
            "    #10 b = 1'b0; v = 4'd0;",
            "    #30 $finish;",
            "  end"]
RUN_SIGNALS = ["`timescale 1ns/1ns", "module top;",
               "  logic clk = 1'b0, e = 1'b0, b = 1'b0;", "  logic [3:0] v = 4'd0;"]

# tag: (description, type, design lines, expected stdout lines). e is high at
# the rising edge of 15, b and v == 3 at the rising edge of 25.
LEGAL = {
    "data_types": (
        "a sequence with formals of the types bit, logic [3:0], int and untyped is covered",
        "simulation",
        RUN_SIGNALS + [
         "  sequence s(bit en, logic [3:0] val, int k, untyped u);",
         "    en ##1 (val == k) ##0 u;",
         "  endsequence",
         '  c1: cover property (@(posedge clk) s(e, v, 3, b)) $display("%0t typed", $time);']
        + STIMULUS + ["endmodule"],
        ["25 typed"]),
    "sequence_and_event": (
        "a sequence with a formal of type sequence and an event formal for its clock is covered",
        "simulation",
        RUN_SIGNALS + [
         "  sequence s(sequence q, event ev);",
         "    @(ev) q;",
         "  endsequence",
         '  c1: cover property (s(e ##1 b, posedge clk)) $display("%0t sequence", $time);']
        + STIMULUS + ["endmodule"],
        ["25 sequence"]),
    "property_and_sequence": (
        "a property with formals of the types property and sequence is covered",
        "simulation",
        RUN_SIGNALS + [
         "  property p(property r, sequence q);",
         "    @(posedge clk) q #=# r;",
         "  endproperty",
         '  c1: cover property (p(b, e)) $display("%0t property", $time);']
        + STIMULUS + ["endmodule"],
        ["25 property"]),
    "elaborated_types": (
        "a sequence and a property with formals of the types real, byte and an enum elaborate",
        "elaboration",
        ["module top;", SIGNALS,
         "  typedef enum logic [1:0] { IDLE, BUSY } state_t;",
         "  sequence s(real r, byte n, state_t st); (r > 0.5) ##1 (n == 8'd3) ##0 (st == BUSY);",
         "  endsequence",
         "  property p(real r, byte n, state_t st); @(posedge clk) s(r, n, st); endproperty",
         "endmodule"],
        None),
}


def header(name, description, kind, extra):
    lines = ["/*", f":name: {name}", f":description: {description} (16.8.1)",
             ":tags: proc assert", f":type: {kind}", ":lrm: 1800-2023 16.8.1 16.8.2 16.12.18",
             ":oracle: spec", ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
             ":issue: 195", f":generator: {GENERATOR}@{VERSION}", ":top_module: top"]
    return lines + extra + ["*/", f"// Generated by tools/{GENERATOR}; change the generator,"
                            " not this file."]


def files():
    out = {}
    for tag, (description, reason, design, marked, formal, printed) in ERRORS.items():
        name = f"{PREFIX}_{tag}"
        # The error is at the name of the formal.
        top = len(header(name, description, "elaboration", ["", ""]))
        line = top + design.index(marked) + 1
        column = marked.index(formal) + 1
        extra = [f":should_fail_because: {reason}",
                 f":expected_error: {line}:{column}: error: {MESSAGE.format(printed)}"]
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
