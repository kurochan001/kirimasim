#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Generate the matrix of the statements that wait for a property or a
sequence (IEEE 1800-2023 9.4.2.4, 9.4.3, 16.13.6 and 16.17; P16 M3,
docs/notes/p16-m3-procedural-assertions-proposal.md) in tests/suite/proc/.

  tools/gen_expect_matrix.py           # writes the files
  tools/gen_expect_matrix.py --check   # exit 1 if a file differs

`sva_expect_*`: one process runs an `expect` again and again. Its attempt
begins at the first clock event after the statement is reached, so an `expect`
reached in the time step of a clock event does not begin there. The statement
after it, and its action, run in the time step in which the attempt ends. The control tasks that turn
assertions off or end their attempts do not reach it.

`sva_sequence_event_*`: a process waits for each end point of a sequence, by
an event control, by a `wait` for `triggered`, or in a program that reads
`triggered` at each clock event, after the Observed region.

A step of the trace sets the data, then gives the clock event, each at a time
of its own. What a property gives comes from tools/sva_oracle.py.
"""
import argparse
import random
import sys
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import sva_oracle  # noqa: E402

OUT = Path(__file__).resolve().parents[1] / "tests/suite/proc"
PREFIXES = ("sva_expect_", "sva_sequence_event_")
VERSION = 1
STEPS = 60

PROPERTIES = {
    "bool": ("{a}", "(weak (b 0))"),
    "delay": ("{a} ##1 {b}", "(weak (delay 1 1 (b 0) (b 1)))"),
    "range": ("##[1:3] {b}", "(weak (delay 1 1 (rep 1 3 true) (b 1)))"),
    "implies": ("{a} |=> {b}", "(novl (b 0) (weak (b 1)))"),
    "not": ("not ({a} ##1 {b})", "(not (weak (delay 1 1 (b 0) (b 1))))"),
}
# name: (the clock written, its declaration).
CLOCKS = {
    "posedge": ("posedge clk", ""),
    "negedge": ("negedge clk", ""),
    "block": ("cb", "clocking cb @(posedge clk); endclocking"),
    "default": (None, "default clocking @(negedge clk); endclocking"),
    "event": ("e", ""),
}
# name: (declarations around the statement, the process that runs `body`).
PLACES = {
    "initial": ([], ["initial forever begin", "{body}", "end"]),
    "program": ([], ["initial forever begin", "{body}", "end"]),
    "task": (["task automatic check(input bit [1:0] v);", "{body}", "endtask"],
             ["initial forever check(2);"]),
    "method": (["class C;", "  task check(input bit [1:0] v);", "{body}", "  endtask", "endclass"],
               ["initial begin", "  automatic C c = new;", "  forever c.check(2);", "end"]),
    "fork": ([], ["initial forever begin", "  fork", "    begin", "{body}", "    end", "  join",
                  "end"]),
}
SEQUENCES = {
    "bool": ("a[0]", "(b 0)", ""),
    "delay": ("a[0] ##1 b[0]", "(delay 1 1 (b 0) (b 1))", ""),
    "range": ("a[0] ##[1:2] b[0]", "(delay 1 2 (b 0) (b 1))", ""),
    "repeat": ("a[0][*2] ##1 b[0]", "(delay 1 1 (rep 2 2 (b 0)) (b 1))", ""),
    "argument": ("x ##1 y", "(delay 1 1 (b 0) (b 1))", "(a[0], b[0])"),
}
READS = {
    "control": "always @(s{args}) $display(\"%0d\", t);",
    "list": "always @(s{args} or never) $display(\"%0d\", t);",
    "wait": "initial forever begin wait (s{args}.triggered) $display(\"%0d\", t); #1; end",
    "program": "initial forever @({edge} clk) if (s{args}.triggered) $display(\"%0d\", t);",
}


# Control tasks that another process calls after each clock event (20.11).
CONTROLS = {
    "off": "$assertoff;",
    "kill": "$assertkill;",
    "control": "$assertcontrol(5, 16);",
}


def trace_of(name):
    rng = random.Random(zlib.crc32(name.encode()))
    return [(rng.randrange(4), rng.randrange(4)) for _ in range(STEPS)]


def header(name, what, lrm):
    return ["/*", f":name: {name}", f":description: {what}, against the Annex F oracle",
            ":tags: proc assert", ":type: simulation", f":lrm: 1800-2023 {lrm}", ":oracle: spec",
            ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
            f":generator: gen_expect_matrix.py@{VERSION}", ":top_module: top",
            f":expected_stdout: @{name}.expected", "*/"]


def design(steps, inside, negedge, program):
    signals = ["bit clk;", "bit [1:0] a, b;", "event e, never;", "int t;"]
    first, second = ("clk = 0;", "clk = 1;") if negedge else ("clk = 1; -> e;", "clk = 0;")
    run = [f"#4 t = {k}; a = {a}; b = {b}; #3 {first} #3 {second}"
           for k, (a, b) in enumerate(steps)]
    if program:
        head = ["package data;", *("  " + line for line in signals), "endpackage",
                "program checks;", "  import data::*;", *("  " + line for line in inside),
                "endprogram", "module top;", "  import data::*;", "  checks i();"]
    else:
        head = ["module top;", *("  " + line for line in [*signals, *inside])]
    start = ["  initial begin", "    clk = 1;"] if negedge else ["  initial begin"]
    return head + start + ["    " + line for line in run] + ["    $finish;", "  end", "endmodule"]


def expect_test(place, prop, clock, aligned=False, action="both", control=None):
    name = f"sva_expect_{place}_{prop}_{clock}" + ("_aligned" if aligned else "")
    name += "" if action == "both" else "_" + action
    name += "" if control is None else "_" + control
    steps = trace_of(name)
    text, program = PROPERTIES[prop]
    argument = place in ("task", "method")
    a, b = ("a == v", "b == v") if argument else ("a[0]", "b[0]")
    trace = [[x == 2, y == 2] if argument else [bool(x & 1), bool(y & 1)] for x, y in steps]
    results = {r["start"]: r for r in sva_oracle.evaluate(program, trace)}
    lines, at = [], 1 if aligned else 0
    while at < STEPS and results[at]["outcome"] in ("pass", "vacuous", "fail"):
        tick, passed = results[at]["tick"], results[at]["outcome"] != "fail"
        if action == "both" or (action == "pass") == passed:
            lines.append(f"{tick} {'pass' if passed else 'fail'}\n")
        lines.append(f"{tick} next\n")
        at = tick + (2 if aligned else 1)
    written, declared = CLOCKS[clock]
    body = text.format(a=a, b=b)
    body = f"@({written}) {body}" if written else body
    statement = [f"expect ({body})"]
    if action != "fail":
        statement.append('  $display("%0d pass", t);')
    statement.append('  else $display("%0d fail", t);' if action != "pass" else "  else ;")
    statement.append('$display("%0d next", t);')
    if aligned:
        statement.insert(0, f"@({written});")
    around, runs = PLACES[place]
    inside = [declared] if declared else []
    for line in around + runs:
        inside += ["    " + s for s in statement] if line == "{body}" else [line]
    if control is not None:
        inside.append(f"always @(negedge clk) {CONTROLS[control]}")
    text = header(name, f"an expect in place {place}, property {prop}, clock {clock}" +
                  ("" if control is None else f", with {CONTROLS[control][:-1]}"),
                  "16.17 14.12 14.13" + ("" if control is None else " 20.11"))
    text += design(steps, inside, clock in ("negedge", "default"), place == "program")
    return {name + ".sv": "\n".join(text) + "\n", name + ".expected": "".join(lines)}


def sequence_test(read, sequence, edge):
    name = f"sva_sequence_event_{read}_{sequence}_{edge}"
    steps = trace_of(name)
    text, program, args = SEQUENCES[sequence]
    trace = [[bool(x & 1), bool(y & 1)] for x, y in steps]
    ends = {end for _, end in sva_oracle.match_counts(program, trace)}
    formals = "(x, y)" if args else ""
    inside = [f"sequence s{formals}; @({edge} clk) {text}; endsequence",
              READS[read].format(args=args, edge=edge)]
    lines = "".join(f"{k}\n" for k in sorted(ends))
    text = header(name, f"the end points of a sequence, form {sequence}, read by {read}",
                  "9.4.2.4 9.4.3 16.13.6")
    text += design(steps, inside, edge == "negedge", read == "program")
    return {name + ".sv": "\n".join(text) + "\n", name + ".expected": lines}


def files():
    out = {}
    for place in PLACES:
        for prop in PROPERTIES:
            out |= expect_test(place, prop, "posedge")
        for clock in CLOCKS:
            out |= expect_test(place, "delay", clock)
            if CLOCKS[clock][0]:
                out |= expect_test(place, "delay", clock, aligned=True)
    for action in ("pass", "fail"):
        out |= expect_test("initial", "implies", "posedge", action=action)
    for control in CONTROLS:
        out |= expect_test("initial", "delay", "posedge", control=control)
    for read in READS:
        for sequence in SEQUENCES:
            for edge in ("posedge", "negedge"):
                out |= sequence_test(read, sequence, edge)
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    written = files()
    found = {p.name for prefix in PREFIXES for p in OUT.glob(prefix + "*")}
    stale = found - written.keys()
    for name, text in written.items():
        path = OUT / name
        if not path.exists() or path.read_text(encoding="utf-8") != text:
            stale.add(name)
            if not args.check:
                path.write_text(text, encoding="utf-8")
    if args.check:
        for name in sorted(stale):
            print("out of date; run tools/gen_expect_matrix.py:", name, file=sys.stderr)
        return 1 if stale else 0
    for name in stale - written.keys():
        (OUT / name).unlink()
    return 0


if __name__ == "__main__":
    sys.exit(main())
