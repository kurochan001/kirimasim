#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of events as class properties (P5.1:
docs/notes/p5-event-properties-proposal.md; TEST_SUITE.md, "Mechanism
matrix").

  tools/gen_event_property_matrix.py           # writes the files
  tools/gen_event_property_matrix.py --check   # exit 1 if a file differs

The rules (1800-2023 6.8, 15.5): an event property is an event variable of
each object, which gets an event of its own when it is made; triggering
wakes the processes waiting on it, `triggered` holds for the rest of the
time slot; assigning one event variable to another, or copying an object
shallowly, makes both refer to one event.

The axes: how the property is reached (unqualified inside a method,
through a handle, through an associative array of handles, through a
chain of handles) x the operation. Every step happens at a time of its
own, so no two processes meet in one time slot. One more design makes
and drops many objects with events while a process waits on the event
of one that it keeps, so that collections run while that event is held
only by its object. All are simulation tests in tests/suite/proc/.
"""

import argparse
import itertools
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "proc"
PREFIX = "event_property_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

REACHES = ("method", "handle", "assoc", "chain")
OPERATIONS = ("wait", "triggered", "distinct", "assign", "copy")


def source(reach, operation):
    # E(x) names the event of object x as the reach says; in a method the
    # object is this, so only operations on one object use that reach.
    lines = ["class ev; int id; event e; ev next;",
             "  function new(int i); id = i; endfunction",
             "  task wait_own(); @e; endtask",
             "  function void fire_own(); ->e; endfunction",
             "  function bit fired_own(); return e.triggered; endfunction",
             "endclass",
             "module top;", "  ev a, b, c; ev m[int];", "  initial begin",
             "    a = new(1); b = new(2); a.next = b; m[1] = a; m[2] = b;"]
    def E(x):
        if x == "c":
            return "c.e"  # The copy is reached through its own handle.
        return {"handle": f"{x}.e", "assoc": f"m[{x}.id].e",
                "chain": "a.next.e" if x == "b" else f"{x}.e", "method": f"{x}.e"}[reach]
    wait = (lambda x: f"{x}.wait_own();") if reach == "method" else (lambda x: f"@({E(x)});")
    fire = (lambda x: f"{x}.fire_own();") if reach == "method" else (lambda x: f"->{E(x)};")
    fired = (lambda x: f"{x}.fired_own()") if reach == "method" else (lambda x: f"{E(x)}.triggered")
    out = []
    if operation == "wait":
        lines.append(f"    fork begin {wait('b')} $display(\"woken at %0t\", $time); end "
                     f"begin #2 {fire('b')} end join")
        out = ["woken at 2"]
    elif operation == "triggered":
        lines.append(f"    #1 {fire('b')} $display(\"same slot %0d\", {fired('b')});")
        lines.append(f"    #1 $display(\"next slot %0d\", {fired('b')});")
        out = ["same slot 1", "next slot 0"]
    elif operation == "distinct":
        lines.append(f"    fork begin {wait('a')} $display(\"a at %0t\", $time); end "
                     f"begin {wait('b')} $display(\"b at %0t\", $time); end "
                     f"begin #2 {fire('b')} #2 {fire('a')} end join")
        out = ["b at 2", "a at 4"]
    elif operation == "assign":
        lines.append("    a.e = b.e;")
        lines.append(f"    fork begin {wait('a')} $display(\"a at %0t\", $time); end "
                     f"begin #3 {fire('b')} end join")
        out = ["a at 3"]
    else:
        lines.append("    c = new b;")
        lines.append(f"    fork begin {wait('c')} $display(\"copy at %0t\", $time); end "
                     f"begin #3 {fire('b')} end join")
        out = ["copy at 3"]
    lines += ["  end", "endmodule"]
    return lines, out


def collection_source():
    lines = ["class ev; int id; event e; endclass", "module top;", "  ev keep; int got;",
             "  initial begin",
             "    for (int i = 0; i < 20000; i++) begin ev t; t = new; t.id = i; ->t.e; "
             "if (i == 1234) keep = t; end",
             "    fork begin @(keep.e); got = keep.id; end",
             "      begin #1; for (int i = 0; i < 20000; i++) begin ev t; t = new; ->t.e; end "
             "->keep.e; end join",
             "    $display(\"got %0d\", got);", "  end", "endmodule"]
    return lines, ["got 1234"]


def header(name, description):
    return ["/*", f":name: {name}", f":description: {description}", ":tags: proc event class",
            ":type: simulation", ":lrm: 1800-2023 6.8 15.5 8.12", ":oracle: spec", ":spec_check: ai",
            ":fourstate: no", ":nondeterministic: no",
            f":generator: gen_event_property_matrix.py@{VERSION}", ":top_module: top",
            f":expected_stdout: @{name}.expected", "*/",
            "// Generated by tools/gen_event_property_matrix.py; change the generator, not this "
            "file."]


def files():
    out = {}
    for reach, operation in itertools.product(REACHES, OPERATIONS):
        if reach == "method" and operation in ("assign", "copy"):
            continue  # These name two objects' events from outside them.
        name = f"{PREFIX}{operation}_{reach}"
        lines, expected = source(reach, operation)
        where = {"method": "inside a method", "handle": "through a handle",
                 "assoc": "through an associative array of handles",
                 "chain": "through a chain of handles"}[reach]
        text = header(name, f"an event property of a class reached {where}: {operation}") + lines
        out[f"{name}.sv"] = "\n".join(text) + "\n"
        out[f"{name}.expected"] = "\n".join(expected) + "\n"
    name = f"{PREFIX}collection"
    lines, expected = collection_source()
    out[f"{name}.sv"] = "\n".join(header(name, "the event of a kept object outlives collections "
                                               "of many dropped objects with events") + lines) + "\n"
    out[f"{name}.expected"] = "\n".join(expected) + "\n"
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    wanted = files()
    present = {p.name for p in OUT.glob(PREFIX + "*")} if OUT.exists() else set()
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
    return 0


if __name__ == "__main__":
    sys.exit(main())
