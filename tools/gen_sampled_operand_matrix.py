#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generate the operands of sampled-value functions (16.5.1, 16.9.3).

Axes: the operand (an element of a queue, a dynamic or an associative array,
also in a structure; the size of one, whether a key exists; an element or a bit
that a variable chooses; a call of a function of the design or of the system; a
const cast) x the function ($sampled, $past by one and by two ticks, $changed,
$rose) x the place, all three in each design: a property, the action of an
assertion, a procedure. Each clock edge also writes the operand at once, so the
sample differs from the value that a plain read finds. The expected values come
from a model of the samples, not from a run.
"""

import argparse
import sys
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / "tests" / "suite" / "proc"
VERSION = 1
PREFIX = "sampled_operand_"

# The value that each of the operands stands for: at the start, and written by
# each clock edge.
VALUES = [2, 3, 3, 0, 5, 1, 1, 6, 4, 7, 2]


def ones(v):
    return bin(v).count("1")


# tag: (declarations, statement that writes v, operand, value for v)
OPERANDS = {
    "queue_first": ("int q[$] = '{2, 9};", "q[0] = v;", "q[0]", lambda v: v),
    "queue_last": ("int q[$] = '{9, 2};", "q[$] = v;", "q[$]", lambda v: v),
    "queue_chosen": ("int q[$] = '{9, 2, 9}; int k = 1;", "k = v % 3; q[k] = v; q[(v + 1) % 3] = 9;",
                     "q[k]", lambda v: v),
    "queue_size": ("bit q[$] = '{0, 0};", "q = {}; repeat (v) q.push_back(1);", "q.size()",
                   lambda v: v),
    "queue_query": ("bit q[$] = '{0, 0};", "q = {}; repeat (v) q.push_back(1);", "$size(q)",
                    lambda v: v),
    "queue_high": ("bit q[$] = '{0, 0};", "q = {}; repeat (v) q.push_back(1);", "$high(q) + 1",
                   lambda v: v),
    "dynamic": ("byte d[] = '{9, 2};", "d = new[2](d); d[1] = v;", "d[1]", lambda v: v),
    "dynamic_size": ("byte d[] = '{9, 2};", "d = new[v];", "d.size()", lambda v: v),
    "structure": ("struct { int n; int q[$]; } s; initial s.q = '{2};", "s.q[0] = v;", "s.q[0]",
                  lambda v: v),
    "associative": ("int a[string]; initial a[\"k\"] = 2;", 'a["j"] = 9; a["k"] = v;', None,
                    lambda v: v),
    "associative_int": ("int a[int]; initial a[-5] = 2;", "a[5] = 9; a[-5] = v;", "a[-5]",
                        lambda v: v),
    "exists": ("int a[int]; initial a[4] = 1;", "if (v[0]) a.delete(4); else a[4] = v;",
               "a.exists(4)", lambda v: 1 - v % 2),
    "number": ("bit a[int]; initial begin a[0] = 1; a[1] = 1; end",
               "a.delete; for (int i = 0; i < v; ++i) a[i] = 1;", "a.num()", lambda v: v),
    "array_chosen": ("int m[3] = '{9, 2, 9}; int k = 1;", "k = v % 3; m[k] = v; m[(v + 1) % 3] = 9;",
                     "m[k]", lambda v: v),
    "bit_chosen": ("bit [2:0] p = 2; bit [1:0] k = 2;", "p = v; k = v % 3;", "p[k]",
                   lambda v: v >> (v % 3) & 1),
    "function": ("int n = 2;", "n = v;", "twice(n) - n", lambda v: v),
    "function_element": ("int q[$] = '{2};", "q[0] = v;", "twice(q[0])", lambda v: 2 * v),
    "count": ("bit [2:0] n = 2;", "n = v;", "$countones(n)", ones),
    "onehot": ("bit [2:0] n = 2;", "n = v;", "$onehot(n)", lambda v: int(ones(v) == 1)),
    "cast": ("int n = 2;", "n = v;", "const'(n)", None),
}
OPERANDS["associative"] = OPERANDS["associative"][:2] + ('a["k"]', lambda v: v)

# tag: (the call; the value from the samples at this tick and before)
FUNCTIONS = {
    "sampled": ("$sampled({})", lambda s: s[0]),
    "past": ("$past({}{})", lambda s: s[1]),
    "past2": ("$past({}, 2{})", lambda s: s[2]),
    "changed": ("$changed({}{})", lambda s: int(s[0] != s[1])),
    "rose": ("$rose({}{})", lambda s: int(s[0] & 1 and not s[1] & 1)),
}


def test(operand, function):
    declared, write, text, value = OPERANDS[operand]
    form, result = FUNCTIONS[function]
    # A container that a process fills starts empty (16.5.1): what the samples
    # of before the first tick give.
    filled = "initial" in declared
    ticks = len(VALUES) - 1
    history = [value(v) for v in VALUES[:-1]] if value else VALUES[1:]
    first = 0 if filled else (value(VALUES[0]) if value else None)
    expected = []
    for t in range(ticks):
        at = [history[t - back] if t >= back else first for back in range(3)]
        if value is None:
            at = [history[t]] * 3  # A const cast is the current value.
        expected.append(result(at))
    if value is None and function in ("changed", "rose"):
        expected = [0] * ticks
    clock = {"sampled": "", "past": ", , , @(posedge clk)", "past2": ", , @(posedge clk)",
             "changed": ", @(posedge clk)", "rose": ", @(posedge clk)"}[function]
    name = f"{PREFIX}{operand}_{function}"
    call = form.format(text, *([""] if function != "sampled" else []))
    own = form.format(text, *([clock] if function != "sampled" else []))
    line = " ".join(str(v) for v in expected)
    # A procedure reads a const cast after the write below, a property's
    # attempt keeps the value from before it (16.14.6.1), so only the first of
    # these is asked.
    places = ["procedure"] if value is None else ["property", "action", "procedure"]
    lines = ["/*", f":name: {name}", ":description: the sample of an operand of the kind that the "
             "name says, for the function that ends it", ":tags: proc assertion",
             ":type: simulation", ":lrm: 1800-2023 16.5.1 16.9.3 16.14.6", ":oracle: spec",
             ":spec_check: ai", ":fourstate: yes", ":nondeterministic: no",
             f":generator: gen_sampled_operand_matrix.py@{VERSION}", ":top_module: top",
             f":expected_stdout: @{name}.expected", "*/",
             "// Generated by tools/gen_sampled_operand_matrix.py; edit the generator.",
             "`timescale 1ns/1ns", "module top;", "  bit clk;", f"  {declared}",
             "  function automatic int twice(int x);", "    return 2 * x;", "  endfunction",
             "  string seen[3];"]
    if "property" in places:
        lines += ["  for (genvar g = 0; g < 16; ++g) begin : values",
                  f"    equal: cover property (@(posedge clk) {call} == g)",
                  '      seen[0] = {seen[0], $sformatf(" %0d", g)};', "  end",
                  "  acting: assert property (@(posedge clk) 1)",
                  f'    seen[1] = {{seen[1], $sformatf(" %0d", {call})}};']
    lines += ["  bit [2:0] v;", "  always @(posedge clk) begin", f"    {write}",
              f'    seen[2] = {{seen[2], $sformatf(" %0d", {own})}};', "  end", "  initial begin"]
    lines += [f"    #5 v = {v}; #5 clk = 1; #5 clk = 0;" for v in VALUES[1:]]
    show = {"property": 0, "action": 1, "procedure": 2}
    lines += [f'    $display("{place}%s", seen[{show[place]}]);' for place in places]
    lines += ["    $finish;", "  end", "endmodule"]
    return {name + ".sv": "\n".join(lines) + "\n",
            name + ".expected": "".join(f"{place} {line}\n" for place in places)}


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    files = {name: text for operand in OPERANDS for function in FUNCTIONS
             for name, text in test(operand, function).items()}
    stale = {p.name for p in OUT.glob(PREFIX + "*")} - files.keys()
    if args.check:
        bad = sorted(stale) + [name for name, text in files.items() if not (OUT / name).exists() or
                               (OUT / name).read_text(encoding="utf-8") != text]
        for name in bad:
            print(f"{name}: run tools/gen_sampled_operand_matrix.py", file=sys.stderr)
        return int(bool(bad))
    for name in stale:
        (OUT / name).unlink()
    for name, text in files.items():
        (OUT / name).write_text(text, encoding="utf-8")
    print(f"{len(files) // 2} designs")
    return 0


if __name__ == "__main__":
    sys.exit(main())
