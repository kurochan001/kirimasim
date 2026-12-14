#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Evaluation errors in constraints (IEEE 1800-2023 18.5.7.1, 18.5.12;
RANDOMIZE_SPEC.md and SCHEDULER_SPEC.md 16.2, approved 2026-12-15, #211,
#212; TEST_SUITE.md).

  tools/gen_constraint_evaluation_error_matrix.py           # writes the files
  tools/gen_constraint_evaluation_error_matrix.py --check   # exit 1 if a file differs

The rule: an index out of range or a read through a null handle in a
constraint that no guard removes, and a guard that evaluates to an error,
fail the call. kirimasim reports the error in one line at the call as
$error is, the call returns 0 and changes no variable, and the run goes on.
--fail-on-error then ends the run with code 1; --randomize-fail=error ends
it at the call with code 2, the line naming kirima-randomize-failed.

The matrix: the cause (a loop index past the end of a random array, an
index of the state past the end of an array of the state, a read through a
null handle of the state, an implication's guard reading through the null
handle, an implication's guard reading past the array of the state, an
if-else's guard reading through the null handle) x the call (a class
constraint block with randomize(), randomize() with {...}, std::randomize()
with {...}; not the loop index, as std::randomize() of an unpacked array is
not supported yet) x the place (a module's initial procedure, an automatic task, a
method of the randomized class, a fork branch), with no option; and each
cause and call once more in the initial procedure under --fail-on-error and
under --randomize-fail=error. Each design sets the random variables first,
then prints the call's result and the variables after it, then "done".
The expected output is written from the rule. All are simulation tests in
tests/suite/proc/.
"""
import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "proc"
PREFIX = "constraint_evaluation_error_"
# The version of the rules below (TEST_SUITE.md, :generator:).
VERSION = 1
# The constraint, and the message of the error (with "{call}" for the
# name of the call when the message names it). An element of an array of
# the randomized object is selected where the constraint is bound, and the
# message names the index; an element of other state is taken when the
# call starts, through the checks of its receivers and indices.
ELEMENT = "a constraint selects an element at index {index}, outside its array (18.5.7.1)"
CHECKED = "a constraint reads through a null class handle or an invalid index"
GUARD = "{call} cannot evaluate a constraint guard"
CAUSES = {
    "loop_index": ("foreach (a[i]) a[i + 1] == 8'd4;", ELEMENT),
    "state_index": ("v == s[k];", ELEMENT),
    "null_state": ("v == n.x;", CHECKED),
    "guard_null": ("(n.x == 0) -> v == 8'd7;", GUARD),
    "guard_index": ("(s[k] == 0) -> v == 8'd7;", GUARD),
    "if_else_null": ("if (n.x == 0) v == 8'd7; else v == 8'd3;", GUARD),
}
CALLS = ("class", "inline", "std")
PLACES = ("initial", "task", "method", "fork")
OPTIONS = {"none": ("", 0), "fail_on_error": ("--fail-on-error", 1),
           "randomize_fail": ("--randomize-fail=error", 2)}


def call_text(cause, call):
    """The call, and the variables it may change."""
    constraint = CAUSES[cause][0]
    random = "a" if cause == "loop_index" else "v"
    if call == "class":
        return "randomize()", random
    if call == "inline":
        return f"randomize() with {{ {constraint} }}", random
    return f"std::randomize({random}) with {{ {constraint} }}", random


def design(name, cause, call, place, option):
    constraint, message = CAUSES[cause]
    text, _ = call_text(cause, call)
    # The receiver: this inside the class's method, o elsewhere; and the
    # variables std::randomize() changes: the method's class's or the
    # module's.
    inside = place == "method"
    receiver = "" if inside or call == "std" else "o."
    shown = "" if inside or call == "std" else "o."
    body = [f"r = {receiver}{text};",
            f'$display("r=%0d v=%0d a=%0d,%0d", r, {shown}v, {shown}a[0], {shown}a[1]);']
    state = ["  class data;", "    int x;", "  endclass"]
    members = ["    rand bit [7:0] v = 9;", "    rand bit [7:0] a[2] = '{1, 2};",
               "    data n;", "    bit [7:0] s[2];", "    int k = 5;"]
    if call == "std":
        members = [m.replace("rand ", "") for m in members]
    lines = ["module top;", "  int r = -1;"] + state + ["  class obj;"] + members
    if call == "class":
        lines.append(f"    constraint c {{ {constraint} }}")
    if inside:
        lines += ["    function void run();"] + ["      " + b for b in body] + ["    endfunction"]
    lines += ["  endclass", "  obj o = new;"]
    if call == "std" and not inside:
        lines += ["  bit [7:0] v = 9;", "  bit [7:0] a[2] = '{1, 2};", "  data n;",
                  "  bit [7:0] s[2];", "  int k = 5;"]
    if place == "task":
        lines += ["  task automatic run();"] + ["    " + b for b in body] + ["  endtask"]
    lines.append("  initial begin")
    if place == "initial":
        lines += ["    " + b for b in body]
    elif place == "fork":
        lines += ["    fork", "      begin"] + ["        " + b for b in body] + ["      end",
                                                                             "    join"]
    elif place == "method":
        lines.append("    o.run();")
    else:
        lines.append("    run();")
    lines += ['    $display("done");', "  end", "endmodule"]
    flag, code = OPTIONS[option]
    head = ["/*", f":name: {name}",
            ":description: an evaluation error in a constraint fails the call with an error, "
            "the call returns 0 and changes no variable, and the run goes on "
            "(RANDOMIZE_SPEC.md, SCHEDULER_SPEC.md 16.2).",
            ":tags: proc class random", ":type: simulation",
            ":lrm: 1800-2023 18.5.7.1 18.5.12 18.6.3 18.12", ":oracle: spec",
            ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
            f":generator: gen_constraint_evaluation_error_matrix.py@{VERSION}",
            ":issue: 211 212", ":top_module: top", f":expected_stdout: @{name}.expected",
            f":expected_stderr: @{name}.stderr"]
    if flag:
        head.append(f":args: {flag}")
    if code:
        head.append(f":expected_exit: {code}")
    head += ["*/", "// Generated by tools/gen_constraint_evaluation_error_matrix.py; change the "
             "generator, not this file."]
    number = len(head) + 1 + next(i for i, x in enumerate(lines) if "randomize(" in x)
    called = "std::randomize()" if call == "std" else "randomize()"
    if message == ELEMENT and cause == "state_index" and call == "std":
        message = CHECKED  # The module's array, state of the call.
    message = message.format(call=called, index=2 if cause == "loop_index" else 5)
    if option == "randomize_fail":
        stdout = ""
        message += " [kirima-randomize-failed]"
    else:
        stdout = "r=0 v=9 a=1,2\ndone\n"
    stderr = f"{name}.sv:{number}: error: {message} [top @ 0ns]\n"
    return {f"{name}.sv": "\n".join(head + lines) + "\n", f"{name}.expected": stdout,
            f"{name}.stderr": stderr}


def files():
    out = {}
    for cause in CAUSES:
        for call in CALLS:
            if cause == "loop_index" and call == "std":
                continue  # std::randomize() of an unpacked array is not supported yet.
            for place in PLACES:
                out.update(design(f"{PREFIX}{cause}_{call}_{place}", cause, call, place, "none"))
            for option in ("fail_on_error", "randomize_fail"):
                out.update(design(f"{PREFIX}{cause}_{call}_{option}", cause, call, "initial",
                                  option))
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    wanted = files()
    present = {p.name for p in OUT.glob(PREFIX + "*")}
    stale = []
    for name, text in wanted.items():
        path = OUT / name
        if not path.exists() or path.read_text() != text:
            stale.append(path)
            if not args.check:
                path.write_text(text)
    for name in sorted(present - set(wanted)):
        stale.append(OUT / name)
        if not args.check:
            (OUT / name).unlink()
    if args.check and stale:
        for path in stale:
            print(f"out of date: {path.relative_to(ROOT)}", file=sys.stderr)
        return 1
    designs = sum(1 for name in wanted if name.endswith(".sv"))
    print(f"constraint evaluation error matrix: {designs} designs")
    return 0


if __name__ == "__main__":
    sys.exit(main())
