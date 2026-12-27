#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of process::suspend and resume (TEST_SUITE.md,
"Mechanism matrix").

  tools/gen_process_suspend_matrix.py           # writes the files
  tools/gen_process_suspend_matrix.py --check   # exit 1 if a file differs

The rules (1800-2023 9.7; SCHEDULER_SPEC.md 10.6): a suspended process does
not see the events it waits for. When it is resumed it waits for the next
one, but goes on at once when its wait condition is true then, or when the
delay, the child or the other thing whose end it waits for has ended
meanwhile. One that had been woken, or that ran, goes on when it is resumed.

The axes:
- what the target waits for x what happens and when it is suspended;
- where the target is x who suspends and resumes it;
- the kind of always procedure, which waits for its own events;
- where a process suspends itself.
"""

import argparse
import itertools
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "proc"
PREFIX = "process_suspend_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

DECLS = """  event ev, a, b;
  bit clk, en = 1, go;
  int v, w, i;
  wire n = clk;
  class box; int x; event e; endclass
  box h = new;
  semaphore keys = new(0);
  mailbox #(int) box_of = new;
  process p, other;
  clocking cb @(posedge clk); endclocking
  default clocking cb;"""
EDGE = "clk = 0; clk = 1;"

# What the target waits for: its statement, what makes it happen, what undoes
# that, and the kind. "event": lost while suspended. "condition": looked at
# when resumed. "end": kept until resumed; with no statement that makes it
# happen, the text has the time L at which it ends.
WAITS = {
    "event": ("@ev;", "-> ev;", None, "event"),
    "member_event": ("@(h.e);", "-> h.e;", None, "event"),
    "edge": ("@(posedge clk);", EDGE, None, "event"),
    "net_edge": ("@(posedge n);", "clk = 0; #0 clk = 1; #0;", None, "net"),
    "iff": ("@(posedge clk iff en);", EDGE, None, "event"),
    "change": ("@v;", "v++;", None, "event"),
    # Its second change gives the value before the suspension again.
    "expression": ("@(v + w);", "v ^= 1;", None, "event"),
    "property": ("@(h.x);", "h.x ^= 1;", None, "event"),
    "either": ("@(ev or v);", "-> ev;", None, "event"),
    "order": ("wait_order (a, b);", "-> a; -> b;", None, "event"),
    "triggered": ("wait (ev.triggered);", "-> ev;", None, "event"),
    "clocking": ("@cb;", EDGE, None, "clocking"),
    "cycles": ("##1;", EDGE, None, "clocking"),
    "condition": ("wait (v == 1);", "v = 1;", "v = 0;", "condition"),
    "property_condition": ("wait (h.x == 1);", "h.x = 1;", "h.x = 0;", "condition"),
    "container_condition": ("wait (box_of.num() == 1);", "void'(box_of.try_put(1));",
                            "void'(box_of.try_get(i));", "condition"),
    "delay": ("#L;", None, None, "end"),
    "join": ("fork #L; join", None, None, "end"),
    "join_any": ("fork #L; #20; join_any", None, None, "end"),
    "wait_fork": ("fork #L; join_none wait fork;", None, None, "end"),
    "semaphore": ("keys.get();", "keys.put();", None, "end"),
    "mailbox": ("box_of.get(i);", "box_of.put(1);", None, "end"),
    "peek": ("box_of.peek(i);", "box_of.put(1);", None, "end"),
    "await": ("other.await();", "go = 1;", None, "end"),
    "expect": ("expect (@(posedge clk) en);", EDGE, None, "end"),
}

# What happens: at 1 the target is suspended, at 4 resumed. Each scenario
# gives what comes before the suspension at 1, at 2, at 3, after the
# resumption at 4 and at 6 (M makes the wait's event happen, U undoes it),
# and when the target goes on, by the kind of wait; None: never.
SCENARIOS = {
    "during": (("", "M", "", "", "M"),
               {"event": 6, "net": 6, "clocking": 6, "condition": 4, "end": 4}),
    "undone": (("", "M", "U", "", "M"), {"condition": 6}),
    "after": (("", "", "", "", "M"),
              {"event": 6, "net": 6, "clocking": 6, "condition": 6, "end": 6}),
    "same_step": (("", "", "", "M", ""),
                  {"event": 4, "net": 4, "clocking": 4, "condition": 4, "end": 4}),
    # Made to happen just before: the target has been woken, or is to be.
    "woken": (("M", "", "", "", "M"), {"event": 4, "clocking": 6, "condition": 4, "end": 4}),
    "twice": (("", "M", "p.suspend();", "", "M"),
              {"event": 6, "net": 6, "clocking": 6, "condition": 4, "end": 4}),
    "killed": (("", "M", "p.kill();", "", "M"),
               {"event": None, "net": None, "clocking": None, "condition": None, "end": None}),
    "disabled": (("", "disable waits;", "", "", "M"),
                 {"event": 4, "net": 4, "clocking": 4, "condition": 4, "end": 4}),
}


def controller(steps, suspend="p.suspend();", resume="p.resume();"):
    before, at2, at3, at4, at6 = steps
    state = '$display("%0d %s", $time, p.status().name());'
    return [f"#1 {before} {suspend} {state}", f"#1 {at2}", f"#1 {at3} {state}",
            f"#1 {resume} {at4}", f"#1 {state}", f"#1 {at6}", f"#1 {state} $finish;"]


def expected(goes, killed_at=None):
    """The lines of a run whose target goes on at `goes`."""
    def state(t):
        if killed_at is not None and t >= killed_at:
            return "KILLED"
        if t < 4:
            return "SUSPENDED"
        return "FINISHED" if goes is not None and goes <= t else "WAITING"
    lines = [(1, f"1 {state(1)}"), (3, f"3 {state(3)}"), (5, f"5 {state(5)}"),
             (7, f"7 {state(7)}")]
    if goes is not None:
        lines.append((goes, f"on at {goes}"))
    return [text for _, text in sorted(lines, key=lambda x: (x[0], not x[1].startswith("on")))]


def fill(step, make, undo):
    return {"M": make or "", "U": undo or ""}.get(step, step)


def wait_files():
    for (kind, (wait, make, undo, sort)), (scenario, (steps, goes)) in itertools.product(
            WAITS.items(), SCENARIOS.items()):
        if sort not in goes or (make is None and scenario in ("woken", "same_step")):
            continue
        when = goes[sort]
        if make is None:  # It ends by itself: while suspended, or after.
            ends = 6 if scenario == "after" else 3
            wait = wait.replace("L", str(ends))
            if scenario == "after":
                when = ends
        lines = ["`timescale 1ns/1ns", "module top;", DECLS,
                 "  initial begin other = process::self(); wait (go); end",
                 "  initial begin", "    p = process::self();",
                 f"    begin : waits {wait} end", '    $display("on at %0d", $time);', "  end",
                 "  initial begin",
                 *("    " + line for line in controller([fill(s, make, undo) for s in steps])),
                 "  end", "endmodule"]
        yield (f"{kind}_{scenario}", f"a process suspended while it waits ({kind}, {scenario})",
               lines, expected(when, 3 if scenario == "killed" else None))


# Where the target is. T is what it does.
TARGETS = {
    "initial": ("initial begin T end", ""),
    "fork": ("initial begin fork begin T end join_none end", ""),
    "nested_fork": ("initial fork begin fork begin T end join end join", ""),
    "always": ("always begin T wait (0); end", ""),
    "static_task": ("task run; T endtask initial run;", ""),
    "automatic_task": ("task automatic run; T endtask initial fork run; join", ""),
    "class_task": ("class user; task run; T endtask endclass user u = new; initial u.run;", ""),
    "virtual_task": ("class base; virtual task run; endtask endclass\n"
                     "  class user extends base; task run; T endtask endclass\n"
                     "  user made = new; base u = made; initial u.run;", ""),
    "interface_task": ("holder held(); initial held.run;",
                       "interface holder; task run; import shared::*; T endtask endinterface\n"),
    "program": ("tester t();",
                "program tester; import shared::*; initial begin T end initial #50; endprogram\n"),
}
# Who suspends (S) and resumes it.
CALLERS = {
    "initial": ("", "p.suspend();", "p.resume();"),
    "function": ("function automatic void stop(process q); q.suspend(); endfunction\n"
                 "  function automatic void go_on(process q); q.resume(); endfunction",
                 "stop(p);", "go_on(p);"),
    "method": ("class owner; process mine;\n"
               "    function void stop(); mine.suspend(); endfunction\n"
               "    function void go_on(); mine.resume(); endfunction\n"
               "  endclass\n  owner o = new;", "o.mine = p; o.stop();", "o.go_on();"),
    "task": ("task automatic stop(ref process q); q.suspend(); endtask\n"
             "  task automatic go_on(ref process q); q.resume(); endtask", "stop(p);", "go_on(p);"),
    "fork": ("", "fork p.suspend(); join", "fork p.resume(); join"),
    "array": ("process all[string];", 'all["one"] = p; all["one"].suspend();',
              'all["one"].resume();'),
    "always_ff": ("bit stops, goes;\n  always_ff @(posedge stops) p.suspend();\n"
                  "  always_ff @(posedge goes) p.resume();", "stops = 1; #0;", "goes = 1; #0;"),
}
PLACE_WAITS = {"event": ("@ev;", "-> ev;", 6), "condition": ("wait (v == 1);", "v = 1;", 4),
               "delay": ("#3;", "", 4)}


def place_files():
    pairs = [(t, "initial") for t in TARGETS] + [("initial", c) for c in CALLERS if c != "initial"]
    for (target, caller), (kind, (wait, make, goes)) in itertools.product(pairs,
                                                                          PLACE_WAITS.items()):
        text, outside = TARGETS[target]
        decls, suspend, resume = CALLERS[caller]
        does = f'p = process::self(); {wait} $display("on at %0d", $time);'
        # An always procedure waits on, and does not end.
        lines = ["`timescale 1ns/1ns", "package shared; process p; event ev; int v; endpackage",
                 *outside.replace("T", does).splitlines(), "module top;", "  import shared::*;",
                 *(["  " + decls] if decls else []),
                 "  " + text.replace("T ", does + " "), "  initial begin",
                 *("    " + line for line in controller(("", make, "", "", make), suspend, resume)),
                 "  end", "endmodule"]
        wanted = expected(goes)
        if target == "always":
            wanted = [line.replace("FINISHED", "WAITING") for line in wanted]
        yield (f"{target}_by_{caller}_{kind}",
               f"suspend and resume of a process ({target}) by another ({caller}), {kind}",
               lines, wanted)


# An always procedure with events of its own, run once before it is suspended.
ALWAYS = {
    "always": "always @(posedge clk) begin p = process::self(); y = v; end",
    "always_iff": "always @(posedge clk iff en) begin p = process::self(); y = v; end",
    "always_change": "always @(v) begin p = process::self(); y = v; end",
    "always_star": "always @* begin p = process::self(); y = v; end",
    "always_comb": "always_comb begin p = process::self(); y = v; end",
    "always_latch": "always_latch begin p = process::self(); if (en) y = v; end",
    "always_ff": "always_ff @(posedge clk) begin p = process::self(); y = v; end",
    "always_expression": "always @(v + 0) begin p = process::self(); y = v; end",
}


def always_files():
    show = '$display("%0d %0d %s", $time, y, p.status().name());'
    for kind, text in ALWAYS.items():
        # The change at 5 is lost, and so is that made just after resume()
        # only when nothing tells of it again: the last one is seen.
        step = "clk = 0; clk = 1;"
        lines = ["`timescale 1ns/1ns", "module top;", "  bit clk, en = 1; int v, y; process p;",
                 "  " + text, "  initial begin", f"    #1 v = 1; {step}",
                 f"    #1 {show} p.suspend(); {show}", f"    #1 v = 2; {step}", f"    #1 {show}",
                 f"    #1 p.resume();", f"    #1 {show}", f"    #1 v = 3; {step}", f"    #1 {show}",
                 "    $finish;", "  end", "endmodule"]
        yield (f"own_events_{kind}", f"{kind} does not see its events while it is suspended", lines,
               ["2 1 WAITING", "2 1 SUSPENDED", "4 1 SUSPENDED", "6 1 WAITING", "8 3 WAITING"])


SELF = {
    "initial": ("initial begin T end", ""),
    "handle": ("initial begin process q; q = process::self(); p = q; R1 q.suspend(); R2 end", ""),
    "fork": TARGETS["fork"],
    "always": TARGETS["always"],
    "static_task": TARGETS["static_task"],
    "automatic_task": TARGETS["automatic_task"],
    "class_task": TARGETS["class_task"],
    "virtual_task": TARGETS["virtual_task"],
    "interface_task": TARGETS["interface_task"],
    "program": TARGETS["program"],
    "task_of_another": ("task automatic stop(process q); q.suspend(); endtask\n"
                        "  initial begin p = process::self(); R1 stop(p); R2 end", ""),
    "loop": ("initial begin p = process::self(); R1 repeat (2) begin p.suspend(); R2 end end", ""),
}


def self_files():
    first = '$display("runs %s", p.status().name());'
    then = '$display("on at %0d", $time);'
    does = f"p = process::self(); {first} p.suspend(); {then}"
    for place, (text, outside) in SELF.items():
        def put(t):
            return t.replace("R1", first).replace("R2", then).replace("T ", does + " ")
        lines = ["`timescale 1ns/1ns", "package shared; process p; endpackage",
                 *put(outside).splitlines(), "module top;", "  import shared::*;", "  " + put(text),
                 "  initial begin", '    #2 $display("%0d %s", $time, p.status().name());',
                 "    p.resume();", '    #2 $display("%0d %s", $time, p.status().name());',
                 "    p.resume();", '    #2 $display("%0d %s", $time, p.status().name());',
                 "    $finish;", "  end", "endmodule"]
        ended = "WAITING" if place == "always" else "FINISHED"
        wanted = ["runs RUNNING", "2 SUSPENDED", "on at 2", f"4 {ended}", f"6 {ended}"]
        if place == "loop":
            wanted = ["runs RUNNING", "2 SUSPENDED", "on at 2", "4 SUSPENDED", "on at 4",
                      "6 FINISHED"]
        yield (f"itself_{place}", f"a process suspends itself ({place})", lines, wanted)


def files():
    out = {}
    for name, description, lines, wanted in itertools.chain(wait_files(), place_files(),
                                                            always_files(), self_files()):
        name = PREFIX + name
        header = ["/*", f":name: {name}", f":description: {description}", ":tags: proc process",
                  ":type: simulation", ":lrm: 1800-2023 9.7", ":oracle: spec", ":spec_check: ai",
                  ":fourstate: no", ":nondeterministic: no",
                  f":generator: gen_process_suspend_matrix.py@{VERSION}", ":top_module: top",
                  f":expected_stdout: @{name}.expected", "*/",
                  "// Generated by tools/gen_process_suspend_matrix.py; change the generator, "
                  "not this file."]
        assert f"{name}.sv" not in out, name
        out[f"{name}.sv"] = "\n".join(line.rstrip() for line in header + lines) + "\n"
        out[f"{name}.expected"] = "\n".join(wanted) + "\n"
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--out", type=Path, default=OUT, help="another directory, for trials")
    args = ap.parse_args()
    wanted, stale = files(), []
    present = {p.name for p in args.out.glob(PREFIX + "*")}
    for name, text in wanted.items():
        path = args.out / name
        if not path.exists() or path.read_text() != text:
            stale.append(name)
            if not args.check:
                path.write_text(text)
    for name in sorted(present - set(wanted)):
        stale.append(name)
        if not args.check:
            (args.out / name).unlink()
    if args.check and stale:
        for name in stale:
            print(f"out of date: {name}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
