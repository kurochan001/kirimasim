#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of the delay #1step (TEST_SUITE.md, "Mechanism
matrix") in tests/suite/sched/.

  tools/gen_step_delay_matrix.py           # writes the files
  tools/gen_step_delay_matrix.py --check   # exit 1 if a file differs from what it would write

A step is one unit of the finest precision of the whole design, whatever
the time scale of the module that writes it is, and 1step is a delay value
like a number (3.14.3, A.2.2.3, SCHEDULER_SPEC.md 1). The axes: the place
of the delay (a continuous assignment to a net and to a variable, the
declaration of a net with and without its assignment, a trireg and a wired
net, gates, a switch, a user-defined primitive, an array of instances; a
delay control, an intra-assignment delay of a blocking and a nonblocking
assignment to a variable, an element, a structure, an array, a
concatenation and a stream, ->>), the container of the procedural ones (an
initial procedure, a static and an automatic task, a class method, a fork
branch), and the time scales (one for the design; a module whose precision
is that of the design; one whose precision is a thousandth of another's).

Each place is used at a time of its own, and a module of the finest scale
writes that time. The expected outputs follow from the rule above. A person
checks them once for all the tests made from them (TEST_SUITE.md, "Sampling
by people").
"""

import argparse
import sys
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / "tests" / "suite" / "sched"
VERSION = 1
GENERATOR = "gen_step_delay_matrix.py"

# What drives o[k] from x[k], one step later.
NETS = [
    ("assign", "assign #1step o[{k}] = x[{k}];"),
    ("assign to a variable", "logic v{k}; assign #1step v{k} = x[{k}]; assign o[{k}] = v{k};"),
    ("assign of a vector", "wire [3:0] n{k}; assign #1step n{k} = {{4{{x[{k}]}}}}; assign o[{k}] = &n{k};"),
    ("net", "wire #1step n{k}; assign n{k} = x[{k}]; assign o[{k}] = n{k};"),
    ("net with its assignment", "wire #1step n{k} = x[{k}]; assign o[{k}] = n{k};"),
    ("vector net", "wire logic [1:0] #1step n{k}; assign n{k} = {{2{{x[{k}]}}}}; assign o[{k}] = &n{k};"),
    ("wired net", "wand #1step n{k}; assign n{k} = x[{k}]; assign n{k} = 1; assign o[{k}] = n{k};"),
    ("trireg", "trireg #1step n{k}; assign n{k} = x[{k}]; assign o[{k}] = n{k};"),
    ("gate", "buf #1step (o[{k}], x[{k}]);"),
    ("three-state gate", "bufif1 #1step (o[{k}], x[{k}], 1'b1);"),
    ("switch", "nmos #1step (o[{k}], x[{k}], 1'b1);"),
    ("primitive", "same #1step (o[{k}], x[{k}]);"),
    ("array of gates", "wire [1:0] n{k}; not #1step g{k}[1:0](n{k}, {{2{{!x[{k}]}}}}); assign o[{k}] = &n{k};"),
]
# A statement, and the steps it takes.
STATEMENTS = [
    ("control", "#1step;", 1),
    ("control and a statement", "#1step n = 1;", 1),
    ("two controls", "repeat (2) #1step;", 2),
    ("blocking", "n = #1step 2;", 1),
    ("nonblocking", "n <= #1step 3; @n;", 1),
    ("element", "a[1] <= #1step n; @(a[1]);", 1),
    ("array", "a = #1step '{{n, 4}};", 1),
    ("nonblocking array", "a <= #1step '{{4, 5}}; @(a[1]);", 1),
    ("structure", "s = #1step '{{1, 0}};", 1),
    ("nonblocking structure", "s <= #1step '{{0, 1}}; @(s.q);", 1),
    ("concatenation", "{{p, q}} <= #1step 2'b10; @p;", 1),
    ("stream", "{{>>{{p, q}}}} <= #1step 2'b01; @p;", 1),
    ("trigger", "->> #1step e; @e;", 1),
]
CONTAINERS = [
    ("initial", "", "", "{body}"),
    ("static task", "task st;\n{body}\n  endtask", "st;", None),
    ("automatic task", "task automatic at;\n{body}\n  endtask", "at;", None),
    ("class method", "class c; task run;\n{body}\n  endtask endclass", "o1 = new; o1.run;", None),
    ("fork", "", "fork begin\n{body}\n  end join", None),
]
# The scale of the places and of the finest module, and the ticks of the
# latter in a time unit of the former.
SCALES = [("one", "1ns/1ns", "1ns/1ns", 1), ("own", "1ns/1ps", "1ps/1ps", 1000),
          ("finer", "10ns/1ns", "1ps/1ps", 10000)]


def design(scale, places, finest, unit):
    name = f"step_delay_{scale}"
    sv, wanted = [], []
    now = 0
    for k, (label, text) in enumerate(NETS):
        sv.append(f"  {text.format(k=k)}")
        now += 10 * unit
        wanted.append(f"{label} {now + 1}")
    now += 10 * unit
    declared, calls = [], []
    for label, outside, call, own in CONTAINERS:
        lines = []
        for what, text, steps in STATEMENTS:
            now += steps
            lines.append(f"    {text.format()} f.show(\"{label}: {what}\");")
            wanted.append(f"{label}: {what} {now}")
        body = "\n".join(lines)
        if outside:
            declared.append("  " + outside.replace("{body}", body))
        calls.append("    " + (own or call).replace("{body}", body).lstrip())
    shows = "\n".join(f"  always @(o[{k}]) if (o[{k}] === 1'b1) f.show(\"{label}\");"
                      for k, (label, _) in enumerate(NETS))
    text = f"""/*
:name: {name}
:description: A delay of 1step is one unit of the finest precision of the design in every place of a delay, in a module of {places} with a finest scale of {finest}
:tags: sched
:type: simulation
:lrm: 1800-2023 3.14.3 9.4.1 9.4.5 10.3.3 28.16
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: {GENERATOR}@{VERSION}
:expected_stdout: @{name}.expected
*/
// Generated by tools/{GENERATOR}; change the generator, not this file.
`timescale {finest}
module finest;
  task show(string what); $display("%s %0d", what, $time); endtask
endmodule
`timescale {places}
primitive same(output o, input i); table 0 : 0; 1 : 1; endtable endprimitive
module top;
  finest f();
  logic [{len(NETS) - 1}:0] x = '0;
  wire [{len(NETS) - 1}:0] o;
{chr(10).join(sv)}
{shows}
  int n; int a[2]; struct {{bit p, q;}} s; bit p, q; event e;
{chr(10).join(declared)}
  c o1;
  initial begin
    for (int k = 0; k < {len(NETS)}; k++) #10 x[k] = 1;
    #10;
{chr(10).join(calls)}
  end
endmodule
"""
    return {f"{name}.sv": text, f"{name}.expected": "".join(w + "\n" for w in wanted)}


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    check = ap.parse_args().check
    files = {}
    for scale in SCALES:
        files |= design(*scale)
    wrong = 0
    for name, text in files.items():
        path = OUT / name
        if check:
            if not path.is_file() or path.read_text() != text:
                print(f"{path} differs from what {GENERATOR} writes", file=sys.stderr)
                wrong = 1
        else:
            path.write_text(text)
    for path in sorted(OUT.glob("step_delay_*")):
        if path.name not in files:
            print(f"{path} is not one of the files of {GENERATOR}", file=sys.stderr)
            wrong = 1
    return wrong


if __name__ == "__main__":
    sys.exit(main())
