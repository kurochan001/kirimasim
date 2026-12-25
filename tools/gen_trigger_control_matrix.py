#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix test of nonblocking event triggers with an event
control of TEST_SUITE.md ("Mechanism matrix") in tests/suite/sched/.

  tools/gen_trigger_control_matrix.py           # writes the files
  tools/gen_trigger_control_matrix.py --check   # exit 1 if a file differs from what it would write

`->> @(...) ev` and `->> repeat (n) @(...) ev` do not stop the process. The
event is triggered in the NBA region of the time at which the control is
satisfied (15.5.1). A repeat count that is not positive, or is unknown, makes
no wait, so the trigger comes in the NBA region of the time of the statement
(9.4.5). The statement takes the event and the repeat count when it runs; the
control and its `iff` read their operands at each change. A null event
triggers nothing (SCHEDULER_SPEC.md 9.4).

The axes: the control (an edge, any change, a named event, a list, `iff`, a
part of a vector, a real expression, a string, an event of an object, and
repeat counts); the event (a variable of a package, one of an object, an
element at an index and a variable that both change after the statement, and
null); and the place of the statement (a procedure of a module, a generate
block, a fork branch, a function, a static and an automatic task, a method, a
static method and a task of an interface).

Every case takes 200 time units. A line gives the events that were triggered,
the time in the case, and whether the active and inactive regions of that
time were over (1).

The expected outputs follow from the rules above, computed below. A
person checks them once for all the tests made from them (TEST_SUITE.md,
"Sampling by people").
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / "tests" / "suite" / "sched"
NAME = "trigger_control_matrix"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

# The times in a case at which each signal changes. The statement runs at 2.
ISSUE = 2
POS = list(range(5, 200, 10))
NEG = list(range(10, 200, 10))
GO = list(range(3, 200, 10))
VEC = list(range(7, 200, 10))
REAL = list(range(8, 200, 10))
TEXT = list(range(9, 200, 10))
OBJ = list(range(6, 200, 10))


def enabled(t):
    return 52 <= t < 102


# (name, the control, the time at which it is satisfied)
CONTROLS = [
    ("posedge", "@(posedge clk)", POS[0]),
    ("negedge", "@(negedge clk)", NEG[0]),
    ("any", "@(clk)", min(POS[0], NEG[0])),
    ("name", "@go", GO[0]),
    ("event", "@(go)", GO[0]),
    ("list", "@(negedge clk or v)", min(NEG[0], VEC[0])),
    ("iff", "@(posedge clk iff en)", next(t for t in POS if enabled(t))),
    ("list_iff", "@(go iff en, negedge clk iff en)", next(t for t in GO if enabled(t))),
    ("part", "@(v[1])", VEC[1]),  # v is even before the case, and v + 1 keeps bit 1.
    ("real", "@(r * 2.0)", REAL[0]),
    ("real_variable", "@(r)", REAL[0]),
    ("string", "@(s)", TEXT[0]),
    ("object", "@(o.go)", OBJ[0]),
    ("repeat", "repeat (3) @(posedge clk)", POS[2]),
    ("repeat_variable", "repeat (n) @(negedge clk)", NEG[3]),
    ("repeat_iff", "repeat (n - 1) @(go iff en)", [t for t in GO if enabled(t)][2]),
    ("repeat_zero", "repeat (0) @(posedge clk)", ISSUE),
    ("repeat_negative", "repeat (-n) @(go)", ISSUE),
    ("repeat_unknown", "repeat (x) @(go)", ISSUE),
]
# (name, the event, the event that is triggered)
TARGETS = [
    ("package", "ev", "ev"),
    ("object", "o.ev", "o.ev"),
    ("element", "a[i]", "a[0]"),
    ("variable", "e", "a[0]"),
    ("null", "none", None),
]
PLACES = ["module", "generate", "fork", "function", "static_task", "automatic_task", "method",
          "static_method", "interface"]


def cases():
    return [(c, t) for c in CONTROLS for t in TARGETS]


