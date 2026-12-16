#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Exercise exported SystemVerilog tasks that wait while their C callers are suspended.

Each scenario runs on both tiers, from source and from saved SIR. It checks that
other processes advance while a C frame waits, that the C frame resumes in the
calling process with its locals, and the disable protocol of IEEE 1800-2023 35.9
(RUNTIME_ABI 9.6): status one and svIsDisabledState() for a disabled import,
status zero for a disabled export, and a fatal error when C breaks the protocol.
"""
import argparse
import itertools
from pathlib import Path
import subprocess
import tempfile

LEAF = """module leaf #(parameter int ID = 1);
  timeunit 1ns; timeprecision 1ns;
  import "DPI-C" context task drive(input int n, input int gap, input int mode, inout int acc);
  import "DPI-C" context task drive_peer(input string peer, input int gap, inout int acc);
  import "DPI-C" context task await_go(output int stamp);
  import "DPI-C" context task drive_twice(input int gap, inout int acc);
  import "DPI-C" function int last_status();
  import "DPI-C" function int last_disabled();
  export "DPI-C" step_sv = task step;
  export "DPI-C" await_go_sv = task wait_go;
  export "DPI-C" twice_sv = task twice;
  event go;
  int entries;
  task automatic step(input int gap, inout int acc);
    entries++;
    #gap;
    acc = acc * 3 + ID + int'($time);
    $display("%0t step %0d acc=%0d", $time, ID, acc);
  endtask
  task automatic wait_go(output int stamp);
    @(go);
    stamp = int'($time);
  endtask
  task automatic twice(input int gap, inout int acc);
    drive(2, gap, 0, acc);
  endtask
endmodule
"""


def top(body, extra=""):
    return LEAF + f"""module top;
  timeunit 1ns; timeprecision 1ns;
  leaf #(.ID(1)) a();
  leaf #(.ID(2)) b();
  int acc, x, y, stamp;
  process p;
  initial begin
{body}
  end
{extra}
endmodule
"""


def after(tag="after"):
    return (f'    $display("%0t {tag} acc=%0d status=%0d disabled=%0d entries=%0d", $time, acc,'
            ' a.last_status(), a.last_disabled(), a.entries);')


def interrupted(mode, how):
    """A drive of five 10 ns steps from acc=1, interrupted at 25 ns."""
    if how == "block":
        body = f"""    acc = 1;
    fork
      begin : blk a.drive(5, 10, {mode}, acc); $display("not reached"); end
      #25 disable blk;
    join
{after()}"""
    else:
        body = f"""    acc = 1;
    fork
      begin p = process::self(); a.drive(5, 10, {mode}, acc); $display("not reached"); end
      #25 p.kill();
    join
{after()}"""
    return top(body)


STEPS_TO_25 = "10 step 1 acc=14\n20 step 1 acc=63\n"

# name: (design, exit code, stdout, text the stderr must contain)
SCENARIOS = {
    # Other processes advance while the C frame waits in the export.
    "serial": (top("""    acc = 1; a.drive(3, 5, 0, acc);
    $display("%0t done acc=%0d entries=%0d", $time, acc, a.entries);""",
                   '  initial repeat (3) #4 $display("%0t tick", $time);'),
               0, "4 tick\n5 step 1 acc=9\n8 tick\n10 step 1 acc=38\n12 tick\n15 step 1 acc=130\n"
                  "15 done acc=130 entries=3\n", ""),
    # Two suspended C frames in two processes.
    "parallel": (top("""    x = 1; y = 2;
    fork a.drive(2, 3, 0, x); b.drive(2, 5, 0, y); join
    $display("%0t done x=%0d y=%0d", $time, x, y);"""),
                 0, "3 step 1 acc=7\n5 step 2 acc=13\n6 step 1 acc=28\n10 step 2 acc=51\n"
                    "10 done x=28 y=51\n", ""),
    # The export waits for an event that another process triggers.
    "event": (top("""    fork a.await_go(stamp); #9 -> a.go; join
    $display("%0t done stamp=%0d", $time, stamp);"""),
              0, "9 done stamp=9\n", ""),
    # C selects another instance's scope for the waiting export.
    "peer": (top("""    acc = 4; a.drive_peer("top.b", 6, acc);
    $display("%0t done acc=%0d a=%0d b=%0d", $time, acc, a.entries, b.entries);"""),
             0, "6 step 2 acc=20\n6 done acc=20 a=0 b=1\n", ""),
    # A waiting export calls an import task whose export waits in turn.
    "nested": (top("""    acc = 1; a.drive_twice(4, acc);
    $display("%0t done acc=%0d entries=%0d", $time, acc, a.entries);"""),
               0, "4 step 1 acc=8\n8 step 1 acc=33\n8 done acc=33 entries=2\n", ""),
    # Disabling a block that encloses the import: C sees status one and the
    # disabled state, returns one, and no output is copied.
    "disable_block": (interrupted(0, "block"), 0,
                      STEPS_TO_25 + "25 after acc=1 status=1 disabled=1 entries=3\n", ""),
    "kill": (interrupted(0, "kill"), 0,
             STEPS_TO_25 + "25 after acc=1 status=1 disabled=1 entries=3\n", ""),
    # Disabling the exported task itself: C sees status zero, the import is
    # not disabled, and C goes on to its next call.
    "disable_export": (top("""    acc = 1;
    fork a.drive(4, 10, 0, acc); #25 disable a.step; join
