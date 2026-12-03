#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of the process class (P5.1:
docs/notes/p5-process-class-proposal.md; TEST_SUITE.md, "Mechanism matrix").

  tools/gen_process_class_matrix.py           # writes the files
  tools/gen_process_class_matrix.py --check   # exit 1 if a file differs

The rules (1800-2023 9.7, 18.13.3, 18.13.4; SCHEDULER_SPEC.md 10.6):
self() gives the handle of the process that runs, the same one each time;
status() is RUNNING for the caller itself, WAITING for a process that has
not ended, FINISHED after its end and KILLED after kill() or disable;
kill() ends the process and its descendants before it returns, at once
for the caller itself; await() waits until the process ends and returns
at once for an ended one; set_randstate() of what get_randstate() gave
repeats the numbers $urandom draws after it, and srandom() with one seed
repeats them too.

The axes: the target (a fork branch of an initial procedure, a branch
forked inside such a branch, another initial procedure) x the scenario.
The controller waits #1 before it acts, so the target has taken its
handle. All are simulation tests in tests/suite/proc/ whose output
follows from the rules.

Final procedures in modules, instances, generate blocks and programs share
one process (9.2.3). Check its handle, status and generator across bodies.

kirimasim's own rules (UNSPECIFIED_BEHAVIOR I9 and I10: self() outside a
process is null; the random state is 16 lowercase hexadecimal digits,
and another string warns and changes nothing) are checked in
tests/cli/process_class/ by tests/cli/run_process_class_tests.py.
"""

import argparse
import itertools
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "proc"
CLI = ROOT / "tests" / "cli" / "process_class"
PREFIX = "process_class_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

TARGETS = ("fork", "nested", "initial")

# Each scenario: the target's body (after it takes its handle `t`), the
# controller's body (after #1), and the lines printed.
SCENARIOS = {
    "self": ("q = process::self(); "
             "$display(\"same %0d running %0d\", q == t, t.status() == process::RUNNING); #5;",
             "$display(\"seen %s\", t.status().name());",
             ["same 1 running 1", "seen WAITING"]),
    "finish": ("#3;",
               "$display(\"before %s\", t.status().name()); #5; "
               "$display(\"after %s\", t.status().name());",
               ["before WAITING", "after FINISHED"]),
    "kill_waiting": ("#5; $display(\"not printed\");",
                     "t.kill(); $display(\"killed %s at %0t\", t.status().name(), $time); #10;",
                     ["killed KILLED at 1"]),
    "kill_descendants": ("fork begin c = process::self(); #5 $display(\"child not printed\"); end "
                         "join_none #5 $display(\"not printed\");",
                         "t.kill(); $display(\"%s %s\", t.status().name(), c.status().name()); "
                         "#10;",
                         ["KILLED KILLED"]),
    "kill_self": ("#2; t.kill(); $display(\"not printed\");",
                  "#5; $display(\"self %s\", t.status().name());",
                  ["self KILLED"]),
    # Another process disables the block that is the target's whole body,
    # which ends the target by disable (9.6.2); {path} names that block.
    "disable": ("#5; $display(\"not printed\");",
                "disable {path}; #1; $display(\"disabled %s\", t.status().name()); #10;",
                ["disabled KILLED"]),
    "await_later": ("#4;",
                    "t.await(); $display(\"awaited %s at %0t\", t.status().name(), $time);",
                    ["awaited FINISHED at 4"]),
    "await_ended": ("",
                    "#3; t.await(); $display(\"at once %0t %s\", $time, t.status().name());",
                    ["at once 4 FINISHED"]),
    # The target draws at even times and the controller acts at odd times,
    # so no two of them meet in one time slot.
    "randstate": ("#2; a1 = $urandom; a2 = $urandom; #2; b1 = $urandom; b2 = $urandom; "
                  "$display(\"repeat %0d %0d\", a1 == b1, a2 == b2); #2; a1 = $urandom; "
                  "#2; b1 = $urandom; $display(\"srandom %0d\", a1 == b1);",
                  "s = t.get_randstate(); #2; t.set_randstate(s); #2; t.srandom(9); #2; "
                  "t.srandom(9); #5;",
                  ["repeat 1 1", "srandom 1"]),
}


def source(target, scenario):
    tbody, cbody, out = SCENARIOS[scenario]
    lines = ["module top;", "  process t, c, q;", "  string s;", "  int a1, a2, b1, b2;"]
    take = "t = process::self();"
    path = {"initial": "top.blk_holder", "fork": "top.ctl.blk_holder",
            "nested": "top.ctl.outer.blk_holder"}[target]
    cbody = cbody.replace("{path}", path)
    if target == "initial":
        lines.append(f"  initial begin : blk_holder {take} {tbody} end")
        lines.append(f"  initial begin #1; {cbody} end")
    else:
        branch = f"begin : blk_holder {take} {tbody} end"
        if target == "nested":
            branch = f"begin : outer fork {branch} join_none #20; end"
        lines.append(f"  initial begin : ctl fork {branch} join_none #1; {cbody} end")
    lines.append("endmodule")
    return lines, out


def cli_files():
    designs = {
        "self_static": (["module top;", "  process p = process::self();",
                         "  initial $display(\"null %0d\", p == null);", "endmodule"],
                        ["null 1"], []),
        "randstate_format": (["module top;", "  string s; int ok; process p;", "  initial begin",
                              "    p = process::self();",
                              "    s = p.get_randstate(); ok = s.len() == 16;",
                              "    for (int i = 0; i < s.len(); i++)",
                              "      ok &= (s[i] inside {[\"0\":\"9\"], [\"a\":\"f\"]});",
                              "    $display(\"format %0d\", ok);",
                              "    p.set_randstate(\"not a state\");",
                              "    $display(\"same %0d\", p.get_randstate() == s);", "  end",
                              "endmodule"],
                             ["format 1", "same 1"],
                             [{"line": 9, "column": 5,
                               "message": "set_randstate of a string get_randstate did not give; "
                                          "the state is unchanged"}]),
    }
    out, expected = {}, {}
    for name, (lines, stdout, warnings) in designs.items():
        text = ["// kirimasim's rules for the process class (UNSPECIFIED_BEHAVIOR I9, I10).",
                "// Generated by tools/gen_process_class_matrix.py; change the generator, not "
                "this file."] + lines
        for w in warnings:
            w["line"] += 2
        out[f"{name}.sv"] = "\n".join(text) + "\n"
        expected[name] = {"stdout": stdout, "warnings": warnings}
    out["expected.json"] = json.dumps(
        {"generator": f"gen_process_class_matrix.py@{VERSION}", "cells": expected}, indent=1,
        sort_keys=True) + "\n"
    return out


def final_files():
    """All final bodies execute as function calls from one process (9.2.3)."""
    out = {}
    for place, check in itertools.product(("module", "instance", "generate", "program"),
                                          ("identity", "state", "draw")):
        name = f"{PREFIX}final_{place}_{check}"
        # The first body sets up the check and the second observes it, in
        # whichever order the implementation chooses to run the bodies.
        code = {
            "identity": [
                "process current = process::self();",
                "if (visits == 0) saved = current;",
                'else $display("ok %0d", saved != null && saved == current &&',
                "               current != initial_process && saved.status() == process::RUNNING);",
            ],
            "state": [
                "process current = process::self();",
                "if (visits == 0) begin",
                "  saved = current; saved.srandom(12); first = $urandom();",
                "  saved_state = saved.get_randstate();",
                "end else begin",
                "  bit same = current.get_randstate() == saved_state;",
                "  saved.srandom(12);",
                '  $display("ok %0d", same && first == $urandom());',
                "end",
            ],
            "draw": [
                "int unsigned continued, ignored, replay;",
                "if (visits == 0) ignored = $urandom(12);",
                "else begin",
                "  continued = $urandom(); ignored = $urandom(12); replay = $urandom();",
                '  $display("ok %0d", continued == replay);',
                "end",
            ],
        }[check]
        lines = ["package state_pkg;", "  process saved, initial_process;", "  int visits;",
                 "  int unsigned first;", "  string saved_state;",
                 "  function automatic void visit();"]
        lines += ["    " + line for line in code] + ["    visits++;", "  endfunction", "endpackage"]
        body = "final state_pkg::visit();"
        initial = "initial state_pkg::initial_process = process::self();"
        if place == "module":
            lines += ["module top;", "  " + initial, "  " + body, "  " + body, "endmodule"]
        elif place == "instance":
            lines += [f"module leaf; {body} endmodule", "module top;", "  " + initial,
                      "  leaf a(); leaf b();", "endmodule"]
        elif place == "generate":
            lines += ["module top;", "  " + initial, "  for (genvar i=0; i<2; i++) begin : g",
                      "    " + body, "  end", "endmodule"]
        else:
            lines += [f"program worker; {body} endprogram", "module top;", "  " + initial,
                      "  worker u();", "  " + body, "endmodule"]
        header = ["/*", f":name: {name}",
                  f":description: the final caller shares its {check} across {place} bodies",
                  ":tags: proc process", ":type: simulation", ":lrm: 1800-2023 9.2.3 9.7 18.13",
                  ":oracle: spec", ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
                  f":generator: gen_process_class_matrix.py@{VERSION}", ":issue: 159",
                  ":top_module: top", f":expected_stdout: @{name}.expected", "*/"]
        out[f"{name}.sv"] = "\n".join(header + lines) + "\n"
        out[f"{name}.expected"] = "ok 1\n"
    return out


def files():
    out = final_files()
    for target, scenario in itertools.product(TARGETS, SCENARIOS):
        name = f"{PREFIX}{scenario}_{target}"
        lines, expected = source(target, scenario)
        where = {"fork": "a fork branch", "nested": "a branch forked inside a branch",
                 "initial": "another initial procedure"}[target]
        header = ["/*", f":name: {name}",
                  f":description: the process class ({scenario.replace('_', ' ')}) on {where}",
                  ":tags: proc process", ":type: simulation",
                  ":lrm: 1800-2023 9.6 9.7 18.13", ":oracle: spec", ":spec_check: ai",
                  ":fourstate: no", ":nondeterministic: no",
                  f":generator: gen_process_class_matrix.py@{VERSION}", ":top_module: top",
                  f":expected_stdout: @{name}.expected", "*/",
                  "// Generated by tools/gen_process_class_matrix.py; change the generator, "
                  "not this file."]
        out[f"{name}.sv"] = "\n".join(header + lines) + "\n"
        out[f"{name}.expected"] = "\n".join(expected) + "\n"
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    stale = []
    for directory, wanted, prefix in ((OUT, files(), PREFIX), (CLI, cli_files(), "")):
        present = {p.name for p in directory.glob(prefix + "*")} if directory.exists() else set()
        for name, text in wanted.items():
            path = directory / name
            if not path.exists() or path.read_text() != text:
                stale.append(path)
                if not args.check:
                    directory.mkdir(parents=True, exist_ok=True)
                    path.write_text(text)
        for name in sorted(present - set(wanted)):
            stale.append(directory / name)
            if not args.check:
                (directory / name).unlink()
    if args.check and stale:
        for path in stale:
            print(f"out of date: {path.relative_to(ROOT)}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
