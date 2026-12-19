#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of the types of the index of an indexed slice of a
fixed-size array (7.4.6, 11.5.1, 11.6.1; VALUE_SEMANTICS.md 3.13).

  tools/gen_array_slice_index_matrix.py           # writes the files
  tools/gen_array_slice_index_matrix.py --check   # exit 1 if a file differs

The rule: the index of b+:w and b-:w keeps its own value, whatever its width
and sign. An element of the slice whose index lies outside the array, or is
unknown, reads the default value and is not written. No index wraps around
into the array.

The axes: the type of the index, one file each, with values inside, at the
edges and far outside; the array (ascending, descending, around zero, and an
automatic one); b+:2 and b-:2; and what is done with the slice (read,
written, written by an NBA, given to an input and to an output).
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SUITE = ROOT / "tests" / "suite" / "arrays"
PREFIX = "array_slice_index_"
# The version of the rules above (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

# name, type, values: a number, or a literal whose value is unknown.
INDICES = [
    ("byte", "byte", 8, (-128, -2, -1, 0, 1, 2, 127)),
    ("byte_unsigned", "byte unsigned", 8, (0, 1, 2, 128, 254, 255)),
    ("int", "int", 32, (-2 ** 31, -1, 0, 1, 2 ** 31 - 1)),
    ("int_unsigned", "int unsigned", 32, (0, 1, 2 ** 31, 2 ** 32 - 1)),
    ("longint", "longint", 64, (-2 ** 63, -2 ** 32, -1, 1, 2 ** 32, 2 ** 63 - 1)),
    ("longint_unsigned", "longint unsigned", 64, (1, 2 ** 32, 2 ** 63, 2 ** 64 - 2, 2 ** 64 - 1)),
    ("bits_63", "bit [62:0]", 63, (1, 2 ** 62, 2 ** 63 - 1)),
    ("bits_65", "bit [64:0]", 65, (1, 2 ** 63, 2 ** 64 - 1, 2 ** 64, 2 ** 64 + 1, 2 ** 65 - 1)),
    ("signed_65", "bit signed [64:0]", 65, (-2 ** 64, -2 ** 63, -1, 1, 2 ** 63, 2 ** 64 - 1)),
    ("logic_128", "logic [127:0]", 128,
     (1, 2 ** 64, 2 ** 64 + 1, 2 ** 127, 2 ** 128 - 1, "128'bx", "{1'bx, 127'd1}")),
    ("logic_signed_100", "logic signed [99:0]", 100,
     (-2 ** 99, -2 ** 64, -1, 1, 2 ** 64 + 1, "100'bz", "{1'bz, 99'd1}")),
    ("logic_4", "logic [3:0]", 4, (0, 1, 15, "4'bx", "4'b000z")),
]

# name, its bounds.
ARRAYS = [("up", (0, 2)), ("down", (2, 0)), ("around", (-1, 1)), ("local", (1, 3))]
FIRST = (10, 11, 12)


def literal(value, width, signed):
    if isinstance(value, str):
        return value
    # The bits, as a literal of the index's own width.
    return f"{width}'{'s' if signed else ''}h{value & ((1 << width) - 1):x}"


def pattern(values):
    return "'{" + ", ".join(map(str, values)) + "}"


class Model:
    """An array of three elements, by its declared indices."""

    def __init__(self, bounds):
        left, right = bounds
        self.up = left <= right
        self.order = list(range(left, right + 1) if self.up else range(left, right - 1, -1))
        self.held = dict(zip(self.order, FIRST))

    def chosen(self, start, sign):
        """The indices of the slice, from its left end."""
        if isinstance(start, str):
            return [None, None]
        low = start if sign == "+:" else start - 1
        return [low, low + 1] if self.up else [low + 1, low]

    def read(self, chosen):
        return [self.held.get(i, 0) for i in chosen]

    def written(self, chosen, values):
        held = dict(self.held)
        for i, v in zip(chosen, values):
            if i in held:
                held[i] = v
        return [held[i] for i in self.order]


