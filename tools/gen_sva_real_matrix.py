#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of real types in assertions (ASSERTION_COVERAGE_SPEC.md,
"Sampled operands" and "Local variables"; TEST_SUITE.md, "Mechanism matrix").

  tools/gen_sva_real_matrix.py           # writes the files
  tools/gen_sva_real_matrix.py --check   # exit 1 if a file differs

The rules (1800-2023 16.5.1, 16.6, 16.8.2, 16.9.3, 16.10, 16.14.6.1): the
operands of a property may be real, realtime or shortreal, and are sampled as
the integral ones are; so may its local variables, of which each attempt has
its own, and the values that an assertion in a procedure keeps.

The axes, for local_*: the type x how the value comes into the attempt (an
item in a property and in a sequence, a declaration assignment, a local input
and a local output argument, an operator assignment, an increment, an
automatic variable and a const cast in a procedure, an item whose value a call
reads). Every such design asks whether two periods of an irregular clock take
20 ns, so that two attempts always run at one time. For operand_*: the type x
the place of the operand (a variable, an element, a member, the time) and who
reads it (operators, the sampled value functions, functions of the design and
of 20.8, `disable iff`, a procedure). The clock that samples the operand also
changes it, so a value read too late gives other counts. All are simulation
tests in tests/suite/proc/.
"""

import argparse
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "proc"
PREFIX = "sva_real_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

TYPES = ("real", "realtime", "shortreal")
EDGES = (10, 20, 30, 40.5, 50.5, 60.5, 70.25, 80.25)
WANTED = "inside {[19.9:20.1]}"

# name: (declarations, the directive with its actions, what it is). T is the
# type and ACTIONS stands for the counting.
FORMS = {
    "property": (
        "property p; T t; (1, t = $realtime) |=> ##1 ($realtime - t) " + WANTED + "; endproperty",
        "assert property (@(posedge clk) p) ACTIONS", "an item of a property"),
    "sequence": (
        "sequence s; T t; (1, t = $realtime) ##2 ($realtime - t) " + WANTED + "; endsequence",
        "assert property (@(posedge clk) s) ACTIONS", "an item of a sequence"),
    "declaration": (
        "property p; T t = $realtime; ##2 ($realtime - t) " + WANTED + "; endproperty",
        "assert property (@(posedge clk) p) ACTIONS", "a declaration assignment"),
    "input": (
        "sequence s(local input T t); ##2 ($realtime - t) " + WANTED + "; endsequence",
        "assert property (@(posedge clk) s($realtime)) ACTIONS", "a local input argument"),
    "output": (
        "sequence take(local output T o); (1, o = $realtime); endsequence\n"
        "  property p; T t; take(t) |=> ##1 ($realtime - t) " + WANTED + "; endproperty",
        "assert property (@(posedge clk) p) ACTIONS", "a local output argument"),
    "operator": (
        "property p; T t; (1, t = $realtime) ##1 (1, t += 0.25, t *= 2.0) ##0\n"
        "             (1, t /= 2.0) ##1 ($realtime - t) inside {[19.65:19.85]}; endproperty",
        "assert property (@(posedge clk) p) ACTIONS", "operator assignments"),
    "increment": (
        "property p; T t; (1, t = $realtime) ##1 (1, t++, ++t) ##0 (1, t--) ##1\n"
        "             ($realtime - t) inside {[18.9:19.1]}; endproperty",
        "assert property (@(posedge clk) p) ACTIONS", "increments and a decrement"),
    "automatic": (
        "always @(posedge clk) begin automatic T t = $realtime;\n"
        "    assert property (@(posedge clk) ##2 ($realtime - t) " + WANTED + ") ACTIONS\n  end",
        "", "an automatic variable that an assertion in a procedure keeps"),
    "constant": (
        "T t;\n  always @(posedge clk) begin t = $realtime;\n"
        "    assert property (@(posedge clk) ##2 ($realtime - const'(t)) " + WANTED +
        ") ACTIONS\n  end",
        "", "a const cast in a procedure"),
    "call": (
        "function automatic void note(T now, T then); $display(\"%0.2f %0.2f\", now, then);\n"
        "  endfunction\n"
        "  sequence s; T t, u; (1, t = $realtime, u = t) ##1 (1, u = u + $realtime) ##1\n"
        "             (($realtime - t) " + WANTED + ", note(t, u)); endsequence",
        "assert property (@(posedge clk) s) ACTIONS", "a call that reads two of them"),
}


# name: (declarations, the changes at the clock, the property and whether it
# holds at the edge k for the value v = 2.5 + k / 2, what it is). T is the type.
VALUE = "T v = 2.5;"
STEP = "v = v + 0.5;"
OPERANDS = {
    "variable": (VALUE, STEP, "v >= 3.0 && v < 5.0", lambda k, v: 3 <= v < 5, "a variable"),
    "element": ("T v[2:0] = '{2.5, 7.5, 0.25};", "v[2] = v[2] + 0.5;", "v[k % 4] < 4.0",
                lambda k, v: [True, False, v < 4, True][k % 4], "an element at a run-time index"),
    "member": ("struct {bit f; T v = 2.5; T w[2];} s;", "s.v = s.v + 0.5; s.w[1] = s.v;",
               "s.v != 3.5 && s.w[1] < 4.5", lambda k, v: v != 3.5 and v < 4.5,
               "members of a structure"),
    "net": ("nettype T analog;\n  analog n;\n  T v = 2.5;\n  assign n = v;", STEP,
            "n > 3.0 ##0 n < 5.5", lambda k, v: 3 < v < 5.5, "a net of a user-defined nettype"),
    "time": ("", "", "T'($realtime) > 25ns && $realtime < 65.0", lambda k, v: 2 <= k < 6,
             "the time of the step"),
    "past": (VALUE, STEP, "$past(v) < 4.0 || $past(v, 2) > 4.5",
             lambda k, v: max(v - .5, 2.5) < 4 or v - 1 > 4.5, "past values"),
    "stable": (VALUE, "if (k % 3 == 0) " + STEP, "$stable(v)", lambda k, v: k % 3 != 1,
               "an unchanged value"),
    "changed": (VALUE, "if (k % 3 == 0) " + STEP, "$changed(v)", lambda k, v: k % 3 == 1,
                "a changed value"),
    "sampled": (VALUE, STEP, "$sampled(v) > 3.5", lambda k, v: v > 3.5, "a sampled value"),
    "function": (VALUE + "\n  function automatic T twice(T x, int n);\n    T y; y = x;\n"
                 "    for (int i = 1; i < n; i++) y += x;\n    return y;\n  endfunction", STEP,
                 "twice(v, 2) > 7.0 && twice(twice(v, 1), 3) < 16.0",
                 lambda k, v: 7 < 2 * v and 3 * v < 16, "a function of the design"),
    "static": (VALUE + "\n  function T half(input T x);\n    half = x / 2.0;\n  endfunction", STEP,
               "half(v) == 2.0 || half(v) >= 2.5", lambda k, v: v == 4 or v >= 5,
               "a static function that keeps nothing"),
    "math": (VALUE, STEP, "$sqrt(v * v) + $floor(v) > 7.0 && $pow(v, 2.0) < 30.0",
             lambda k, v: v + int(v) > 7 and v * v < 30, "functions of 20.8"),
    "convert": (VALUE, STEP, "$rtoi(v) % 2 == 0 && $itor($rtoi(v)) == v ||\n"
                "                    $bitstoreal($realtobits(v)) == 5.5 && int'(v) == 6",
                lambda k, v: v in (4, 5.5, 6), "conversions"),
    "operators": (VALUE, STEP, "v inside {[2.75:3.25], 4.5} || -v == -2.5 ||\n"
                  "                    (k > 6 ? v : 1.0) > 5.75", lambda k, v: v in (2.5, 3, 4.5, 6),
                  "operators"),
    "logic": (VALUE, STEP, "!(v - 3.0) || v - 4.0 && v > 4.25", lambda k, v: v == 3 or v > 4.25,
              "truth values"),
    # What disables a property is read as it is now, after the step (16.12).
    "disable": (VALUE, STEP, "disable iff (v > 4.2) k >= 0", lambda k, v: v + .5 <= 4.2,
                "the condition that disables"),
    # A procedure asks for samples too; its last clock event is past.
    "procedure": (VALUE + "\n  always @(posedge clk) #1\n"
                  "    if ($past(v, 1, , @(posedge clk)) == v - 0.5 && $sampled(v) == v) followed++;",
                  STEP, "v > 4.75", lambda k, v: v > 4.75, "one that a procedure reads"),
}
# How often a cover property or a procedure counts where no sequence does.
FOLLOWED = {"disable": 0, "procedure": 8}


def header(name, description, clauses):
    return ["/*", f":name: {name}", f":description: {description}", ":tags: proc assertion",
            ":type: simulation", f":lrm: 1800-2023 {clauses}", ":oracle: spec", ":spec_check: ai",
            ":fourstate: no", ":nondeterministic: no", ":issue: 465",
            f":generator: gen_sva_real_matrix.py@{VERSION}", ":top_module: top",
            f":expected_stdout: @{name}.expected", "*/",
            "// Generated by tools/gen_sva_real_matrix.py; change the generator, not this file."]


def typed(kind, text):
    """T is the type, which is a word of its own."""
    return re.sub(r"\bT\b", kind, text)


def operand(kind, form):
    declared, step, reads, holds, what = OPERANDS[form]
    name = f"{PREFIX}operand_{kind}_{form}"
    out = header(name, f"a sampled operand of type {kind}: {what}", "16.5.1 16.6 16.9.3 20.5 20.8")
    out += ["`timescale 1ns/10ps", "module top;", "  bit clk;",
            "  int k, passes, failures, followed;"]
    if declared:
        out += ("  " + typed(kind, declared)).split("\n")
    reads = typed(kind, reads)
    out += [f"  assert property (@(posedge clk) {reads})", "    passes++; else failures++;"]
    if form not in FOLLOWED:
        out += [f"  cover property (@(posedge clk) ({reads}) ##1 1) followed++;"]
    out += ["  always @(posedge clk) begin", f"    {step}" if step else "", "    k++;", "  end",
            "  initial begin", "    repeat (8) begin #5 clk = 0; #5 clk = 1; end",
            '    #2 $display("passes=%0d failures=%0d followed=%0d", passes, failures, followed);',
            "    $finish(0);", "  end", "endmodule", ""]
    truth = [bool(holds(k, 2.5 + k / 2)) for k in range(8)]
    failures = 0 if form == "disable" else truth.count(False)
    followed = FOLLOWED.get(form, truth[:-1].count(True))
    expected = f"passes={truth.count(True)} failures={failures} followed={followed}\n"
    return name, "\n".join(line for line in out if line) + "\n", expected


def matrix(kind, form):
    declared, directive, what = FORMS[form]
    name = f"{PREFIX}local_{kind}_{form}"
    actions = "passes++; else failures++;"
    out = [*header(name, f"a local value of type {kind}: {what}", "16.6 16.8.2 16.10 16.14.6.1"),
           "`timescale 1ns/10ps", "module top;", "  bit clk;", "  int passes, failures;"]
    text = typed(kind, declared + ("\n  " + directive if directive else ""))
    out += ("  " + text.replace("ACTIONS", actions)).split("\n")
    out += ["  initial begin"]
    before = 0
    for edge in EDGES:
        out.append(f"    #{edge - before - 2:g} clk = 0; #2 clk = 1;")
        before = edge
    out += ['    #1 $display("passes=%0d failures=%0d", passes, failures);', "    $finish(0);",
            "  end", "endmodule", ""]
    expected = []
    passes = 0
    for first, second, third in zip(EDGES, EDGES[1:], EDGES[2:]):
        good = 19.9 <= third - first <= 20.1
        passes += good
        if form == "call" and good:
            expected.append(f"{first:.2f} {first + second:.2f}")
    expected.append(f"passes={passes} failures={len(EDGES) - 2 - passes}")
    return name, "\n".join(out), "\n".join(expected) + "\n"


def files():
    made = {}
    for kind in TYPES:
        for name, text, expected in (*(matrix(kind, form) for form in FORMS),
                                     *(operand(kind, form) for form in OPERANDS)):
            made[name + ".sv"] = text
            made[name + ".expected"] = expected
    return made


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true", help="compare, and write nothing")
    check = parser.parse_args().check
    made = files()
    present = {path.name for path in OUT.glob(PREFIX + "*")}
    wrong = sorted(present - set(made)) + sorted(
        name for name, text in made.items()
        if name not in present or (OUT / name).read_text(encoding="utf-8") != text)
    if check:
        for name in wrong:
            print(f"differs: tests/suite/proc/{name}")
        return 1 if wrong else 0
    for name in present - set(made):
        (OUT / name).unlink()
    for name, text in made.items():
        (OUT / name).write_text(text, encoding="utf-8")
    print(f"{len(made)} files, {len(wrong)} changed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