def source():
    out = []
    w = out.append
    body = [f"        {k}: ->> {ctl} {ev};" for k, ((_, ctl, _), (_, ev, _)) in enumerate(cases())]

    def routine(head, tail):
        w(f"  {head}")
        w("    case (k)")
        out.extend(b[2:] for b in body)
        w("    endcase")
        w(f"  {tail}")

    w("`timescale 1ns/1ns")
    w("package pk;")
    w("  class holder; event go, ev; endclass")
    w("  bit clk, en, over;")
    w("  bit [7:0] v;")
    w("  real r;")
    w('  string s = "a";')
    w("  int n, i;")
    w("  logic [3:0] x = 'x;")
    w("  event go, ev, a[2], e, none = null;")
    w("  holder o = new;")
    w("  string hits;")
    w("  int start;")
    w("  function automatic void hit(string name);")
    w('    hits = {hits, $sformatf(" %s@%0d/%b", name, int\'($time) - start, over)};')
    w("  endfunction")
    routine("function automatic void in_function(int k);", "endfunction")
    routine("task static in_static_task(int k);", "endtask")
    routine("task automatic in_automatic_task(int k);", "endtask")
    w("  class issuer;")
    routine("function void in_method(int k);", "endfunction")
    routine("static task in_static_method(int k);", "endtask")
    w("  endclass")
    w("endpackage")
    w("interface bus;")
    w("  import pk::*;")
    routine("task in_interface(int k);", "endtask")
    w("endinterface")
    w("module top;")
    w("  import pk::*;")
    w("  issuer c = new;")
    w("  bus b();")
    w("  int k;")
    w("  event ask, ask_generate;")
    w("  always @(ask)")
    w("    case (k)")
    out.extend(b[2:] for b in body)
    w("    endcase")
    w("  if (1) begin : g")
    w("    always @(ask_generate)")
    w("      case (k)")
    out.extend(body)
    w("      endcase")
    w("  end")
    w('  always @(ev) hit("ev");')
    w('  always @(o.ev) hit("o.ev");')
    w('  always @(a[0]) hit("a[0]");')
    w('  always @(a[1]) hit("a[1]");')
    w("  // `over` is 1 when the active and inactive regions of a time are over.")
    w("  initial forever begin")
    w("    over = 0; clk = 0; #0 over = 1;")
    for step, change in ((3, "-> go;"), (2, "clk = 1;"), (1, "-> o.go;"), (1, "v++;"),
                         (1, "r += 0.5;"), (1, 's = s == "a" ? "b" : "a";')):
        w(f"    #{step} over = 0; {change} #0 over = 1;")
    w("    #1;")
    w("  end")
    w("  initial begin")
    w(f"    for (int place = 0; place < {len(PLACES)}; place++)")
    w(f"      for (k = 0; k < {len(cases())}; k++) begin")
    w('        start = int\'($time); hits = ""; n = 4; i = 0; e = a[0];')
    w("        #2 over = 0;")
    w("        case (place)")
    for p, place in enumerate(PLACES):
        call = {"module": "-> ask;", "generate": "-> ask_generate;", "method": "c.in_method(k);",
                "static_method": "issuer::in_static_method(k);",
                "interface": "b.in_interface(k);"}.get(place, f"in_{place}(k);")
        if place == "fork":
            w(f"          {p}: fork")
            w("            case (k)")
            out.extend("      " + b for b in body)
            w("            endcase")
            w("          join_none")
        else:
            w(f"          {p}: {call}")
    w("        endcase")
    w("        #0 over = 1; n = 9; i = 1; e = a[1];")
    w("        #50 en = 1;")
    w("        #50 en = 0;")
    w('        #97 $display("%0d %0d:%s", place, k, hits);')
    w("        #1;")
    w("      end")
    w("    $finish(0);")
    w("  end")
    w("endmodule")
    return out


def expected():
    lines = []
    for p in range(len(PLACES)):
        for k, ((_, _, when), (_, _, name)) in enumerate(cases()):
            lines.append(f"{p} {k}:" + (f" {name}@{when}/1" if name else ""))
    return lines


def files():
    header = [
        "/*",
        f":name: {NAME}",
        ":description: ->> with an event control triggers the event of the time of the statement in the NBA "
        "region of the time at which the control is satisfied: controls, repeat counts, events and places",
        ":tags: sched",
        ":type: simulation",
        ":lrm: 1800-2023 9.4.5, 15.5.1, 15.5.5",
        ":oracle: spec",
        ":spec_check: ai",
        ":fourstate: yes",
        ":nondeterministic: no",
        f":generator: gen_trigger_control_matrix.py@{VERSION}",
        ":top_module: top",
        f":expected_stdout: @{NAME}.expected",
        "*/",
        "// Generated by tools/gen_trigger_control_matrix.py; change the generator, not this file.",
    ]
    return {OUT / f"{NAME}.sv": "\n".join(header + source()) + "\n",
            OUT / f"{NAME}.expected": "\n".join(expected()) + "\n"}


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n", 1)[0])
    parser.add_argument("--check", action="store_true", help="compare, and write nothing")
    args = parser.parse_args()
    bad = 0
    for path, text in files().items():
        if not args.check:
            path.write_text(text, encoding="utf-8")
        elif not path.exists() or path.read_text(encoding="utf-8") != text:
            print(f"{path.name} differs from what {Path(__file__).name} writes", file=sys.stderr)
            bad = 1
    return bad


if __name__ == "__main__":
    sys.exit(main())
