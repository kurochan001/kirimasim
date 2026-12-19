#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Generate Kill of reports that are queued in the same time slot (20.11).

20.11: Kill aborts the checking of the assertions that it names and drops their
queued reports, and Off stops new checks but lets what is queued go on. A
deferred assertion queues its report until Observed or Postponed (16.4.1), and
a unique, unique0 or priority construct queues its violation until Observed
(12.4.2.1). The control matrix (gen_assertion_control_matrix.py) calls its
tasks between the slots of the checks, where no report waits, so it cannot see
this rule.

Axes: the report (the fail and the pass action of assert #0, assume #0 and
assert final, the action of cover #0, a violation of unique if, unique case,
unique0 if, priority if and priority case) and the call that comes after it in
its time slot (Kill on its scope from the same process, from another process, on
every scope, and with the types that include it; then what must not drop it: Off
on its scope, Kill on another scope, Kill with other types only, no call).
$assertkill is Kill with the types 15, the assertions, so it leaves a violation
report alone. Each report has an instance of its own, so a call on a scope names
one of them.
"""
import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "tests/suite/proc"
PREFIX = "assertion_kill_queued_"
VERSION = 1

# kind: (description, assertion type of 20.11, statement, violation text or None).
# {N} is the number of the instance.
SHOW = '$display("report %0d", N);'
KINDS = {
    "assert_fail": ("the fail action of assert #0", 4, f"assert #0 (no) else {SHOW}", None),
    "assert_pass": ("the pass action of assert #0", 4, f"assert #0 (yes) {SHOW}", None),
    "assume_fail": ("the fail action of assume #0", 4, f"assume #0 (no) else {SHOW}", None),
    "assume_pass": ("the pass action of assume #0", 4, f"assume #0 (yes) {SHOW}", None),
    "cover": ("the action of cover #0", 4, f"cover #0 (yes) {SHOW}", None),
    "final_fail": ("the fail action of assert final", 8, f"assert final (no) else {SHOW}", None),
    "final_pass": ("the pass action of assert final", 8, f"assert final (yes) {SHOW}", None),
    "unique_if": ("a violation of unique if", 32, "unique if (yes) begin end else if (also) begin end",
                  "unique if"),
    "unique_case": ("a violation of unique case", 32,
                    "unique case (1'b1) yes: ; also: ; endcase", "unique case"),
    "unique0_if": ("a violation of unique0 if", 64, "unique0 if (yes) begin end else if (also) begin end",
                   "unique0 if"),
    "priority_if": ("a violation of priority if", 128, "priority if (no) begin end", "priority if"),
    "priority_case": ("a violation of priority case", 128, "priority case (1'b1) no: ; endcase",
                      "priority case"),
}


def calls(kind):
    """What follows report N: (from the same process, the call, whether the report stays)."""
    mine = KINDS[kind][1]
    others = 255 & ~mine
    return {
        1: (True, "$assertcontrol(5, 255, 7, 0, top.u1);", False),
        2: (False, "$assertcontrol(5, 255, 7, 0, top.u2);", False),
        3: (False, "$assertcontrol(5);", False),
        4: (False, f"$assertcontrol(5, {mine});", False),
        5: (True, "$assertcontrol(4, 255, 7, 0, top.u5);", True),
        6: (False, "$assertcontrol(4, 255, 7, 0, top.u6);", True),
        7: (False, "$assertcontrol(5, 255, 7, 0, top.u1);", True),
        8: (False, f"$assertcontrol(5, {others});", True),
        9: (False, "", True),
        10: (False, "$assertkill;", mine > 15),
    }


def files():
    out = {}
    for kind, (text, _, statement, violation) in KINDS.items():
        name = PREFIX + kind
        table = calls(kind)
        rows = ["module site #(parameter int N = 0);", "  logic yes = 1'b1, also = 1'b1, no = 1'b0;",
                "  initial begin", "    #(10 * N);", f"    {statement}"]
        for n, (same, call, _) in table.items():
            if same:
                rows.append(f"    if (N == {n}) {call}")
        rows += ["  end", "endmodule", "module top;"]
        rows += [f"  site #(.N({n})) u{n} ();" for n in table]
        rows += ["  // The #0 puts each call after the report, in the same time slot.", "  initial begin"]
        for n, (same, call, _) in table.items():
            # Every site is on again before its check.
            rows.append(f"    #5 $assertcontrol(3); #5 #0 {call}" if call and not same
                        else "    #5 $assertcontrol(3); #5;")
        rows += ['    #5 $display("end");', "  end", "endmodule"]
        header = ["/*", f":name: {name}",
                  f":description: Kill in the time slot of a report drops it when it is {text}",
                  ":tags: proc assertion", ":type: simulation",
                  ":lrm: 1800-2023 20.11 16.4.1 12.4.2.1", ":oracle: spec", ":spec_check: ai",
                  ":fourstate: no", ":nondeterministic: no",
                  f":generator: gen_assertion_kill_queued_matrix.py@{VERSION}", ":top_module: top",
                  f":expected_stdout: @{name}.expected", f":expected_stderr: @{name}.stderr", "*/",
                  "// Generated by tools/gen_assertion_kill_queued_matrix.py; edit the generator."]
        source = header + rows
        line = next(i for i, row in enumerate(source, 1) if row == f"    {statement}")
        kept = [n for n, (_, _, stays) in table.items() if stays]
        out[name + ".sv"] = "\n".join(source) + "\n"
        out[name + ".expected"] = "".join(f"report {n}\n" for n in kept if violation is None) + "end\n"
        why = ("more than one condition is true" if kind.startswith("unique") else
               "no condition is true")
        if kind == "unique_case":
            why = "more than one item matches"
        if kind == "priority_case":
            why = "no item matches"
        out[name + ".stderr"] = "" if violation is None else "".join(
            f"{name}.sv:{line}: warning: {violation} violation: {why} [top.u{n} @ {10 * n}ns]\n"
            for n in kept)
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
                print(f"{name}: run tools/gen_assertion_kill_queued_matrix.py", file=sys.stderr)
                bad = True
        else:
            path.write_text(text, encoding="utf-8")
    return int(bad)


if __name__ == "__main__":
    sys.exit(main())
