#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of bit queries on values whose size is found during
execution (TEST_SUITE.md, "Mechanism matrix").

  tools/gen_dynamic_bit_query_matrix.py           # writes the files
  tools/gen_dynamic_bit_query_matrix.py --check   # exit 1 if a file differs

The rules (1800-2023 6.24.3, 11.4.14.1, 20.9; SYSTEM_TASKS.md 8): $countbits
counts the bits of the stream of its first argument that have one of the
values of its control bits, of which only the least significant bit is used.
$countones, $onehot, $onehot0 and $isunknown are defined with it. An empty
value has no bits. The argument and the controls are evaluated once.

The axes: the type of the value x the place of the calls. All are simulation
tests in tests/suite/values/. tools/gen_aggregate_bit_query_matrix.py has the
values of a fixed size.
"""

import argparse
import itertools
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "suite" / "values"
PREFIX = "dynamic_bit_query_"
# The version of the rules above (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1


def text(s):
    return "".join(f"{ord(c):08b}" for c in s)


# name: (the description, the declarations of data_t, and for each step the
# statements that change `data` and its bits after them). The first step of
# each is a value of no elements.
VALUES = {
    "queue": ("a queue", ["typedef logic [4:0] data_t[$];"],
              [("", ""), ("data.push_back(5'b00100);", "00100"),
               ("data.push_front(5'b1x0z1);", "1x0z100100"),
               ("data = {5'b0, 5'b0};", "0" * 10)]),
    "dynamic": ("a dynamic array", ["typedef bit [64:0] data_t[];"],
                [("", ""), ("data = new[2]; data[1] = 65'd1 << 64;", "0" * 65 + "1" + "0" * 64),
                 ("data[0] = '1;", "1" * 66 + "0" * 64), ("data = new[1];", "0" * 65)]),
    "associative": ("an associative array", ["typedef logic [3:0] data_t[int];"],
                    [("", ""), ("data[7] = 4'b0001;", "0001"), ("data[-2] = 4'bxz10;", "xz100001"),
                     ("data.delete(-2); data[7] = 0;", "0000")]),
    "string": ("a string", ["typedef string data_t;"],
               [('data = "";', ""), ('data = "@";', text("@")), ('data = "kirima";', text("kirima")),
                ('data = " ";', text(" "))]),
    "strings": ("a queue of strings", ["typedef string data_t[$];"],
                [("", ""), ('data.push_back("");', ""), ('data.push_back("ab");', text("ab")),
                 ('data = {"@", ""};', text("@"))]),
    "nested": ("a queue of dynamic arrays", ["typedef logic [2:0] data_t[$][];"],
               [("", ""), ("data.push_back('{3'b010});", "010"),
                ("data.push_back('{3'b111, 3'bz0x});", "010111z0x"),
                ("data = {data[0]}; data[0] = '{};", "")]),
    "record": ("a structure with a queue",
               ["typedef struct {bit [1:0] kind; logic q[$];} data_t;"],
               [("", "00"), ("data.kind = 2;", "10"), ("data.q = {1'b1, 1'bx, 1'bz};", "101xz"),
                ("data.kind = 0; data.q = {1'b0};", "000")]),
    "records": ("a queue of structures",
                ["typedef struct {byte n; logic [1:0] f;} row_t;", "typedef row_t data_t[$];"],
                [("", ""), ("data.push_back('{n: 8, f: 0});", "0000100000"),
                 ("data.push_back('{n: -1, f: 2'bxz});", "0000100000" + "1" * 8 + "xz"),
                 ("data = data[0:0]; data[0].n = 0;", "0" * 10)]),
}
# name: (the description, declarations before the module, the module's, and
# the statements; BODY is that of the steps).
PLACES = {
    "initial": ("an initial procedure", [], ["data_t data;"], ["BODY"]),
    "task": ("an automatic task", [],
             ["task automatic run();", "data_t data;", "BODY", "endtask"], ["run();"]),
    "function": ("a function", [], ["data_t data;", "function void run();", "BODY", "endfunction"],
                 ["run();"]),
    "class": ("a method of a class", [],
              ["class holder;", "data_t data;", "function void run();", "BODY", "endfunction",
               "endclass", "holder h = new;"], ["h.run();"]),
    "reference": ("a task with a ref argument", [],
                  ["data_t kept;", "task automatic run(ref data_t data);", "BODY", "endtask"],
                  ["run(kept);"]),
    "fork": ("a branch of a fork", [], ["data_t data;"], ["fork", "begin", "BODY", "end", "join"]),
}


def calls(argument):
    return (f"$countbits({argument}, '1), $countbits({argument}, control()), "
            f"$countbits({argument}, 'x, 'z), $countones({argument}), $onehot({argument}), "
            f"$onehot0({argument}), $isunknown({argument})")


def design(value, place):
    _, types, steps = VALUES[value]
    _, before, declared, statements = PLACES[place]
    body, stdout = [], []
    for change, bits in steps:
        if change:
            body.append(change)
        ones, zeros = bits.count("1"), bits.count("0")
        unknown = len(bits) - ones - zeros
        line = f"{ones} {zeros} {unknown} {ones} {int(ones == 1)} {int(ones <= 1)} {int(unknown > 0)}"
        body.append(f'$display("{" ".join(["%0d"] * 7)}", {calls("data")});')
        body.append(f'$display("{" ".join(["%0d"] * 7)}", {calls("given(data)")});')
        stdout += [line, line]
    body.append('$display("%0d %0d", controls, given_values);')
    stdout.append(f"{2 * len(steps)} {7 * len(steps)}")
    fill = lambda lines: [s for line in lines for s in (body if line == "BODY" else [line])]
    lines = [*before, "module top;", *(f"  {s}" for s in [
        *types, "int controls, given_values;",
        "function logic [3:0] control(); controls++; return 4'b1010; endfunction",
        "function automatic data_t given(data_t from); given_values++; return from; endfunction",
        *fill(declared), "initial begin", *fill(statements), "end"]), "endmodule"]
    return lines, stdout


def files():
    out = {}
    for value, place in itertools.product(VALUES, PLACES):
        name = f"{PREFIX}{value}_{place}"
        lines, stdout = design(value, place)
        header = [
            "/*", f":name: {name}",
            f":description: Bit queries on {VALUES[value][0]} in {PLACES[place][0]}",
            ":tags: values", ":type: simulation", ":lrm: 1800-2023 20.9 11.4.14.1 6.24.3",
            ":oracle: spec", ":spec_check: ai",
            f":fourstate: {'no' if value in ('dynamic', 'string', 'strings') else 'yes'}",
            ":nondeterministic: no", f":generator: gen_dynamic_bit_query_matrix.py@{VERSION}",
            ":top_module: top", f":expected_stdout: @{name}.expected", "*/",
            "// Generated by tools/gen_dynamic_bit_query_matrix.py; change the generator, not this "
            "file."]
        out[f"{name}.sv"] = "\n".join(header + lines) + "\n"
        out[f"{name}.expected"] = "\n".join(stdout) + "\n"
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    made = files()
    old = {p.name for p in OUT.glob(PREFIX + "*")}
    if args.check:
        bad = sorted(old ^ made.keys())
        bad += [n for n in made.keys() & old if (OUT / n).read_text() != made[n]]
        for name in bad:
            print(f"differs: {name}")
        return 1 if bad else 0
    for name in old - made.keys():
        (OUT / name).unlink()
    for name, content in made.items():
        (OUT / name).write_text(content)
    print(f"wrote {len(made)} files")
    return 0


if __name__ == "__main__":
    sys.exit(main())
