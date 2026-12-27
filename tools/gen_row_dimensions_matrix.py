#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of fixed-size arrays of several dimensions as elements
of queues, dynamic and associative arrays (IEEE 1800-2023 7.4.5, 7.5, 7.8, 7.10,
7.12, 11.4.14, 12.7.3, 13.5; SIR_SPEC.md 5.8).

  tools/gen_row_dimensions_matrix.py           # writes the files
  tools/gen_row_dimensions_matrix.py --check   # exit 1 if a file differs

Such an element is an array of its own: it is used as a whole, by its parts of
every smaller number of dimensions, and by its single elements, with constant
and with variable indices; an index out of any of its bounds reads the default
and writes nothing.

The axes: the bounds of the dimensions, the type of the element, and what holds
the arrays. Each design does all operations; the expected values come from a
model of the array in this file.
"""

import argparse
import itertools
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SUITE = ROOT / "tests" / "suite" / "arrays"
PREFIX = "row_dimensions_"
# The version of the rules above (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

SHAPES = {
    "2x3": [(0, 1), (0, 2)],
    "3x2_down": [(3, 1), (0, -1)],
    "2x1x2": [(0, 1), (5, 5), (1, 0)],
}
LEAVES = {"int": ("int", 32, True), "logic7": ("logic [6:0]", 7, False),
          "wide": ("bit signed [69:0]", 70, True)}
# name: (declarations, the array of arrays, the keys of its first two elements)
HOLDERS = {
    "queue": ("table_t a[$];", "a", ("0", "1")),
    "dynamic": ("table_t a[];", "a", ("0", "1")),
    "string_keys": ("table_t a[string];", "a", ('"k"', '"m"')),
    "integer_keys": ("table_t a[int];", "a", ("-3", "8")),
    "held": ("table_t h[2][$];", "h[1]", ("0", "1")),
    "property": ("class holder;\ntable_t a[$];\nendclass\nholder o = new;", "o.a", ("0", "1")),
    "nested": ("table_t h[$][int] = '{'{default: 0}};", "h[zero]", ("4", "6")),
}


def span(dimension):
    left, right = dimension
    return list(range(left, right + 1) if left <= right else range(left, right - 1, -1))


def shown(value):
    return "'{" + ", ".join(shown(v) for v in value) + "}" if isinstance(value, list) else str(value)


def filled(shape, values):
    if not shape:
        return next(values)
    return [filled(shape[1:], values) for _ in span(shape[0])]


def flat(value):
    return [x for v in value for x in flat(v)] if isinstance(value, list) else [value]


def design(shape_name, leaf_name, holder):
    shape = SHAPES[shape_name]
    leaf, bits, signed = LEAVES[leaf_name]
    declared, a, keys = HOLDERS[holder]
    associative = holder in ("string_keys", "integer_keys", "nested")
    ranges = "".join(f"[{left}:{right}]" for left, right in shape)
    inner = "".join(f"[{left}:{right}]" for left, right in shape[1:])
    size = len(flat(filled(shape, itertools.repeat(0))))
    part = size // len(span(shape[0]))
    low = -(1 << (bits - 1)) if signed else 0
    high = (1 << (bits - 1 if signed else bits)) - 1
    numbers = [low, high, *range(3, 200)]
    model = [filled(shape, iter(numbers)), filled(shape, iter(range(40, 80)))]
    out = []
    first = [d[0] for d in shape]
    last = [d[1] for d in shape]
    index = lambda at: "".join(f"[{i}]" for i in at)
    var = lambda at: "".join(f"[same({i})]" for i in at)

    def put(table, at, value):
        for d, i in zip(shape[:len(at) - 1], at):
            table = table[span(d).index(i)]
        table[span(shape[len(at) - 1]).index(at[-1])] = value

    def get(table, at):
        for d, i in zip(shape, at):
            table = table[span(d).index(i)]
        return table

    body = [f"typedef {leaf} leaf_t;", f"typedef leaf_t part_t{inner};",
            f"typedef leaf_t table_t{ranges};", "module top;", "int zero = 0;",
            *declared.split("\n"),
            # It reads a variable, so that no index is a constant.
            "function automatic int same(int i);", "return i + zero;", "endfunction",
            "function automatic leaf_t mix(table_t x);", "leaf_t t = 0;",
            "foreach (x[" + ", ".join("ijk"[:len(shape)]) + "]) t ^= x"
            + index("ijk"[:len(shape)]) + ";", "return t;", "endfunction",
            "function automatic void raise(ref leaf_t x);", "x ^= 1;", "endfunction",
            "function automatic void raise_part(ref part_t x);",
            f"x{index(last[1:])} ^= 2;", "endfunction",
            "function automatic void raise_table(ref table_t x);", f"x{index(first)} ^= 4;",
            "endfunction", "function automatic void make(output table_t x);",
            f"x = {shown(filled(shape, iter(range(60, 100))))};", "endfunction",
            "table_t t;", "part_t p;", "leaf_t v;", f"bit [{size * bits - 1}:0] stream;",
            "initial begin"]
    text = [shown(m) for m in model]
    source = ", ".join((f"{k}: " if associative else "") + x for k, x in zip(keys, text))
    body.append(f"{a} = '{{{source}}};")
    one, two = (f"{a}[{k}]" for k in keys)

    def show(form, expression, value):
        body.append(f'$display("{form}", {expression});')
        out.append(value)

    def whole():
        show("%p", a, "'{" + ", ".join((f"{k}:" if associative else "") + shown(m)
                                       for k, m in zip(keys, model)) + "}")

    whole()
    # Single elements, by constants and variables, read and written.
    show("%0d %0d", f"{one}{index(last)}, {two}{var(first)}",
         f"{get(model[0], last)} {get(model[1], first)}")
    body += [f"{one}{index(first)} = 5;", f"{two}{var(last)} = 6;"]
    put(model[0], first, 5)
    put(model[1], last, 6)
    whole()
    # Parts of fewer dimensions.
    body += [f"p = {two}[{first[0]}];"]
    show("%p", "p", shown(get(model[1], first[:1])))
    body += [f"{one}[same({last[0]})] = {two}[{first[0]}];"]
    put(model[0], last[:1], [*get(model[1], first[:1])] if len(shape) == 2
        else [list(x) for x in get(model[1], first[:1])])
    whole()
    show("%0d %0d", f"{one}[{last[0]}] == p, {one}[{first[0]}] == p", "1 0")
    # The whole element.
    body += [f"t = {one};"]
    show("%p", "t", shown(model[0]))
    show("%0d %0d %0d", f"t == {one}, t == {two}, {one} != {two}", "1 0 1")
    value = 0
    for x in flat(model[1]):
        value ^= x
    show("%0d", f"mix({two})", str(value))
    # References to the three kinds of parts, and an output argument.
    body += [f"raise({one}{index(last)});", f"raise_part({one}[same({last[0]})]);",
             f"raise_table({two});"]
    put(model[0], last, get(model[0], last) ^ 1 ^ 2)
    put(model[1], first, get(model[1], first) ^ 4)
    whole()
    body += [f"make({one});"]
    model[0] = filled(shape, iter(range(60, 100)))
    whole()
    # Out of bounds: nothing is written, and the default is read.
    body += [f"{one}{index(first[:-1])}[same({max(shape[-1]) + 1})] = 9;",
             f"{one}[same({max(shape[0]) + 1})]{index(first[1:])} = 9;",
             f"v = {one}[same({min(shape[0]) - 1})]{index(first[1:])};"]
    default = "x" if leaf_name == "logic7" else "0"
    show("%0d", "v", default)
    whole()
    # A loop over all dimensions.
    names = ["i", "j", "k"][:len(shape)]
    body += [f"foreach ({a}[m, {', '.join(names)}]) $write(\" %0d\", {a}[m]{index(names)});",
             "$display();"]
    out.append("".join(f" {x}" for m in model for x in flat(m)))
    # The bits, from the left element of every dimension.
    body += [f"stream = {{>>{{{one}}}}};"]
    packed = 0
    for x in flat(model[0]):
        packed = packed << bits | x & (1 << bits) - 1
    show("%h", "stream", f"{packed:0{(size * bits + 3) // 4}x}")
    body += ["stream ^= 1;", f"{{>>{{{two}}}}} = stream;"]
    model[1] = [list(x) if len(shape) == 2 else [list(y) for y in x] for x in model[0]]
    put(model[1], last, get(model[1], last) ^ 1)
    whole()
    # Methods: the item is a whole element or, of an element, one of its parts.
    show("%0d", f"{a}.sum with (item{index(last)})",
         str(sum(get(m, last) for m in model) & (127 if leaf_name == "logic7" else -1)))
    lead = "[" + str(first[1]) + "]" + (f"[{first[2]}]" if len(shape) == 3 else "")
    show("%0d", f"{one}.sum with (32'(item{lead}))",
         str(sum(get(model[0], [i, *first[1:]]) for i in span(shape[0]))))
    show("%0d %0d %0d", f"$size({one}), $size({one}, 2), $bits({one})",
         f"{len(span(shape[0]))} {len(span(shape[1]))} {size * bits}")
    body += ["end", "endmodule"]
    return body, out


def files():
    out = {}
    pairs = [(s, l, h) for s in SHAPES for l in LEAVES for h in HOLDERS]
    for shape, leaf, holder in pairs:
        full = f"{PREFIX}{shape}_{leaf}_{holder}"
        body, expected = design(shape, leaf, holder)
        head = ["/*", f":name: {full}",
                f":description: {holder.replace('_', ' ')} arrays of {LEAVES[leaf][0]} of "
                f"{shape.replace('_', ' ')} elements",
                ":tags: arrays", ":type: simulation",
                ":lrm: 1800-2023 7.4.5 7.5 7.8 7.10 7.12 11.4.14 12.7.3 13.5", ":oracle: spec",
                ":spec_check: ai", ":fourstate: yes" if leaf == "logic7" else ":fourstate: no",
                ":nondeterministic: no", f":generator: gen_row_dimensions_matrix.py@{VERSION}",
                ":top_module: top", f":expected_stdout: @{full}.expected", ":timeout: 20", "*/",
                "// Generated by tools/gen_row_dimensions_matrix.py; change the generator, not "
                "this file."]
        out[f"{full}.sv"] = "\n".join(head + body) + "\n"
        out[f"{full}.expected"] = "\n".join(expected) + "\n"
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="compare, and write nothing")
    args = parser.parse_args()
    generated = files()
    if not args.check:
        for name, text in generated.items():
            (SUITE / name).write_text(text)
        print(f"wrote {len(generated)} files")
        return 0
    known = {p.name for p in SUITE.glob(f"{PREFIX}*")}
    different = sorted(known - set(generated)) + [
        name for name, text in generated.items()
        if not (SUITE / name).exists() or (SUITE / name).read_text() != text]
    for name in different:
        print(f"differs from tools/gen_row_dimensions_matrix.py: tests/suite/arrays/{name}")
    return 1 if different else 0


if __name__ == "__main__":
    sys.exit(main())