def design(name, kind, width, values):
    signed = "signed" in kind.split() or kind in ("byte", "int", "longint")
    code, expected = [], []
    for value in values:
        code.append(f"i = {literal(value, width, signed)};")
        text = value if isinstance(value, str) else str(value)
        for array, bounds in ARRAYS:
            model = Model(bounds)
            for sign in ("+:", "-:"):
                chosen = model.chosen(value, sign)
                part = f"{array}[i {sign} 2]"
                label = f"{text} {array} {sign}"
                reset = f"{array} = {pattern(FIRST)};"
                code += [reset, f"t = {part};", f'$display("{label} read %p input %0d", t, '
                         f"joined({part}));"]
                got = model.read(chosen)
                expected.append(f"{label} read {pattern(got)} input {got[0] * 100 + got[1]}")
                code += [f"{part} = '{{77, 78}};", f'$display("{label} write %p", {array});']
                expected.append(f"{label} write {pattern(model.written(chosen, (77, 78)))}")
                code += [reset, f"give({part});", f'$display("{label} output %p", {array});']
                expected.append(f"{label} output {pattern(model.written(chosen, (81, 82)))}")
                if array != "local":
                    # An NBA to an automatic variable is illegal (10.4.2).
                    code += [reset, f"{part} <= '{{91, 92}};", "#1;",
                             f'$display("{label} nonblocking %p", {array});']
                    expected.append(
                        f"{label} nonblocking {pattern(model.written(chosen, (91, 92)))}")
    fixed = "".join(f"  int {array}[{left}:{right}];\n" for array, (left, right) in ARRAYS
                    if array != "local")
    left, right = dict(ARRAYS)["local"]
    body = (f"module top;\n{fixed}  int t[2];\n  {kind} i;\n"
            "  function automatic int joined(int v[2]);\n    return v[0] * 100 + v[1];\n"
            "  endfunction\n  function automatic void give(output int v[2]);\n"
            "    v = '{81, 82};\n  endfunction\n  initial begin\n"
            f"    automatic int local_[{left}:{right}];\n"
            + "".join(f"    {c}\n" for c in code) + "  end\nendmodule\n")
    return body.replace("local[", "local_[").replace("local =", "local_ =").replace(
        ", local)", ", local_)"), expected


def files():
    out = {}
    for name, kind, width, values in INDICES:
        body, expected = design(name, kind, width, values)
        test = PREFIX + name
        fourstate = "yes" if any(isinstance(v, str) for v in values) else "no"
        out[f"{test}.sv"] = "\n".join([
            "/*", f":name: {test}",
            f":description: slices of fixed-size arrays whose index has the type {kind}",
            ":tags: arrays", ":type: simulation", ":lrm: 1800-2023 7.4.6 11.5.1 11.6.1 7.6",
            ":oracle: spec", ":spec_check: ai", f":fourstate: {fourstate}",
            ":nondeterministic: no", f":generator: gen_array_slice_index_matrix.py@{VERSION}",
            ":top_module: top", f":expected_stdout: @{test}.expected", "*/",
            "// Generated by tools/gen_array_slice_index_matrix.py; change the generator, not "
            "this file.", body])
        out[f"{test}.expected"] = "\n".join(expected) + "\n"
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    wanted = files()
    stale = [p for p in sorted(SUITE.glob(PREFIX + "*")) if p.name not in wanted]
    if not args.check:
        for path in stale:
            path.unlink()
    for name, text in wanted.items():
        path = SUITE / name
        if not path.exists() or path.read_text(encoding="utf-8") != text:
            stale.append(path)
            if not args.check:
                path.write_text(text, encoding="utf-8")
    if args.check and stale:
        for path in stale:
            print(f"out of date: {path.relative_to(ROOT)}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
