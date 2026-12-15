#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generate config use clauses that set parameters without "#( )" (33.4.1, 33.4.3, #174).

The use clause of 33.4.1 gives named parameter assignments with no "#( )"
around them, alone, after a cell or after lib.cell, with an optional
":config" suffix. slang ee345d42 accepted only the "#( )" form of the
examples of 33.4.3; the pinned slang patch for #174 parses the grammar's form.

Axes: an instance clause for one instance that has its own parameter
assignments, and a cell clause for every instance of the cell; the form of
the use clause (assignments alone, after the cell, after lib.cell naming
another module, with the list on the following lines, after lib.cell with
":config" naming a config whose design is the cell); one or two
assignments; a value, and empty parentheses that set the parameter back
to the default of the module bound (33.4.3). Legal neighbour: the "#( )"
form of the examples. Illegal neighbours, rejected with or without the
patch: an ordered value after a named one and an ordered value in "#( )"
(33.4.3 allows only named assignments), and ":config" with no cell to
apply it to (33.4.1.6).

A config override takes precedence over the instance's own assignments,
and an override with empty parentheses gives the module's default
(33.4.3, Examples 3 to 7). The expected values below follow from these
rules, independently of SIR.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "hier"
PREFIX = "config_use_named_parameters_"
VERSION = 1

MODULES = {"leaf": {"N": 2, "M": 3}, "other": {"N": 20, "M": 30}}
# The instances of top: name, module, own assignments.
INSTANCES = [("u", "leaf", {}), ("w", "leaf", {"N": 9, "M": 8})]
# The clause of each rule kind, and the instances it selects.
RULES = {"instance": ("instance top.w", ("w",)), "cell": ("cell leaf", ("u", "w"))}
# tag, description, use clause lines, the module bound (None: unchanged),
# assignments (None: back to the module's default), whether config sub is used
FORMS = [
    ("alone", "one assignment alone", ["use .N(7)"], None, {"N": 7}, False),
    ("alone_two", "two assignments alone", ["use .N(7), .M(6)"], None, {"N": 7, "M": 6}, False),
    ("alone_default", "empty parentheses alone", ["use .N()"], None, {"N": None}, False),
    ("alone_mixed", "a default and a value alone", ["use .N(), .M(6)"], None,
     {"N": None, "M": 6}, False),
    ("cell", "one assignment after the cell", ["use leaf .N(7)"], "leaf", {"N": 7}, False),
    ("cell_two", "two assignments after the cell", ["use leaf .N(7), .M(6)"], "leaf",
     {"N": 7, "M": 6}, False),
    ("cell_other", "empty parentheses after another cell", ["use other .M()"], "other",
     {"M": None}, False),
    ("library_cell", "one assignment after lib.cell naming another module",
     ["use work.other .N(5)"], "other", {"N": 5}, False),
    ("library_cell_lines", "assignments on the lines after lib.cell",
     ["use work.other", "    .N(5),", "    .M(4)"], "other", {"N": 5, "M": 4}, False),
    ("config", "an assignment after lib.cell with :config", ["use work.sub .M(12) : config"],
     "leaf", {"M": 12}, True),
    ("hash", "the #( ) form of the examples of 33.4.3", ["use #(.N(4))"], None, {"N": 4}, False),
]
# tag, description, use clause, token at the error, message
ERRORS = [
    ("ordered_after_named", "an ordered value after a named assignment", "use .N(7), 5", "5",
     "mixing ordered and named parameter assignments is not allowed"),
    ("ordered_hash", "an ordered value in #( )", "use #(5)", "5",
     "parameter assignments in configurations must use explicit name notation, not "
     "positional notation"),
    ("config_without_cell", ":config with no cell to apply it to", "use .N(7) : config", "config",
     "cannot use 'config' without also specifying a target name"),
]

DESIGN = """module leaf #(parameter int N = 2, parameter int M = 3) ();
  localparam string KIND = "leaf";
endmodule
module other #(parameter int N = 20, parameter int M = 30) ();
  localparam string KIND = "other";
endmodule
module top;
  leaf u ();
  leaf #(.N(9), .M(8)) w ();
  initial $display("u=%s N=%0d M=%0d w=%s N=%0d M=%0d", u.KIND, u.N, u.M, w.KIND, w.N, w.M);
endmodule"""
SUB = """config sub;
  design work.leaf;
endconfig"""


def result(rule, bound, assignments):
    """Each instance's module and parameters under the rule (33.4.3)."""
    out = []
    for name, module, own in INSTANCES:
        if name in RULES[rule][1]:
            module = bound or module
            values = {**MODULES[module], **own}
            for param, value in assignments.items():
                values[param] = MODULES[module][param] if value is None else value
        else:
            values = {**MODULES[module], **own}
        out.append(f"{name}={module} N={values['N']} M={values['M']}")
    return " ".join(out)


def header(name, description, lrm, kind):
    return ["/*", f":name: {name}", f":description: {description} (#174)",
            ":tags: hierarchy configurations parameters", f":type: {kind}",
            f":lrm: 1800-2023 {lrm}", ":oracle: spec", ":spec_check: ai", ":fourstate: no",
            ":nondeterministic: no", ":issue: 174",
            f":generator: gen_config_use_named_parameters_matrix.py@{VERSION}",
            ":top_module: cfg"]


def config(rule, use):
    lines = ["config cfg;", "  design work.top;", f"  {RULES[rule][0]} {use[0]}"]
    lines += [f"  {line}" for line in use[1:]]
    lines[-1] += ";"
    return lines + ["endconfig"]


def files():
    out = {}
    comment = "// Generated by tools/gen_config_use_named_parameters_matrix.py; edit the generator."
    for rule, (clause, _) in RULES.items():
        lrm = "33.4.1 33.4.1.3" if rule == "instance" else "33.4.1 33.4.1.4"
        for tag, description, use, bound, assignments, sub in FORMS:
            name = f"{PREFIX}{rule}_{tag}"
            numbers = f"{lrm} 33.4.1.6" + (" 33.4.2" if sub else "") + " 33.4.3"
            lines = header(name, f"{description} in the use clause of {clause}", numbers,
                           "simulation")
            lines += [f":expected_stdout: @{name}.expected", f":expected_stderr: @{name}.stderr",
                      "*/", comment, DESIGN] + ([SUB] if sub else []) + config(rule, use)
            out[name + ".sv"] = "\n".join(lines) + "\n"
            out[name + ".expected"] = result(rule, bound, assignments) + "\n"
            out[name + ".stderr"] = ""
    for tag, description, use, token, message in ERRORS:
        name = f"{PREFIX}illegal_{tag}"
        lines = header(name, f"illegal: {description} in a use clause",
                       "33.4.1 33.4.1.3 33.4.1.6 33.4.3", "elaboration")
        lines += [f":should_fail_because: {description} in a use clause",
                  ":expected_error: {where}", "*/", comment, DESIGN] + config("instance", [use])
        text = "\n".join(lines) + "\n"
        # The error stands at the token in the instance clause.
        rows = text.splitlines()
        line = next(i for i, row in enumerate(rows) if row.startswith("  instance "))
        where = f"{line + 1}:{rows[line].rindex(token) + 1}: error: {message}"
        out[name + ".sv"] = text.replace("{where}", where)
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
                print(f"{name}: run tools/gen_config_use_named_parameters_matrix.py",
                      file=sys.stderr)
                bad = True
        else:
            path.write_text(text, encoding="utf-8")
    return int(bad)


if __name__ == "__main__":
    sys.exit(main())
