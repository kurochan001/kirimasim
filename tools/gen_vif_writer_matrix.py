#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix tests of writes through virtual interfaces in
always_comb, always_latch and always_ff (TEST_SUITE.md, "Mechanism matrix")
in tests/suite/proc/.

  tools/gen_vif_writer_matrix.py           # writes the files
  tools/gen_vif_writer_matrix.py --check   # exit 1 if a file differs

The rules (1800-2023 9.2.2.2, 9.2.2.2.1, 9.2.2.4, 25.9; SCHEDULER_SPEC.md 6.3
and 6.4, amended 2026-12-20, #326): no other process writes a variable on the
left side of these procedures. A write through a virtual interface is of the
instance that the handle holds when it runs, so a process that writes the
same member of another instance breaks no rule. A variable that the block
reads by the name of its instance is in the sensitivity of always_comb and
always_latch, also when the block writes that member through a handle.

One file for each procedure and each way the other process writes (OTHERS).
In it one module for each handle (HANDLES) x way to write through it (WAYS) x
whether the block reads the other instance by its name. Each module takes
these steps and prints the members of both instances after each, and what the
block has read:

1. the block writes a + 1 to instance b1, the other process writes 7 to b2;
2. the handle changes to b2 and a changes: the block writes to b2;
3. the other process writes 3 to b2: an ordinary write, which wakes a block
   that reads b2 by its name, and the block writes its own value again;
4. the handle changes back.

Two more files, for always_comb and always_latch, have the statements that read
and write the member in one (UPDATES), each for every handle. The block then
reads the member through the handle, which is no part of the sensitivity only
because the statement writes it, and another process writes the array of both
instances by their names. The block runs when a changes, and not when the
other process writes b1 after that.

The model in steps() gives the expected output. Verilator 5.054 was run on
the programs of issue 326.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SUITE = ROOT / "tests" / "suite" / "proc"
PREFIX = "vif_writer_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

PROCEDURES = {"comb": "always_comb begin {body} end",
              "latch": "always_latch if (on) begin {body} end",
              "ff": "always_ff @(posedge clk) begin {body} end"}

# name: the declaration, the handle, how it changes to instance {i}.
HANDLES = {"variable": ("virtual bus x = b1;", "x", "x = {i};"),
           "element": ("virtual bus h[2] = '{b2, b1};", "h[1]", "h[1] = {i};"),
           "object": ("holder o = new(b1);", "o.b", "o.b = {i};"),
           "modport": ("virtual bus.tb m = b1;", "m", "m = {i};")}

# name: the member, and the statement that writes X through the handle H.
WAYS = {"member": ("v", "H.v = X;"),
        "bits": ("v", "H.v[15:0] = 16'(X);"),
        "array element": ("w[1]", "H.w[1] = X;"),
        "whole array": ("w[1]", "H.w = '{0, X};"),
        "structure member": ("s.n", "H.s.n = X;"),
        "nonblocking": ("v", "H.v <= X;"),
        "output argument": ("v", "give(H.v, X);"),
        "reference": ("v", "put(H.v, X);"),
        "function": ("v", "H.set(X);"),
        "method": ("v", "o.store(X);"),
        "method that calls": ("v", "o.pass(X);")}

# name: what the other process is, its declarations, and the statement that
# makes it write N to the member L of b2.
OTHERS = {"name": ("names the instance", "", "b2.L = N;"),
          "handle": ("has a handle of its own", "", "y.L = N;"),
          "function": ("calls a function", "function void low(int n); y.L = n; endfunction",
                       "low(N);"),
          "task": ("calls a task", "task low(int n); y.L = n; endtask", "low(N);"),
          "comb": ("is an always_comb with a handle", "always_comb y.L = c;", "c = N;"),
          "comb_name": ("is an always_comb that names the instance", "always_comb b2.L = c;",
                        "c = N;")}

# name: the statement, and the array {3, 1} after it.
UPDATES = {"sort": ("H.w.sort();", (1, 3)),
           "reverse": ("H.w.reverse();", (1, 3)),
           "sort with a key": ("H.w.sort(e) with (-e);", (3, 1)),
           "increment": ("H.w[0]++;", (4, 1)),
           "compound": ("H.w[1] += 5;", (3, 6)),
           "swap": ("{H.w[0], H.w[1]} = {H.w[1], H.w[0]};", (1, 3)),
           "memory": ('$readmemh("in.mem", H.w);', (10, 11)),
           "function": ("H.w[0] = H.first() + 1;", (4, 1)),
           "method": ("H.w[0] = o.first() + 1;", (4, 1)),
           "method that calls": ("H.w[0] = o.pass_first() + 1;", (4, 1)),
           "scan": ('void\'($sscanf("8 9", "%d %d", H.w[0], H.w[1]));', (8, 9))}

SHARED = ["interface bus;", "  int v;", "  int w[2];", "  struct { int n; byte t; } s;",
          "  function void set(int n); v = n; endfunction",
          "  function int first(); return w[0]; endfunction",
          "  modport tb(ref v, ref w, ref s, import set, first);", "endinterface",
          "function automatic void give(output int r, input int n); r = n; endfunction",
          "function automatic void put(ref int r, input int n); r = n; endfunction",
          "class holder;", "  virtual bus b;", "  function new(virtual bus x); b = x; endfunction",
          "  function void store(int n); b.v = n; endfunction",
          "  function void pass(int n); b.set(n); endfunction",
          "  function int first(); return b.w[0]; endfunction",
          "  function int pass_first(); return b.first(); endfunction", "endclass"]


def applies(way, handle):
    """The methods are those of the object."""
    return handle == "object" or not way.startswith("method")


def steps(procedure, named):
    """The members of b1 and b2 and what the block has read, after each step."""
    b1, b2, out = 0, 0, []
    b1, b2 = 5, 7
    out.append((b1, b2))
    b2 = 9
    out.append((b1, b2))
    b2 = 9 if named else 3
    out.append((b1, b2))
    b1 = 11
    out.append((b1, b2))
    return [f"{x} {y}" + (f" {y}" if named else "") for x, y in out]


def module(name, procedure, other, handle, way, named):
    member, write = WAYS[way]
    declared, text, change = HANDLES[handle]
    _, items, act = OTHERS[other]
    body = write.replace("H", text).replace("X", "a + 1")
    if named:
        body += f" seen = b2.{member};"
    act = act.replace("L", member)
    clock = " #1 clk = 1; #1 clk = 0;" if procedure == "ff" else ""
    label = f"{handle}, {way}" + (", named" if named else "")
    show = (f'#1 $display("%0d %0d{" %0d" if named else ""}", b1.{member}, b2.{member}'
            f'{", seen" if named else ""});')
    lines = [f"module {name}(input bit go);", "  bus b1(), b2();", f"  {declared}",
             "  virtual bus y = b2;", "  int a, c, seen;", "  bit clk, on = 1;"]
    if items:
        lines.append("  " + items.replace("L", member))
    lines += ["  " + PROCEDURES[procedure].format(body=body),
              "  initial begin", "    wait (go);", f'    $display("{label}");',
              f"    a = 4; {act.replace('N', '7')}{clock} {show}",
              f"    {change.format(i='b2')} a = 8;{clock} {show}",
              f"    {act.replace('N', '3')} {show}",
              f"    {change.format(i='b1')} a = 10;{clock} {show}", "  end", "endmodule"]
    return lines, [label, *steps(procedure, named)]


def update_module(name, procedure, handle, update):
    declared, text, _ = HANDLES[handle]
    statement, after = UPDATES[update]
    body = f"if (a != 0) begin {statement.replace('H', text)} seen = {text}.w[0]; n++; end"
    show = '#1 $display("%0d %0d, %0d %0d, %0d %0d", b1.w[0], b1.w[1], b2.w[0], b2.w[1], seen, n);'
    label = f"{handle}, {update}"
    x, y = after
    return [f"module {name}(input bit go);", "  bus b1(), b2();", f"  {declared}",
            "  int a, seen, n;", "  bit on = 1;",
            "  " + PROCEDURES[procedure].format(body=body), "  initial begin", "    wait (go);",
            f'    $display("{label}");', "    b1.w = '{3, 1}; b2.w = '{6, 5};",
            f"    #1 a = 1; {show}", f"    b1.w[0] = 40; b2.w[0] = 50; {show}", "  end",
            "endmodule"], [label, f"{x} {y}, 6 5, {x} 1", f"40 {y}, 50 5, {x} 1"]


def update_design(procedure):
    modules, places, expected = [], [], []
    for handle in HANDLES:
        for update in UPDATES:
            if not applies(update, handle):
                continue
            k = len(places)
            lines, out = update_module(f"m{k}", procedure, handle, update)
            modules += lines
            places.append(f"  m{k} u{k}(go[{k}]);")
            expected += out
    top = ["module top;", f"  bit [{len(places) - 1}:0] go;", *places, "  int fd;",
           "  initial begin", '    fd = $fopen("in.mem", "w"); $fdisplay(fd, "a b"); $fclose(fd);',
           f"    for (int i = 0; i < {len(places)}; i++) begin go[i] = 1; #20; end", "  end",
           "endmodule"]
    return SHARED + modules + top, expected


def design(procedure, other):
    modules, places, expected = [], [], []
    for handle in HANDLES:
        for way in WAYS:
            # slang takes no port of a modport as a ref argument.
            if not applies(way, handle) or (way == "reference" and handle == "modport"):
                continue
            for named in (False, True) if procedure != "ff" else (False,):
                k = len(places)
                lines, out = module(f"m{k}", procedure, other, handle, way, named)
                modules += lines
                places.append(f"  m{k} u{k}(go[{k}]);")
                expected += out
    top = ["module top;", f"  bit [{len(places) - 1}:0] go;", *places,
           f"  initial for (int i = 0; i < {len(places)}; i++) begin go[i] = 1; #20; end",
           "endmodule"]
    return SHARED + modules + top, expected


def files():
    out = {}
    for procedure in PROCEDURES:
        cases = [(other, f"writes through a virtual interface, and another process, which {what}, "
                  "writes the same member of another instance", design(procedure, other))
                 for other, (what, _, _) in OTHERS.items()]
        if procedure != "ff":
            cases.append(("update", "reads and writes an array through a virtual interface in one "
                          "statement, and another process writes it by name",
                          update_design(procedure)))
        for other, what, (lines, expected) in cases:
            name = f"{PREFIX}{procedure}_{other}"
            header = ["/*", f":name: {name}", f":description: always_{procedure} {what}",
                      ":tags: proc interface", ":type: simulation",
                      ":lrm: 1800-2023 25.9 9.2.2.2 9.2.2.2.1 9.2.2.4", ":issue: 326",
                      ":oracle: spec", ":spec_check: ai", ":fourstate: no",
                      ":nondeterministic: no",
                      f":generator: gen_vif_writer_matrix.py@{VERSION}", ":top_module: top",
                      f":expected_stdout: @{name}.expected", "*/",
                      "// Generated by tools/gen_vif_writer_matrix.py; change the generator, not "
                      "this file."]
            out[f"{name}.sv"] = "\n".join(header + lines) + "\n"
            out[f"{name}.expected"] = "\n".join(expected) + "\n"
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    wanted = files()
    present = {p.name for p in SUITE.glob(PREFIX + "*")} if SUITE.exists() else set()
    stale = []
    for name, text in wanted.items():
        path = SUITE / name
        if not path.exists() or path.read_text() != text:
            stale.append(path)
            if not args.check:
                path.write_text(text)
    for name in sorted(present - set(wanted)):
        stale.append(SUITE / name)
        if not args.check:
            (SUITE / name).unlink()
    if args.check and stale:
        for path in stale:
            print(f"out of date: {path.relative_to(ROOT)}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