""" + after()),
                       0, STEPS_TO_25 + "35 step 1 acc=225\n35 after acc=225 status=0 disabled=0 entries=4\n",
                       ""),
    # $finish with a C frame suspended: final procedures run, and the frame is
    # unwound in the disabled state afterwards, as the Context is torn down.
    "finish": (top("""    acc = 1;
    fork a.drive(5, 10, 0, acc); #25 $finish; join
    $display("not reached");""",
                   '  final $display("%0t final status=%0d disabled=%0d entries=%0d", $time,'
                   ' a.last_status(), a.last_disabled(), a.entries);'),
               0, STEPS_TO_25 + "25 final status=0 disabled=0 entries=3\n", "$finish at 25 ns"),
    # Breaking the protocol is fatal.
    "zero_after_disable": (interrupted(1, "block"), 1, STEPS_TO_25, "did not return one after disable"),
    "export_after_disable": (interrupted(2, "kill"), 1, STEPS_TO_25, "called another export while disabled"),
}


def run(exe, root, *args):
    return subprocess.run([exe, "--cache-dir=cache", *map(str, args)], cwd=root, timeout=90,
                          text=True, capture_output=True)


def disable_cases():
    """IEEE 35.9: identify which foreign frames are disabled, independently of timing."""
    for boundary, wait, extra in (("sync", "", ""), ("resumable", "", "#1;"),
                                  ("delayed", "#1;", "")):
        for target, statement in (("block", "disable transaction;"), ("self", "disable step;"),
                                  ("kill", "owner.kill();"), ("normal", "")):
            for nested in (False, True):
                name = f"{boundary}_{target}_{'nested' if nested else 'direct'}"
                call = "drive_twice(1, data);" if nested else "drive(1, 1, 0, data);"
                source = f"""module top;
  timeunit 1ns; timeprecision 1ns;
  import "DPI-C" context task drive(input int n, gap, mode, inout int data);
  import "DPI-C" context task drive_twice(input int gap, inout int data);
  import "DPI-C" function int last_status();
  import "DPI-C" function int last_disabled();
  export "DPI-C" step_sv = task step;
  export "DPI-C" twice_sv = task twice;
  export "DPI-C" await_go_sv = task other;
  process owner;
  int value = 7;
  task automatic other(output int stamp); {extra} stamp = 0; endtask
  task automatic twice(input int gap, inout int data);
    drive(1, gap, 0, data);
  endtask
  task automatic step(input int gap, inout int data);
    data = 99;
    {wait} {statement}
    data = 42;
  endtask
  initial begin
    owner = process::self();
    begin : transaction
      int data;
      data = value;
      {call}
      value = data;
      $display("continued");
    end
    $display("outside");
  end
  initial #5 $display("value=%0d status=%0d disabled=%0d", value, last_status(), last_disabled());
endmodule
"""
                stopped = int(target in ("block", "kill"))
                expected = "" if stopped else "continued\n"
                if target != "kill":
                    expected += "outside\n"
                value = 42 if target == "normal" else 7
                expected += f"value={value} status={stopped} disabled={stopped}\n"
                yield name, source, expected, boundary != "sync"


def check_disable(exe, lib, root):
    checked = 0
    for name, source, expected, can_wait in disable_cases():
        sv = root / (name + ".sv")
        sv.write_text(source)
        dump = run(exe, root, "--dump-sir=1", sv)
        assert dump.returncode == 0 and ("wait.dpi" in dump.stdout) == can_wait, (name, dump.stderr)
        sir = sv.with_suffix(".sir")
        sir.write_text(dump.stdout)
        for tier, form in itertools.product(("vm", "native"), (sv, "--load-sir=" + sir.name)):
            r = run(exe, root, "--tier=" + tier, "-sv_lib", lib, form)
            assert (r.returncode, r.stdout) == (0, expected), (name, tier, form, r.returncode,
                                                              r.stdout, expected, r.stderr)
            checked += 1
    print(f"checked {checked} DPI disable runs")


def check(exe, lib, root):
    check_disable(exe, lib, root)
    checked = 0
    for name, (sv_text, code, stdout, diagnostic) in SCENARIOS.items():
        sv = root / (name + ".sv")
        sv.write_text(sv_text)
        dump = run(exe, root, "--dump-sir=1", sv)
        assert dump.returncode == 0, (name, dump.stderr)
        assert "wait.dpi" in dump.stdout, name
        saved_file = root / (name + ".sir")
        saved_file.write_text(dump.stdout)
        saved = "--load-sir=" + saved_file.name
        for tier, form in itertools.product(("vm", "native"), (sv, saved)):
            r = run(exe, root, "--tier=" + tier, "-sv_lib", lib, form)
            assert (r.returncode, r.stdout) == (code, stdout), (name, tier, form, r.returncode, r.stdout,
                                                                r.stderr)
            assert diagnostic in r.stderr, (name, tier, form, r.stderr)
            if code == 0:
                assert ": error" not in r.stderr and ": fatal" not in r.stderr, (name, tier, form, r.stderr)
            checked += 1
    print(f"checked {len(SCENARIOS)} scenarios in {checked} runs")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--kirimasim", type=Path, required=True)
    p.add_argument("--library", type=Path, required=True)
    args = p.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        check(args.kirimasim.resolve(), args.library.resolve().with_suffix(""), Path(tmp))
