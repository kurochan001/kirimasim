#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generate config resets of all parameters against defparams (33.4.3, #188).

33.4.3 says that "use #()" sets every parameter of the instances it
selects back to its default, and that a parameter override from a
configuration takes precedence over a defparam statement for the same
parameter at the same level of hierarchy; a defparam of a deeper instance
still works (Example 8). slang ee345d42 let the defparams win over
"use #()" (it handled "use #(.N())" as the standard says); the pinned
slang patch for #188 makes "use #()" an override of each parameter.

Axes: an instance clause and a cell clause; the parameter a defparam sets
(a parameter of the port list, a parameter of the port list that the
instance also assigns with "#( )", a parameter of a module body, and a
parameter of a deeper instance); where the defparam stands (the parent of
the instance, or its grandparent). One design holds every target, and
each test prints all of them, so the instances a rule does not select show
that their defparams still work. Legal neighbours, the same with or
without the patch: "use #(.N())" and "use #(.N(2))" on a parameter that a
defparam sets. Illegal neighbour: a defparam of a localparam (23.10.1).

The expected values below follow from 33.4.3 and 23.10 (a defparam takes
precedence over the instance's own assignment), independently of SIR.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "hier"
PREFIX = "config_reset_defparam_"
VERSION = 1

DESIGN = """module sub #(parameter int P = 4) ();
endmodule
module leaf #(parameter int N = 1) ();
  localparam int L = N * 10;
  sub s ();
endmodule
module body;
  parameter int Q = 3;
endmodule
module mid;
  leaf t ();
endmodule
module top;
  leaf a ();
  leaf #(.N(4)) b ();
  body e ();
  mid m ();
  defparam a.N = 9;
  defparam a.s.P = 5;
  defparam b.N = 8;
  defparam e.Q = 6;
  defparam m.t.N = 7;
  initial $display("a.N=%0d a.L=%0d a.s.P=%0d b.N=%0d b.L=%0d e.Q=%0d m.t.N=%0d",
                   a.N, a.L, a.s.P, b.N, b.L, e.Q, m.t.N);
endmodule"""
# Each parameter: its default, and its value set by the defparams above.
PARAMETERS = {"a.N": (1, 9), "a.s.P": (4, 5), "b.N": (1, 8), "e.Q": (3, 6), "m.t.N": (1, 7)}
# The instance of each parameter, and the cell of that instance.
OWNER = {"a.N": ("a", "leaf"), "a.s.P": ("a.s", "sub"), "b.N": ("b", "leaf"),
         "e.Q": ("e", "body"), "m.t.N": ("m.t", "leaf")}
# tag, description, rule, assignment of the use clause ("" for #()), the
# instances it selects
CASES = [
    ("instance_port_parameter", "a parameter of the port list that a defparam in the parent sets",
     "instance top.a", "", ("a",)),
    ("instance_assigned_parameter",
     "a parameter that the instance assigns and a defparam in the parent sets",
     "instance top.b", "", ("b",)),
    ("instance_body_parameter", "a parameter of a module body that a defparam in the parent sets",
     "instance top.e", "", ("e",)),
    ("instance_grandparent", "a parameter that a defparam in the grandparent sets",
     "instance top.m.t", "", ("m.t",)),
    ("instance_deeper", "a parameter of a deeper instance that a defparam in its grandparent sets",
     "instance top.a.s", "", ("a.s",)),
    ("cell_leaf", "every instance of a cell whose parameters defparams set",
     "cell leaf", "", ("a", "b", "m.t")),
    ("cell_body", "a cell whose body parameter a defparam sets", "cell body", "", ("e",)),
    ("cell_sub", "a cell instantiated below the instance a defparam names", "cell sub", "",
     ("a.s",)),
    ("instance_one_default", "one parameter set back to its default with #(.N())",
     "instance top.a", ".N()", ("a",)),
    ("instance_one_value", "one parameter set to a value with #(.N(2))", "instance top.a",
     ".N(2)", ("a",)),
]


def result(assignment, selected):
    """The value of each parameter under the use clause (33.4.3)."""
    values = {}
    for param, (default, defparam) in PARAMETERS.items():
        instance = OWNER[param][0]
        name = param.rsplit(".", 1)[1]
        value = defparam
        if instance in selected:
            if assignment == "":
                value = default  # #(): every parameter back to its default
            elif assignment == f".{name}()":
                value = default
            elif assignment.startswith(f".{name}("):
                value = int(assignment[len(name) + 2:-1])
        values[param] = value
    return (f"a.N={values['a.N']} a.L={values['a.N'] * 10} a.s.P={values['a.s.P']} "
            f"b.N={values['b.N']} b.L={values['b.N'] * 10} e.Q={values['e.Q']} "
            f"m.t.N={values['m.t.N']}")


def header(name, description, lrm, kind):
    return ["/*", f":name: {name}", f":description: {description} (#188)",
            ":tags: hierarchy configurations parameters defparam", f":type: {kind}",
            f":lrm: 1800-2023 {lrm}", ":oracle: spec", ":spec_check: ai", ":fourstate: no",
            ":nondeterministic: no", ":issue: 188",
            f":generator: gen_config_reset_defparam_matrix.py@{VERSION}", ":top_module: cfg"]


def config(rule, assignment):
    return ["config cfg;", "  design work.top;", f"  {rule} use #({assignment});", "endconfig"]


def files():
    out = {}
    comment = "// Generated by tools/gen_config_reset_defparam_matrix.py; edit the generator."
    for tag, description, rule, assignment, selected in CASES:
        name = PREFIX + tag
        clause = "33.4.1.3" if rule.startswith("instance") else "33.4.1.4"
        form = "use #()" if assignment == "" else f"use #({assignment})"
        lines = header(name, f"{form} on {description}", f"{clause} 33.4.1.6 33.4.3 23.10 23.10.1",
                       "simulation")
        lines += [f":expected_stdout: @{name}.expected", f":expected_stderr: @{name}.stderr",
                  "*/", comment, DESIGN] + config(rule, assignment)
        out[name + ".sv"] = "\n".join(lines) + "\n"
        out[name + ".expected"] = result(assignment, selected) + "\n"
        out[name + ".stderr"] = ""
    name = PREFIX + "illegal_localparam"
    why = "a defparam names a localparam of the instance that use #() selects"
    lines = header(name, f"illegal: {why}", "33.4.1.3 33.4.3 23.10.1", "elaboration")
    lines += [f":should_fail_because: {why}", ":expected_error: {where}", "*/", comment,
              DESIGN.replace("  defparam a.N = 9;\n", "  defparam a.N = 9;\n  defparam a.L = 5;\n")]
    lines += config("instance top.a", "")
    text = "\n".join(lines) + "\n"
    rows = text.splitlines()
    # The error stands at the name the defparam sets.
    line = rows.index("  defparam a.L = 5;") + 1
    message = "'L' is a localparam and so cannot be the target of a defparam"
    out[name + ".sv"] = text.replace("{where}", f"{line}:12: error: {message}")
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
                print(f"{name}: run tools/gen_config_reset_defparam_matrix.py", file=sys.stderr)
                bad = True
        else:
            path.write_text(text, encoding="utf-8")
    return int(bad)


if __name__ == "__main__":
    sys.exit(main())
