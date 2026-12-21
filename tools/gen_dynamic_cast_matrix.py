#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Cross the type pair, function/task and destination of $cast (VALUE_SEMANTICS 7.4).

The oracle rounds ties away from zero, takes the low bits for an integer
and tests enum membership before narrowing integral sources. Each invocation
checks the selected destination and the number and order of effects.
"""

import itertools
import math

from target_matrix import design, generate

PREFIX = "dynamic_cast_"
PLACES = {"slot": "a", "frame": "a", "member": "rec.a", "object": "obj.a"}
# destination, SV type, format, initial expression, initial value
TYPES = {
    "byte": ("byte", "%0d", "7", 7),
    "real": ("real", "%0.2f", "7.0", 7.0),
    "shortreal": ("shortreal", "%0.2f", "7.0", 7.0),
    "enum": ("color", "%0d", "red", 1),
    "string": ("string", "%s", '"old"', "old"),
}
VALUES = [("int", 3), ("int", 259), ("int", -130), ("real", 2.6),
          ("real", 1.5), ("real", -2.5), ("real", 1.25)]


def convert(kind, value):
    if kind in ("real", "shortreal"):
        return f"{value:.2f}"
    if kind == "string":
        return value.to_bytes(2, "big").decode("ascii") if isinstance(value, int) else value
    if isinstance(value, float):
        value = math.copysign(math.floor(abs(value) + 0.5), value)
        value = int(value)
    if kind == "enum":
        # Exact four-state members, displayed in decimal (6.19, 6.24.2, 21.2.1).
        if isinstance(value, str):
            return {"'x": "x", "'z": "z", "32'b10x0": "X"}.get(value)
        return str(value) if value in (1, 3, -3) else None
    return str((value + 128) % 256 - 128)


def scalar(kind, place, task):
    typ, fmt, seed, initial = TYPES[kind]
    form = "task" if task else "function"
    name = f"{PREFIX}{kind}_{place}_{form}"
    base = PLACES[place]
    lines = ["typedef logic signed [31:0] bits_t;",
             "typedef enum bits_t {red = 1, blue = 3, green = -3, unknown = 'x, "
             "highz = 'z, mixed = 32'b10x0} color;",
             f"typedef struct {{int pad; {typ} a[2];}} record_t;",
             f"class box; {typ} a[2]; endclass", "module top;",
             "  int trace, selected, result;",
             "  function int at(); trace = trace * 10 + 1; return selected; endfunction"]
    if place == "object":
        lines.append("  box obj = new;")
    if place == "member":
        lines.append("  record_t rec;")
    if place == "slot":
        lines.append(f"  {typ} a[2];")
    values = VALUES if kind != "string" else [("int", 0x415a), ("string", "word")]
    if kind == "enum":
        # A two-state source cannot match an item by dropping its X or Z bits.
        values = values + [("bits_t", x) for x in ("'x", "'z", "32'b10x0", 3)]
        values += [("int", 0), ("int", 8)]
    for src in sorted({s for s, _ in values}):
        lines += [f"  function automatic {src} from_{src}(input {src} x);",
                  "    trace = trace * 10 + 2; selected = 1; return x;", "  endfunction"]
    lines.append("  initial begin")
    if place == "frame":
        lines.append(f"    automatic {typ} a[2];")
    expected, errors = [], []
    before = convert(kind, initial)
    for src, value in values:
        literal = f'"{value}"' if src == "string" else str(value)
        converted = convert(kind, value)
        valid = converted is not None
        lines += [f"    {base}[0] = {seed}; {base}[1] = {seed};",
                  "    trace = 0; selected = 0; result = -1;"]
        if task and not valid:
            errors.append((len(lines), "$cast failed"))
        call = f"$cast({base}[at()], from_{src}({literal}))"
        lines += [f"    {'' if task else 'result = '}{call};",
                  f'    $display("%0d %0d {fmt} {fmt}", result, trace, {base}[0], {base}[1]);']
        expected.append(f"{-1 if task else int(valid)} 12 {converted if valid else before} {before}")
    lines += ["  end", "endmodule"]
    yield from design(name, f"$cast to {kind}, {place} destination, {form} form",
                      "6.22.4 6.24.1 6.24.2", lines, expected, errors=errors,
                      issue=334 if kind == "enum" else None)


def aggregate(task):
    form = "task" if task else "function"
    lines = ["module top;", "  typedef struct {int x; int y;} pair_t;",
             "  pair_t p, source;", "  int a[2], b[3], q[$], d[], keys[int], other[int], r;",
             "  logic [3:0] bits;", "  int signed value;", "  initial begin",
             "    q = '{11, 23}; b = '{3, 5, 7}; source = '{13, 17}; other[1] = 99;",
             "    r = -1; value = 71;"]
    expected, errors = [], []
    for dest, src, printed, values, valid in [
        ("a", "q", "a[0], a[1]", [11, 23], True),
        ("a", "b", "a[0], a[1]", [11, 23], False),
        ("q", "b", "q.size(), q[2]", [3, 7], True),
        ("d", "q", "d.size(), d[1]", [3, 5], True),
        ("p", "source", "p.x, p.y", [13, 17], True),
        ("keys", "other", "keys.num(), keys[1]", [1, 99], True),
        ("value", "a", "value", [71], False),
        ("value", "p", "value", [71], False),
        ("bits", "4'b1x0z", "bits === 4'b1x0z", [1], True),
    ]:
        if task and not valid:
            errors.append((len(lines), "$cast failed"))
        fmt = " ".join(["%0d"] * (1 + len(values)))
        lines += [f"    {'' if task else 'r = '}$cast({dest}, {src});",
                  f'    $display("{fmt}", r, {printed});']
        expected.append(" ".join(map(str, [-1 if task else int(valid), *values])))
    lines += ["  end", "endmodule"]
    yield from design(PREFIX + "aggregate_" + form, "Whole values and rejected source types",
                      "6.22.4 6.24.2 7.6", lines, expected, errors=errors)


def cases():
    for kind, place, task in itertools.product(TYPES, PLACES, (False, True)):
        yield from scalar(kind, place, task)
    for task in (False, True):
        yield from aggregate(task)


if __name__ == "__main__":
    generate(PREFIX, cases())
