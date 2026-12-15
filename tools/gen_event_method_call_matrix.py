#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix tests of waits whose expression calls a method or
a function that reads the fields of objects, of TEST_SUITE.md ("Mechanism
matrix"), in tests/suite/sched/.

  tools/gen_event_method_call_matrix.py           # writes the files
  tools/gen_event_method_call_matrix.py --check   # exit 1 if a file differs from what it would write

An event expression may call a function, a method of an object or a
built-in method; a change of a field of an object or of an element that
the call reads makes the expression be evaluated again (9.4.2;
SCHEDULER_SPEC.md 9.1). A wait condition is evaluated again the same way
(9.4.3). So a wait whose expression calls a method that reads a field
wakes when the field changes, as a wait on the field itself does.

The axes: the wait (an event control on the value, a posedge of a
comparison, a wait condition); the call (a method of the object, a
virtual method through a handle of the base class, a method that calls
another, a method that calls a virtual method, a method that reads a
field of another object, a static method that reads a static property, a
function given the handle); and where the wait is (a fork branch of the
module, a task of a class given the handle). Each test changes the field
that the call reads to 7, once, and prints how many times the wait ended:
1. 9.4.2 allows only methods that are not virtual in these expressions:
a call of a virtual method is slang's error (since slang ee345d42), and
a method that is not virtual may call one.

The expected outputs follow from the rules above, computed below.
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / "tests" / "suite" / "sched"
PREFIX = "event_method_call_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 2

# (name, the classes and functions, the handles, the expression with {h}
# for the handle, the handle, the change)
CALLS = [
    ("method",
     ["class C;", "  int n;", "  function int get();", "    return n;", "  endfunction",
      "endclass"],
     ["C c = new;"], "{h}.get()", "c", "c.n = 7;"),
    ("virtual_method",
     ["class B;", "  int n;", "  virtual function int get();", "    return 0;", "  endfunction",
      "endclass", "class D extends B;", "  virtual function int get();", "    return n;",
      "  endfunction", "endclass"],
     ["D d = new;", "B c = d;"], "{h}.get()", "c", "d.n = 7;"),
    ("method_calls_virtual",
     ["class B;", "  int n;", "  virtual function int get();", "    return 0;", "  endfunction",
      "  function int outer();", "    return get() + 1;", "  endfunction", "endclass",
      "class D extends B;", "  virtual function int get();", "    return n;", "  endfunction",
      "endclass"],
     ["D d = new;", "B c = d;"], "{h}.outer() - 1", "c", "d.n = 7;"),
    ("method_calls_method",
     ["class C;", "  int n;", "  function int get();", "    return n;", "  endfunction",
      "  function int outer();", "    return get() + 1;", "  endfunction", "endclass"],
     ["C c = new;"], "{h}.outer() - 1", "c", "c.n = 7;"),
    ("other_object",
     ["class P;", "  int n;", "endclass", "class C;", "  P peer = new;",
      "  function int get();", "    return peer.n;", "  endfunction", "endclass"],
     ["C c = new;"], "{h}.get()", "c", "c.peer.n = 7;"),
    ("static_method",
     ["class C;", "  static int s;", "  static function int get();", "    return s;",
      "  endfunction", "endclass"],
     ["C c = new;"], "C::get()", "c", "C::s = 7;"),
    ("function_of_handle",
     ["class C;", "  int n;", "endclass", "function automatic int rd(C x);", "  return x.n;",
      "endfunction"],
     ["C c = new;"], "rd({h})", "c", "c.n = 7;"),
]
# (name, the statement with {e} for the expression, what it waits for)
WAITS = [
    ("value", "@({e});", "a change of the value"),
    ("posedge", "@(posedge (({e}) == 7));", "a posedge of a comparison"),
    ("condition", "wait (({e}) == 7);", "a wait condition"),
]
# (name, what the description calls it)
PLACES = [("module", "in a fork branch of the module"),
          ("class_task", "in a task of a class given the handle")]


# Calls that 9.4.2 does not allow in these expressions, with slang's error.
ILLEGAL = {"virtual_method": "virtual method 'get' cannot be called from an event or wait control"}


def header(name, description, error=None):
    tail = ([f":should_fail_because: {description}", f":expected_error: {error}"] if error else
            [":top_module: top", f":expected_stdout: @{name}.expected"])
    return [
        "/*",
        f":name: {name}",
        f":description: {description}",
        ":tags: sched class" + (" error" if error else ""),
        ":type: " + ("elaboration" if error else "simulation"),
        ":lrm: 1800-2023 9.4.2 9.4.3",
        ":oracle: spec",
        ":spec_check: ai",
        ":fourstate: no",
        ":nondeterministic: no",
        f":generator: gen_event_method_call_matrix.py@{VERSION}",
        ":issue: 165",
        *tail,
        "*/",
        "// Generated by tools/gen_event_method_call_matrix.py; change the generator, "
        "not this file.",
        "`timescale 1ns/1ns",
    ]


def case(call, wait, place):
    cname, decls, handles, expr, handle, change = call
    wname, statement, waited = wait
    pname, where = place
    name = f"{PREFIX}{wname}_{cname}_{pname}"
    lines = ["module top;"] + [f"  {d}" for d in decls]
    htype = handles[-1].split()[0]
    if pname == "class_task":
        lines += ["  class W;", f"    task run({htype} h);",
                  f"      {statement.format(e=expr.format(h='h'))}", "    endtask", "  endclass",
                  "  W w = new;"]
        body = f"w.run({handle});"
    else:
        body = statement.format(e=expr.format(h=handle))
    lines += [f"  {h}" for h in handles]
    lines += ["  int hits;", "  initial begin", "    #1;", "    fork",
              f"      begin {body} hits++; end", "    join_none", f"    #1 {change}",
              f"    #1 $display(\"{cname}: hits=%0d\", hits);", "    $finish;", "  end",
              "endmodule"]
    if cname in ILLEGAL:
        description = (f"{waited} on {expr.format(h=handle)} {where}: a virtual method is not "
                       "allowed in the expression")
        # slang reports at the call; the header has as many lines whatever
        # the error says.
        call = expr.format(h="h" if pname == "class_task" else handle)
        at = next(i for i, line in enumerate(lines) if call in line)
        row = len(header(name, description, "-")) + at + 1
        error = f"{row}:{lines[at].index(call) + 1}: error: {ILLEGAL[cname]}"
        return name, header(name, description, error) + lines, None
    description = (f"{waited} on {expr.format(h=handle)} {where}: a change of the field the "
                   "call reads ends the wait")
    return name, header(name, description) + lines, [f"{cname}: hits=1"]


def files():
    out = {}
    for call in CALLS:
        for wait in WAITS:
            for place in PLACES:
                name, text, expected = case(call, wait, place)
                out[f"{name}.sv"] = "\n".join(text) + "\n"
                if expected is not None:
                    out[f"{name}.expected"] = "\n".join(expected) + "\n"
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    bad = 0
    for name, text in files().items():
        path = OUT / name
        if args.check:
            if not path.exists() or path.read_text(encoding="utf-8") != text:
                print("gen_event_method_call_matrix: "
                      f"{path.relative_to(OUT.parent.parent.parent)} is out of date; run "
                      "tools/gen_event_method_call_matrix.py", file=sys.stderr)
                bad += 1
        else:
            path.write_text(text, encoding="utf-8")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
