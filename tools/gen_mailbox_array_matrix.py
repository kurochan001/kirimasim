#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of mailbox messages with fixed-size arrays
(TEST_SUITE.md, "Mechanism matrix").

  tools/gen_mailbox_array_matrix.py           # writes the files
  tools/gen_mailbox_array_matrix.py --check   # exit 1 if a file differs

The rules (1800-2023 7.4, 7.6, 15.4; SIR_SPEC.md 4.2 and 7.8): put takes a
copy of a message of any type, get and peek assign it to a variable of the
type, the try forms return 0 and leave the variable when there is none, and
messages leave in the order in which they came. A message that is an array,
or a structure with arrays as members, keeps every element, with its x and z
bits and its index.

The axes: the type of the message x the target of get and peek. Each design
puts what a variable, a function, an element and a pattern give, changes the
variable and the element afterwards, takes the messages by each method, and
waits for one more. All are simulation tests in tests/suite/proc/.
"""

import argparse
import itertools
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "proc"
PREFIX = "mailbox_arrays_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

# What a message is, its type, the statement that gives `m` the value n, a
# pattern of the value n, the format and the expressions that show `T`, and
# what they print for n.
MESSAGES = {
    "member": ("a structure with an array of four states",
               ["typedef struct { int n; logic [4:0] a[3]; string s; } msg_t;"],
               "m.n = n; m.a = '{5'(n), 5'bx, 5'b1z0x1}; m.s = $sformatf(\"s%0d\", n);",
               "'{{{n}, '{{5'd{n}, 5'bx, 5'b1z0x1}}, \"s{n}\"}}",
               "%0d %b %b %b %s", "T.n, T.a[0], T.a[1], T.a[2], T.s",
               lambda n: f"{n} {n:05b} xxxxx 1z0x1 s{n}"),
    "descending": ("a structure with an array whose indices fall",
                   ["typedef struct { bit b; logic signed [7:0] a[4:2]; } msg_t;"],
                   "m.b = n[0]; m.a[4] = 8'(-n); m.a[3] = 8'(n + 1); m.a[2] = -1;",
                   "'{{1'({n}), '{{-{n}, {n} + 1, -1}}}}",
                   "%b %0d %0d %0d", "T.b, T.a[4], T.a[3], T.a[2]",
                   lambda n: f"{n & 1} {-n} {n + 1} -1"),
    "two_dimensions": ("a structure with an array of two dimensions",
                       ["typedef struct { int a[2][2:0]; bit k; } msg_t;"],
                       "m.k = n[1]; foreach (m.a[i, j]) m.a[i][j] = 100 * n + 10 * i + j;",
                       "'{{'{{'{{{n}02, {n}01, {n}00}}, '{{{n}12, {n}11, {n}10}}}}, 1'({n} >> 1)}}",
                       "%0d %0d %0d %0d %0d", "T.a[0][0], T.a[0][2], T.a[1][0], T.a[1][1], T.k",
                       lambda n: f"{n}00 {n}02 {n}10 {n}11 {n >> 1 & 1}"),
    "wide": ("a structure with an array of vectors wider than 64 bits",
             ["typedef struct { logic [69:0] a[2]; } msg_t;"],
             "m.a[0] = 70'(n) << 66; m.a[1] = {{35{2'bx1}}};",
             "'{{'{{70'd{n} << 66, {{35{{2'bx1}}}}}}}}",
             "%h %h", "T.a[0], T.a[1]", lambda n: f"{(n << 66) % 2**70:018x} {'X' * 18}"),
    "single": ("a structure with an array of one element",
               ["typedef struct { string s; int a[1]; } msg_t;"],
               "m.s = $sformatf(\"s%0d\", n); m.a[0] = n;", "'{{\"s{n}\", '{{{n}}}}}",
               "%s %0d", "T.s, T.a[0]", lambda n: f"s{n} {n}"),
    "nested": ("a structure with a queue and a structure that has an array",
               ["typedef struct { byte a[2]; int k; } part_t;",
                "typedef struct { int q[$]; part_t p; shortint c[1:0]; } msg_t;"],
               "m.p = '{'{n, 1}, n}; m.q = '{n, n}; m.c = '{n, 3};",
               "'{{'{{{n}, {n}}}, '{{'{{{n}, 1}}, {n}}}, '{{{n}, 3}}}}",
               "%0d %0d %0d %0d %0d %0d", "T.p.a[0], T.p.a[1], T.p.k, T.q.size(), T.c[1], T.c[0]",
               lambda n: f"{n} 1 {n} 2 {n} 3"),
    "enumeration": ("a structure with arrays of an enumeration and of a packed structure",
                    ["typedef enum logic [1:0] { RED, GREEN, BLUE, WHITE } color_t;",
                     "typedef struct packed { bit [2:0] x; logic y; } bits_t;",
                     "typedef struct { color_t a[2]; bits_t b[2]; } msg_t;"],
                    "m.a[0] = color_t'(n); m.a[1] = BLUE; m.b = '{'{3'(n), 1'bz}, '{7, 1'b1}};",
                    "'{{'{{color_t'({n}), BLUE}}, '{{'{{3'd{n}, 1'bz}}, '{{7, 1'b1}}}}}}",
                    "%s %s %0d %b %b", "T.a[0].name(), T.a[1].name(), T.b[0].x, T.b[0].y, T.b[1]",
                    lambda n: f"{('RED', 'GREEN', 'BLUE', 'WHITE')[n % 4]} BLUE {n} z 1111"),
    "array": ("an array", ["typedef int msg_t[3];"], "m = '{n, -n, 7};", "'{{{n}, -{n}, 7}}",
              "%0d %0d %0d", "T[0], T[1], T[2]", lambda n: f"{n} {-n} 7"),
    "grid": ("an array of two dimensions", ["typedef logic [3:0] msg_t[1:0][2];"],
             "m = '{'{4'(n), 4'bx}, '{4'bz, 4'(n + 1)}};",
             "'{{'{{4'd{n}, 4'bx}}, '{{4'bz, 4'd{n} + 4'd1}}}}",
             "%0d %b %b %0d", "T[1][0], T[1][1], T[0][0], T[0][1]",
             lambda n: f"{n} xxxx zzzz {n + 1}"),
}

# The target of get and peek: declarations of the module, of the block, and
# the expression.
TARGETS = {
    "variable": (["msg_t x;"], [], "x"),
    "automatic": ([], ["automatic msg_t x;"], "x"),
    "element": (["msg_t a[2];", "int i = 1;"], [], "a[i]"),
    "queue": (["msg_t a[$];"], ["a.push_back(made(8)); a.push_back(made(8));"], "a[1]"),
    "map": (["msg_t a[string];"], [], 'a["k"]'),
    "member": (["struct { int number; msg_t p; } w;"], [], "w.p"),
    "queue_member": (["struct { int number; msg_t p; } w[$];"],
                     ["w.push_back('{7, made(8)}); w.push_back('{7, made(8)});"], "w[$].p"),
    "property": (["class holder; msg_t v; endclass", "holder o = new;"], [], "o.v"),
}


def design(kind, target):
    """A program that sends the values 1 to 5, and what it prints."""
    _, types, make, pattern, fmt, shown, printed = MESSAGES[kind]
    declared, local, at = TARGETS[target]
    show = f'"{fmt}", {shown.replace("T", at)}'
    held = target != "property"  # The mailbox is a variable or a property.
    box = "box" if held else "p.box"
    body = [*local, "y = made(1);", f"{box}.put(y);", "y = made(6);", f"{box}.put(made(2));",
            "e[1] = made(3);", f"r = {box}.try_put(e[1]);", "e[1] = made(6);",
            f"{box}.put({pattern.format(n=4)});", f'$display("num %0d %0d", {box}.num(), r);']
    out = ["num 4 1"]
    for call, n, left in ((f"{box}.peek({at});", 1, 4), (f"{box}.get({at});", 1, 3),
                          (f"r = {box}.try_peek({at});", 2, 3), (f"{box}.get({at});", 2, 2),
                          (f"r = {box}.try_get({at});", 3, 1), (f"{box}.peek({at});", 4, 1),
                          (f"{box}.get({at});", 4, 0)):
        body.append(f'{call} $display({show}); $display("%0d left", {box}.num());')
        out += [printed(n), f"{left} left"]
    body.append(f'r = {box}.try_get({at}); $display("%0d", r); $display({show});')
    out += ["0", printed(4)]
    body += ["fork", f'  begin {box}.get({at}); $display("at %0t", $time); $display({show}); end',
             f"  begin #2 {box}.put(made(5)); end", "join"]
    out += ["at 2", printed(5)]
    lines = [*types, "module top;",
             f"  function automatic msg_t made(int n); msg_t m; {make} return m; endfunction",
             *(["  mailbox #(msg_t) box = new;"] if held else
               ["  class post; mailbox #(msg_t) box = new(4); endclass", "  post p = new;"]),
             "  msg_t y, e[2];", "  int r;", *(f"  {d}" for d in declared), "  initial begin",
             *(f"    {s}" for s in body), "  end", "endmodule"]
    return lines, out


def files():
    out = {}
    for kind, target in itertools.product(MESSAGES, TARGETS):
        name = f"{PREFIX}{kind}_to_{target}"
        lines, expected = design(kind, target)
        text = ["/*", f":name: {name}",
                f":description: a mailbox whose message is {MESSAGES[kind][0]}, taken into a target "
                f"of the kind {target}", ":tags: proc sync array", ":type: simulation",
                ":lrm: 1800-2023 7.4 7.6 15.4", ":issue: 412", ":oracle: spec", ":spec_check: ai",
                ":fourstate: yes", ":nondeterministic: no",
                f":generator: gen_mailbox_array_matrix.py@{VERSION}", ":top_module: top",
                f":expected_stdout: @{name}.expected", "*/",
                "// Generated by tools/gen_mailbox_array_matrix.py; change the generator, not this "
                "file."]
        out[f"{name}.sv"] = "\n".join(text + lines) + "\n"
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
