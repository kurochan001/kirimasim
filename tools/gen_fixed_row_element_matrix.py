#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of operators that read and write an element of a
fixed-size array that a queue or a dynamic array holds (11.4.1, 11.4.2,
7.4.5, 7.10; SIR_SPEC.md 5.8).

  tools/gen_fixed_row_element_matrix.py           # writes the files
  tools/gen_fixed_row_element_matrix.py --check   # exit 1 if a file differs

The element is a variable of its own type, with its width, its sign and its
states, wherever the fixed-size array is. An operator reads it once and
writes it once. An index that does not exist reads the default value and
writes nothing (7.4.5).

The axes, all in one design for each type:
- the type of the element: signed and unsigned, two and four states, from 1 to
  99 bits;
- what holds the array: a queue, a dynamic array, each as a variable and as a
  class property;
- the operator: ++ and -- before and after, and each compound assignment;
- the use: a statement and an expression.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SUITE = ROOT / "tests" / "suite" / "arrays"
PREFIX = "fixed_row_element_"
# The version of the rules above (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

# name: (the type, its width, whether it is signed, whether it has four states)
TYPES = {
    "bit": ("bit", 1, False, False),
    "byte": ("byte", 8, True, False),
    "byte_unsigned": ("byte unsigned", 8, False, False),
    "shortint": ("shortint", 16, True, False),
    "int": ("int", 32, True, False),
    "integer": ("integer", 32, True, True),
    "logic": ("logic [7:0]", 8, False, True),
    "signed5": ("logic signed [4:0]", 5, True, True),
    "longint": ("longint", 64, True, False),
    "time": ("time", 64, False, True),
    "signed99": ("logic signed [98:0]", 99, True, True),
}
HOLDERS = {"queue": "q", "array": "d", "queue property": "o.q", "array property": "o.d"}


def quotient(a, b):
    """Division of integers as in 11.4.3: the fraction is cut towards zero."""
    return abs(a) // abs(b) * (1 if (a < 0) == (b < 0) else -1)


# The text with the element L, the new value, and the value of the expression.
OPERATORS = [
    ("L++", lambda v: v + 1, "old"), ("++L", lambda v: v + 1, "new"),
    ("L--", lambda v: v - 1, "old"), ("--L", lambda v: v - 1, "new"),
    ("L += 3", lambda v: v + 3, "new"), ("L -= 5", lambda v: v - 5, "new"),
    ("L *= 3", lambda v: v * 3, "new"), ("L /= 2", lambda v: quotient(v, 2), "new"),
    ("L %= 4", lambda v: v - 4 * quotient(v, 4), "new"),
    ("L &= 6", lambda v: v & 6, "new"), ("L |= 9", lambda v: v | 9, "new"),
    ("L ^= 5", lambda v: v ^ 5, "new"), ("L <<= 1", lambda v: v << 1, "new"),
    ("L >>>= 1", lambda v: v >> 1, "new"),
]


def design(name):
    kind, width, signed, fourstate = TYPES[name]

    def fit(value):
        value &= (1 << width) - 1
        return value - (1 << width) if signed and value >> (width - 1) else value

    start = [fit(v) for v in (-3, 2, 1, -1)]
    lines = ["module top;", f"  typedef {kind} row_t[2];", "  class holder;", "    row_t q[$];",
             "    row_t d[];", "  endclass", "  row_t q[$];", "  row_t d[];",
             "  holder o = new;", f"  {kind} r;", "  int i, j;", "  initial begin",
             f"    q.push_back('{{{start[0]}, {start[1]}}});",
             f"    q.push_back('{{{start[2]}, {start[3]}}});",
             "    d = new[2];", "    foreach (d[k]) d[k] = q[k];", "    o.q = q;", "    o.d = d;"]
    expected = []
    for holder, path in HOLDERS.items():
        state = list(start)

        def show(text, path=path):
            lines.append(f'    $display("{holder} {text.replace("%", "%%")}: %0d %0d %0d %0d, %0d", {path}[0][0], '
                         f"{path}[0][1], {path}[1][0], {path}[1][1], r);")

        for number, (text, step, value) in enumerate(OPERATORS):
            at = number % 4
            where = f"{path}[{at // 2}][{at % 2}]"
            if number % 3 == 1:  # indices that are known at run time
                lines.append(f"    i = {at // 2}; j = {at % 2};")
                where = f"{path}[i][j]"
            old, new = state[at], fit(step(state[at]))
            state[at] = new
            result = 0
            if number % 2:  # the statement alone, and as an expression
                lines.append(f"    r = 0; {text.replace('L', where)};")
            else:
                result = old if value == "old" else new
                lines.append(f"    r = ({text.replace('L', where)});")
            show(text)
            expected.append(f"{holder} {text}: {' '.join(map(str, state))}, {result}")
        lines.append(f"    {path}[0][2]++; {path}[5][0] += 1; {path}[0][-1] -= 1; r = 0;")
        show("no element")
        expected.append(f"{holder} no element: {' '.join(map(str, state))}, 0")
        if fourstate:
            lines.append(f"    {path}[0][0] = 'x; {path}[0][0]++; {path}[0]['x] = 1;")
            show("unknown")
            expected.append(f"{holder} unknown: x {' '.join(map(str, state[1:]))}, 0")
    lines += ["  end", "endmodule"]
    return lines, expected


def files():
    out = {}
    for name, (kind, _, _, fourstate) in TYPES.items():
        full = PREFIX + name
        lines, expected = design(name)
        head = ["/*", f":name: {full}",
                f":description: operators on an element of type {kind} of a fixed-size array that a "
                "queue or a dynamic array holds", ":tags: arrays", ":type: simulation",
                ":lrm: 1800-2023 7.4.5 7.5 7.10 11.4.1 11.4.2", ":oracle: spec", ":spec_check: ai",
                f":fourstate: {'yes' if fourstate else 'no'}", ":nondeterministic: no",
                ":issue: 331", f":generator: gen_fixed_row_element_matrix.py@{VERSION}",
                ":top_module: top", f":expected_stdout: @{full}.expected", "*/",
                "// Generated by tools/gen_fixed_row_element_matrix.py; change the generator, not "
                "this file."]
        out[f"{full}.sv"] = "\n".join(head + lines) + "\n"
        out[f"{full}.expected"] = "\n".join(expected) + "\n"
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
