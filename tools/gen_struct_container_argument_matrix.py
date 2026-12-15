#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of containers of structures as subroutine
arguments (P5.1: docs/notes/p5-struct-container-arguments-proposal.md;
TEST_SUITE.md, "Mechanism matrix").

  tools/gen_struct_container_argument_matrix.py           # writes the files
  tools/gen_struct_container_argument_matrix.py --check   # exit 1 if a file differs

The rules (1800-2023 13.5, 13.5.2): an input argument is copied in at the
call, an output copied out on return, an inout both; a ref or const ref
argument refers to the actual, so a change either side makes is seen by
the other at once. A queue, dynamic array or associative array of
unpacked structures is such an argument as any other type is.

The axes: the container (a queue, a dynamic array, an associative array
indexed by int) x the direction (input, output, inout, ref, const ref) x
the callee (an automatic function, an automatic task that waits, a static
function where the direction allows it, a class method, a virtual method
called through a base handle). The callee reads the size and the members
and, as its direction allows, writes members and adds an element; a task
given a ref or const ref argument waits while the caller adds an element.
The expected output is computed here by the rules. All are simulation
tests in tests/suite/proc/.
"""

import argparse
import itertools
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "proc"
PREFIX = "struct_argument_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 2

CONTAINERS = ("queue", "dynamic", "assoc")
DIRECTIONS = ("input", "output", "inout", "ref", "const_ref")
CALLEES = ("function", "task", "static_function", "method", "virtual")
START = (5, 6)  # The data of the caller's two elements.


def size(c, name):
    return f"{name}.num()" if c == "assoc" else f"{name}.size()"


def append(c, name, value):
    if c == "queue":
        return f"{name}.push_back(mk({value}));"
    if c == "dynamic":
        return f"begin {name} = new[{name}.size() + 1]({name}); {name}[{name}.size() - 1] = mk({value}); end"
    return f"{name}[{name}.num()] = mk({value});"


def body(c, direction):
    show = f'foreach (a[i]) s += a[i].data; $display("callee %0d %0d", {size(c, "a")}, s);'
    if direction == "input":
        return f"{show} {append(c, 'a', 100)} foreach (a[i]) a[i].data = 0;"
    if direction == "output":
        return " ".join(append(c, "a", v) for v in (1, 2, 3))
    if direction in ("inout",):
        return f"{show} foreach (a[i]) a[i].data += 10;"
    if direction == "ref":
        return f"{show} foreach (a[i]) a[i].data += 10; {append(c, 'a', 50)}"
    return show


def expected(direction, waits_on_caller):
    data = list(START)
    lines = []
    if waits_on_caller:
        data.append(7)
        lines.append(f"callee sees {len(data)}")
    if direction == "output":
        data = [1, 2, 3]
    else:
        lines.append(f"callee {len(data)} {sum(data)}")
        if direction == "input" or direction == "const_ref":
            pass
        elif direction == "inout":
            data = [d + 10 for d in data]
        elif direction == "ref":
            data = [d + 10 for d in data] + [50]
    lines.append(f"caller {len(data)} {sum(data)}")
    return lines


def source(c, direction, callee):
    dims = {"queue": "[$]", "dynamic": "[]", "assoc": "[int]"}[c]
    word = {"input": "input", "output": "output", "inout": "inout", "ref": "ref",
            "const_ref": "const ref"}[direction]
    formal = f"{word} op_t a{dims}"
    refs = direction in ("ref", "const_ref")
    waits_on_caller = callee == "task" and refs
    lines = ["typedef struct { int kind; logic [7:0] data; } op_t;",
             "function automatic op_t mk(int v); op_t x; x.kind = v; x.data = v; return x; "
             "endfunction"]
    code = body(c, direction)
    if callee == "task":
        wait = f'#2; $display("callee sees %0d", {size(c, "a")}); ' if refs else "#2; "
        subroutine = f"  task automatic run({formal}); int s = 0; {wait}{code} endtask"
    elif callee == "static_function":
        subroutine = f"  function void run({formal}); static int s = 0; {code} endfunction"
    else:
        subroutine = f"  function automatic void run({formal}); int s = 0; {code} endfunction"
    call = "run(q);"
    if callee in ("method", "virtual"):
        method = f"function void run({formal}); int s = 0; {code} endfunction"
        if callee == "method":
            lines += ["class holder;", f"  {method}", "endclass"]
            call = "h.run(q);"
        else:
            lines += ["virtual class base;", f"  pure virtual function void run({formal});",
                      "endclass", "class impl extends base;", f"  virtual {method}", "endclass"]
            call = "b.run(q);"
        subroutine = None
    lines += ["module top;", f"  op_t q{dims};"]
    if callee == "method":
        lines.append("  holder h = new;")
    if callee == "virtual":
        lines += ["  base b;", "  impl i = new;"]
    if subroutine:
        lines.append(subroutine)
    fill = " ".join(append(c, "q", v) for v in START)
    lines += ["  initial begin"]
    if callee == "virtual":
        lines.append("    b = i;")
    lines.append(f"    {fill}")
    if waits_on_caller:
        lines.append(f"    fork {call} begin #1; {append(c, 'q', 7)} end join")
    else:
        lines.append(f"    {call}")
    lines += [f'    begin automatic int s = 0; foreach (q[i]) s += q[i].data; '
              f'$display("caller %0d %0d", {size(c, "q")}, s); end',
              "  end", "endmodule"]
    return lines, expected(direction, waits_on_caller)


def header(name, description):
    return ["/*", f":name: {name}", f":description: {description}", ":tags: proc struct arguments",
            ":type: simulation", ":lrm: 1800-2023 13.5 13.5.2 7.10", ":oracle: spec",
            ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
            f":generator: gen_struct_container_argument_matrix.py@{VERSION}",
            ":top_module: top", f":expected_stdout: @{name}.expected", "*/",
            "// Generated by tools/gen_struct_container_argument_matrix.py; change the "
            "generator, not this file."]


def files():
    out = {}
    for c, direction, callee in itertools.product(CONTAINERS, DIRECTIONS, CALLEES):
        if callee == "static_function" and direction in ("ref", "const_ref"):
            continue  # A ref argument needs an automatic subroutine (13.5.2).
        name = f"{PREFIX}{c}_{direction}_{callee}"
        lines, expected_lines = source(c, direction, callee)
        what = {"queue": "a queue", "dynamic": "a dynamic array",
                "assoc": "an associative array"}[c]
        who = {"function": "an automatic function", "task": "an automatic task that waits",
               "static_function": "a static function", "method": "a class method",
               "virtual": "a virtual method through a base handle"}[callee]
        text = header(name, f"{what} of structures as a {direction.replace('_', ' ')} "
                      f"argument of {who}") + lines
        out[f"{name}.sv"] = "\n".join(text) + "\n"
        out[f"{name}.expected"] = "\n".join(expected_lines) + "\n"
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
