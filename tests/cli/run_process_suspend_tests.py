#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""What process::suspend and resume do beyond the generated matrix
(IEEE 1800-2023 9.7; SCHEDULER_SPEC.md 10.6; UNSPECIFIED_BEHAVIOR I12, I13):
who may not suspend itself, the place in a semaphore's queue, the messages of
a mailbox, wait_order, the time of a delay, deferred assertions, and null
handles. In both tiers, from the source and from SIR.
"""

import argparse
import subprocess
import sys
import tempfile
from pathlib import Path

NOT_HERE = "suspend of the process that runs, in a function or a procedure that cannot wait"
# Name: the design, its exit code, its output, a text on standard error.
CASES = {
    "in_function": ("""function automatic void stop(process q); q.suspend(); endfunction
  initial begin $display("before"); stop(process::self()); $display("after"); end""",
                    2, ["before"], NOT_HERE),
    "in_method": ("""class c; function void stop(); process q = process::self(); q.suspend();
  endfunction endclass
  c o = new; initial begin $display("before"); o.stop(); $display("after"); end""",
                  2, ["before"], NOT_HERE),
    "in_task_by_function": ("""function automatic void stop(); process q = process::self(); q.suspend();
  endfunction
  task run; $display("before"); stop(); $display("after"); endtask initial run;""",
                            2, ["before"], NOT_HERE),
    "in_final": ("""final begin process q; q = process::self(); $display("before"); q.suspend();
    $display("after"); end""", 0, ["before"], NOT_HERE),
    "in_always_comb": ("""int v, y; process q;
  always_comb begin y = v; q = process::self(); q.suspend(); end
  initial #1 $display("after");""", 2, [], NOT_HERE),
    "in_always_ff": ("""bit clk; process q;
  always_ff @(posedge clk) begin q = process::self(); q.suspend(); end
  initial #1 clk = 1;""", 2, [], NOT_HERE),
    "null": ("process q; initial begin $display(\"before\"); q.suspend(); end", 2, ["before"],
             "a process handle that no process gave"),
    "null_resume": ("process q; initial begin $display(\"before\"); q.resume(); end", 2,
                    ["before"], "a process handle that no process gave"),
    # The first in the queue keeps its place, and the key that comes to it.
    "semaphore_queue": ("""semaphore s = new(0); process first;
  initial begin first = process::self(); s.get(); $display("first at %0d", $time); end
  initial begin #1 s.get(); $display("second at %0d", $time); end
  initial begin #2 first.suspend(); #1 s.put(); #1 $display("resume at %0d", $time);
    first.resume(); #1 s.put(); end""",
                        0, ["resume at 4", "first at 4", "second at 5"], ""),
    # A process that runs may take the message; the other one waits on.
    "mailbox_message": ("""mailbox #(int) m = new; process first; int i, j;
  initial begin first = process::self(); m.get(i); $display("first %0d at %0d", i, $time); end
  initial begin #1 m.get(j); $display("second %0d at %0d", j, $time); end
  initial begin #2 first.suspend(); #1 m.put(1); #1 first.resume(); #1 m.put(2); end""",
                        0, ["second 1 at 3", "first 2 at 5"], ""),
    # The order goes on where it stood: b while suspended counts for nothing.
    "order_goes_on": ("""event a, b, c; process p;
  initial begin p = process::self(); wait_order (a, b, c) $display("in order at %0d", $time);
    else $display("not in order at %0d", $time); end
  initial begin #1 ->a; #1 p.suspend(); #1 ->c; ->b; #1 p.resume(); #1 ->b; #1 ->c; end""",
                      0, ["in order at 6"], ""),
    # Its delay is a time slot, though nothing runs in it.
    "delay_time": ("""process p; initial begin p = process::self(); #7 $display("never"); end
  initial #1 p.suspend();
  final $display("ends at %0d", $time);""", 0, ["ends at 7"], ""),
    # Suspending the parent leaves its children running.
    "children": ("""process p; initial begin p = process::self();
    fork begin #2 $display("child at %0d", $time); end join_none
    #1 $display("parent at %0d", $time); end
  initial begin #0 p.suspend(); #5 p.resume(); end""",
                 0, ["child at 2", "parent at 5"], ""),
    # The report made before the process stopped is no flush point's (16.4.2).
    "deferred_report": ("""process p; bit ok;
  initial begin p = process::self(); #1 assert final (ok) else $display("reported");
    p.suspend(); $display("on at %0d", $time); end
  initial begin #3 p.resume(); end""", 0, ["reported", "on at 3"], ""),
    # Nor is going on in the same time slot, before the report matures (16.4.1).
    "report_in_same_slot": ("""process p; bit ok;
  initial begin p = process::self(); #1 assert #0 (ok) else $display("reported");
    p.suspend(); $display("on at %0d", $time); end
  initial begin #1 #0 p.resume(); end""", 0, ["on at 1", "reported"], ""),
    # The condition of its wait is not evaluated while it is suspended.
    "condition_not_evaluated": ("""int v; process p;
  function automatic bit seen(int x);
    if (x > 0) $display("asked for %0d", x);
    return x == 3;
  endfunction
  initial begin p = process::self(); wait (seen(v)); $display("on at %0d", $time); end
  initial begin #1 p.suspend(); $display("suspended"); #1 v = 1; #1 v = 2; #1 v = 3;
    $display("resume"); p.resume(); end""",
                                0, ["suspended", "resume", "asked for 3", "on at 4"], ""),
    # Beside logic that generated code runs, whose processes keep their waits.
    "beside_an_island": ("""bit clk; int n; process p; logic [7:0] a, b, c;
  assign b = a + 1; assign c = b ^ 8'h55;
  always_ff @(posedge clk) begin p = process::self(); n <= n + 1; end
  initial begin a = 1; #1 clk = 1; #1 clk = 0; p.suspend(); #1 clk = 1; #1 clk = 0;
    #1 p.resume(); #1 $display("%0d %h", n, c); clk = 1; #1 $display("%0d", n); end""",
                         0, ["1 57", "2"], ""),
    # The changes of an object, before and during a suspension.
    "object_changed_before": ("""class c; int v; endclass
  c o = new; process p;
  initial begin p = process::self(); @(o.v) $display("on at %0d", $time); end
  initial begin #1 o.v = 1; p.suspend(); #1 p.resume(); end""", 0, ["on at 2"], ""),
    "object_changed_during": ("""class c; int v; endclass
  c o = new; process p;
  initial begin p = process::self(); @(o.v) $display("on at %0d", $time); end
  initial begin #1 p.suspend(); #1 o.v = 1; p.resume(); #1 o.v = 2; end""",
                              0, ["on at 3"], ""),
    "killed_while_suspended": ("""process p;
  initial begin p = process::self(); #5 $display("never"); end
  initial begin #1 p.suspend(); p.kill(); $display("%s", p.status().name()); p.resume();
    #9 $display("%s", p.status().name()); end""", 0, ["KILLED", "KILLED"], ""),
    # A run of its own: resumed before its turn, it goes on once.
    "before_its_turn": ("""process p; int n;
  initial begin p = process::self(); #1 n++; $display("on at %0d, %0d", $time, n); end
  initial begin #1; end
  initial begin #0 p.suspend(); #1 p.resume(); p.suspend(); p.resume(); #1; end""",
                        0, ["on at 1, 1"], ""),
    "expect_fails": ("""bit clk, ok; process p;
  initial begin p = process::self();
    expect (@(posedge clk) ok) $display("passed"); else $display("failed");
    $display("on at %0d", $time); end
  initial begin #1 p.suspend(); #1 clk = 1; #1 $display("resume"); p.resume(); end""",
                     0, ["resume", "failed", "on at 3"], ""),
}


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("kirimasim", type=lambda p: str(Path(p).resolve()))
    exe = ap.parse_args().kirimasim
    bad, count = [], 0
    with tempfile.TemporaryDirectory() as folder:
        def run(*args):
            return subprocess.run([exe, *args], cwd=folder, capture_output=True, text=True,
                                  timeout=120, check=False)
        for name, (text, code, lines, error) in CASES.items():
            (Path(folder) / "x.sv").write_text(
                f"`timescale 1ns/1ns\nmodule top;\n  {text}\nendmodule\n")
            (Path(folder) / "x.sir").write_text(run("--dump-sir=1", "x.sv").stdout)
            for tier in ("vm", "native"):
                for model in ("x.sv", "--load-sir=x.sir"):
                    ran = run(f"--tier={tier}", model)
                    count += 1
                    if (ran.returncode != code or ran.stdout.splitlines() != lines
                            or error not in ran.stderr):
                        bad.append(f"{name} {tier} {model}: exit code {ran.returncode}, "
                                   f"{ran.stdout.splitlines()} {ran.stderr[-300:]}")
    for line in bad:
        print(line, file=sys.stderr)
    print(f"suspend and resume: {count} runs, {len(bad)} failed")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
