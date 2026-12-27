#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The matrix of value resolution of coverpoint bins (IEEE 1800-2023 19.5.7;
ASSERTION_COVERAGE_SPEC, "Value resolution of bins"): element x point type x
place of the element (a value list, a set expression, a transition item, and
a value list that reads the element from an argument of the covergroup, of the
type of the literal, whose value only the run gives it).

Each cell is a covergroup whose point holds the element in an open bin array
`b[]`, with `bins d = default` to count every other known value. The point
then samples each value of its type, the k-th smallest k + 1 times, so that
the hits of each bin name the value it holds. The model below is written from
19.5.7 and shares no code with kirimasim: it casts each bin value to the
point's type, leaves out with a warning the values that the cast changes, a
negative value of an unsigned point and values with x or z on a two-state
point, and narrows a range to the values the type holds. On a four-state
point a value with x or z is kept, matched by case equality (19.5.4), when
its expression writes it; an element of a set expression, which names a
parameter, does not, and is left out with a warning (19.5.7 b) 3);
UNSPECIFIED_BEHAVIOR L12, amended 2026-12-15, #196).
tests/cli/run_coverage_value_resolution.py runs the cells on both tiers and
from saved SIR, and compares the counts and the number of warnings."""

import argparse
import json
from dataclasses import dataclass
from pathlib import Path

WIDTH = 4


@dataclass(frozen=True)
class Point:
    key: str
    decl: str
    signed: bool
    four: bool

    def lo(self):
        return -(1 << (WIDTH - 1)) if self.signed else 0

    def hi(self):
        return (1 << (WIDTH - 1)) - 1 if self.signed else (1 << WIDTH) - 1

    def values(self):
        return list(range(self.lo(), self.hi() + 1))

    def bits(self, v):
        return format(v & ((1 << WIDTH) - 1), f"0{WIDTH}b")


POINTS = [Point("u2", "bit [3:0]", False, False), Point("s2", "bit signed [3:0]", True, False),
          Point("u4", "logic [3:0]", False, True), Point("s4", "logic signed [3:0]", True, True)]


@dataclass(frozen=True)
class Literal:
    """A bin value: its text, its bits (most significant first, with x and z)
    and whether its type is signed; unbased for '0, '1, 'x and 'z."""
    text: str
    bits: str
    signed: bool
    unbased: bool = False


def lit(text, value=None, width=32, signed=True, bits=None, unbased=False):
    if bits is None:
        bits = format(value & ((1 << width) - 1), f"0{width}b")
    return Literal(text, bits, signed, unbased)


def number(bits, signed):
    n = int(bits, 2)
    return n - (1 << len(bits)) if signed and bits[0] == "1" else n


def known(bits):
    return all(c in "01" for c in bits)


def extend(bits, width, signed):
    if len(bits) >= width:
        return bits[len(bits) - width:]
    return (bits[0] if signed else "0") * (width - len(bits)) + bits


def resolve_value(point, b, written=True):
    """The member a single value gives, or None and a warning (19.5.7 b).
    `written` tells whether the expression of b writes its x or z bits."""
    if b.unbased:
        cast = b.bits * WIDTH
        if not known(cast) and not point.four:
            return None, True
        return (number(cast, point.signed) if known(cast) else cast), False
    cast = extend(b.bits, WIDTH, b.signed)
    # 1) a negative value for an unsigned point.
    if known(b.bits) and not point.signed and b.signed and number(b.bits, True) < 0:
        return None, True
    # 2) the cast changes the value under ==: both signed compare as signed,
    # otherwise both zero-extended (11.8.2). Bits with x or z compare as
    # they are, as the case equality of 19.5.4 does (UNSPECIFIED_BEHAVIOR L12).
    both = point.signed and b.signed
    w = max(WIDTH, len(b.bits))
    if extend(cast, w, both) != extend(b.bits, w, both):
        return None, True
    # 3) x or z on a two-state point, or not written.
    if not known(cast):
        return (cast, False) if point.four and written else (None, True)
    return number(cast, point.signed), False


def resolve_range(point, lo, hi):
    """The members of a range: its integers that the point holds (19.5.7)."""
    if not known(lo.bits) or not known(hi.bits):
        return [], True
    # A $ bound is the lowest or highest value of the point's type (11.4.13, 19.5.1).
    low = point.lo() if lo.text == "$" else number(lo.bits, lo.signed)
    high = point.hi() if hi.text == "$" else number(hi.bits, hi.signed)
    if low > high:
        return [], False  # an empty range (11.4.13)
    kept = [v for v in range(low, high + 1) if point.lo() <= v <= point.hi()]
    return kept, len(kept) != high - low + 1


def resolve_pattern(point, b):
    """The members that a value of a wildcard bin gives, whose x and z bits
    stand for either (19.5.4), and whether it has values that the point does
    not hold."""
    free = [i for i, c in enumerate(b.bits) if c in "xz"]
    members, warned = [], False
    for n in range(1 << len(free)):
        bits = list(b.bits)
        for k, i in enumerate(free):
            bits[i] = str(n >> (len(free) - 1 - k) & 1)
        member, outside = resolve_value(point, Literal("", "".join(bits), b.signed))
        warned = warned or outside
        if member is not None:
            members.append(member)
    return members, warned


SINGLES = [
    lit("5", 5), lit("-1", -1), lit("16", 16), lit("-9", -9), lit("-8", -8),
    lit("8'd200", 200, 8, False), lit("2'b11", 3, 2, False), lit("4'sb1000", 8, 4, True),
    lit("4'b1111", 15, 4, False), lit("4'b1x0z", bits="1x0z", signed=False),
    lit("8'b00001x0z", bits="00001x0z", signed=False), lit("8'b1x000000", bits="1x000000", signed=False),
    lit("4'sb1x0z", bits="1x0z", signed=True), lit("'1", bits="1", unbased=True),
    lit("'x", bits="x", unbased=True),
]
DOLLAR = lit("$", 0)
RANGES = [
    (lit("2", 2), lit("5", 5)), (lit("-2", -2), lit("3", 3)), (lit("6", 6), lit("20", 20)),
    (lit("16", 16), lit("20", 20)), (lit("-20", -20), lit("-10", -10)), (lit("-9", -9), lit("-3", -3)),
    (lit("4'b1x00", bits="1x00", signed=False), lit("4'b1111", 15, 4, False)),
    (lit("5", 5), lit("2", 2)), (lit("4'b1000", 8, 4, False), lit("4'b1111", 15, 4, False)),
    (DOLLAR, lit("3", 3)), (lit("-3", -3), DOLLAR), (DOLLAR, lit("-3", -3)),
]
# The arrays that arguments pass, and their dimensions.
ARRAYS = {"queue": "[$]", "dynamic": "[]", "fixed": "[{}]"}
# Values of wildcard bins, in a list and as an array.
PATTERNS = [
    ("logic [5:0]", [lit(f"6'b{b}", bits=b, signed=False) for b in ("01x011", "00001x", "0x0100", "001xx1")]),
    ("logic signed [5:0]", [lit(f"6'sb{b}", bits=b, signed=True) for b in ("11111x", "000001", "0010xx")]),
    ("logic [2:0]", [lit("3'b1x0", bits="1x0", signed=False)]),
]
# Set expressions: an array type and its elements.
SETS = [
    ("int", [lit("-1", -1), lit("5", 5), lit("16", 16)]),
    ("logic [7:0]", [lit("8'd200", 200, 8, False), lit("8'd3", 3, 8, False),
                     lit("8'b00001x0z", bits="00001x0z", signed=False)]),
    ("logic signed [7:0]", [lit("-8'sd8", -8, 8, True), lit("8'sd7", 7, 8, True),
                            lit("-8'sd9", -9, 8, True)]),
]


@dataclass
class Cell:
    name: str
    point: Point
    place: str  # "value", "range", "set" or "transition"
    text: str  # the bins line, with SET for a set expression
    members: list  # ints or bit strings, in order, with repeats
    warnings: int
    set_decl: str = ""
    passed: tuple = ()  # the literals of the arguments p0 and p1
    array: tuple = ()  # of an argument p0: the element type, the dimension and the literals


def argument(b):
    """The type of an argument that holds a literal."""
    return f"logic {'signed ' if b.signed else ''}[{len(b.bits) - 1}:0]"


def cells():
    out = []
    for point in POINTS:
        for i, b in enumerate(SINGLES):
            member, warned = resolve_value(point, b)
            members = [] if member is None else [member]
            out.append(Cell(f"value{i}_{point.key}", point, "value", f"bins b[] = {{{b.text}}};",
                            members, int(warned)))
            # The element is written twice, and each writing warns.
            out.append(Cell(f"trans{i}_{point.key}", point, "transition",
                            f"bins t = ({b.text} => {b.text});", members, 2 * int(warned)))
            if b.unbased:
                continue
            # An argument does not write its x or z bits.
            member, warned = resolve_value(point, b, written=False)
            out.append(Cell(f"argument{i}_{point.key}", point, "value", "bins b[] = {p0};",
                            [] if member is None else [member], int(warned), passed=(b,)))
            # Read at two places, and each warns.
            out.append(Cell(f"trans_argument{i}_{point.key}", point, "transition", "bins t = (p0 => p0);",
                            [] if member is None else [member], 2 * int(warned), passed=(b,)))
        for i, (lo, hi) in enumerate(RANGES):
            members, warned = resolve_range(point, lo, hi)
            ends = [b for b in (lo, hi) if b is not DOLLAR]
            texts = ["$" if b is DOLLAR else f"p{ends.index(b)}" for b in (lo, hi)]
            out.append(Cell(f"bounds{i}_{point.key}", point, "range",
                            f"bins b[] = {{[{texts[0]}:{texts[1]}]}};", members, int(warned),
                            passed=tuple(ends)))
            out.append(Cell(f"range{i}_{point.key}", point, "range",
                            f"bins b[] = {{[{lo.text}:{hi.text}]}};", members, int(warned)))
        for i, (element, values) in enumerate(SETS):
            members, warnings = [], 0
            for b in values:
                member, warned = resolve_value(point, b, written=False)
                warnings += warned
                if member is not None:
                    members.append(member)
            texts = ", ".join(b.text for b in values)
            # The values of a set expression share its position, which warns once.
            out.append(Cell(f"set{i}_{point.key}", point, "set", "bins b[] = SET;", members,
                            min(warnings, 1),
                            f"localparam {element} SET_{{name}}[{len(values)}] = '{{{texts}}};"))
            for kind, dimension in ARRAYS.items():
                out.append(Cell(f"set_{kind}{i}_{point.key}", point, "set", "bins b[] = p0;", members,
                                min(warnings, 1), array=(element, dimension.format(len(values)), values)))
        for i, (element, values) in enumerate(PATTERNS):
            resolved = [resolve_pattern(point, b) for b in values]
            members = [m for found, _ in resolved for m in found]
            texts = ", ".join(b.text for b in values)
            # Both warn at the bin, once.
            warnings = int(any(warned for _, warned in resolved))
            out.append(Cell(f"wildcard_list{i}_{point.key}", point, "value",
                            f"wildcard bins b[] = {{{texts}}};", members, warnings))
            out.append(Cell(f"wildcard_set{i}_{point.key}", point, "set", "wildcard bins b[] = SET;",
                            members, warnings,
                            f"localparam {element} SET_{{name}}[{len(values)}] = '{{{texts}}};"))
            for kind, dimension in ARRAYS.items():
                out.append(Cell(f"wildcard_{kind}{i}_{point.key}", point, "set", "wildcard bins b[] = p0;",
                                members, warnings, array=(element, dimension.format(len(values)), values)))
    return out


def samples(point):
    """Each value of the type, the k-th smallest k + 1 times; on a four-state
    point also the patterns with x and z that the elements name."""
    out = []
    for k, v in enumerate(point.values()):
        out += [point.bits(v)] * (k + 1)
    if point.four:
        out += ["1x0z"] * 3 + ["xxxx"] * 2
    return out


def member_matches(point, member, sample):
    if isinstance(member, str):
        return member == sample
    return known(sample) and number(sample, point.signed) == member


def expected(cell):
    """The hits of b[] (one bin per distinct member) or of t, then of d."""
    point = cell.point
    values = samples(point)
    distinct = []
    for m in cell.members:
        if m not in distinct:
            distinct.append(m)
    # A default bin takes the values outside the point's value bins; the
    # values of transitions are not value bins (19.5.1; UNSPECIFIED_BEHAVIOR L11).
    declared = [] if cell.place == "transition" else [m for m in distinct if not isinstance(m, str)]
    if cell.place == "transition":
        hits = [sum(1 for a, b in zip(values, values[1:])
                    if member_matches(point, distinct[0], a) and member_matches(point, distinct[0], b))
                ] if distinct else []
    else:
        hits = [sum(member_matches(point, m, s) for s in values) for m in distinct]
    default = sum(1 for s in values if known(s) and number(s, point.signed) not in declared)
    return {"hits": hits, "defaults": [default], "warnings": cell.warnings}


def design(selected):
    """The design and, for each cell, the line of its covergroup."""
    lines = ["module top;"]
    where = {}
    for c in selected:
        lines.append(f"  {c.point.decl} v_{c.name};")
        if c.set_decl:
            lines.append("  " + c.set_decl.replace("{name}", c.name))
        body = c.text.replace("SET", f"SET_{c.name}")
        formals = ", ".join(f"{argument(b)} p{i}" for i, b in enumerate(c.passed))
        if c.array:
            formals = f"{c.array[0]} p0{c.array[1]}"
        lines.append(f"  covergroup cg_{c.name}{f'({formals})' if formals else ''}; "
                     f"cp: coverpoint v_{c.name} {{ {body} bins d = default; }} endgroup")
        where[len(lines)] = c.name
        for i, b in enumerate(c.passed):
            lines.append(f"  {argument(b)} a{i}_{c.name};")
        if c.array:
            texts = ", ".join(b.text for b in c.array[2])
            lines.append(f"  {c.array[0]} a0_{c.name}{c.array[1]} = '{{{texts}}};")
        lines.append(f"  cg_{c.name} h_{c.name}{'' if c.passed or c.array else ' = new'};")
    lines.append("  initial begin")
    for c in selected:
        if c.passed:
            lines += [f"    a{i}_{c.name} = {b.text};" for i, b in enumerate(c.passed)]
            actuals = ", ".join(f"a{i}_{c.name}" for i in range(len(c.passed)))
            lines.append(f"    h_{c.name} = new({actuals});")
        if c.array:
            lines.append(f"    h_{c.name} = new(a0_{c.name});")
    for c in selected:
        seq = samples(c.point)
        values = ", ".join(f"4'b{s}" for s in seq)
        lines.append(f"    begin automatic logic [3:0] s_{c.name}[{len(seq)}] = '{{{values}}};")
        lines.append(f"      foreach (s_{c.name}[i]) begin v_{c.name} = s_{c.name}[i]; h_{c.name}.sample();"
                     " end")
        lines.append("    end")
    lines.append("  end")
    lines.append("endmodule")
    return "\n".join(lines) + "\n", where


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--write", type=Path, help="write the design and expected counts here")
    args = parser.parse_args()
    selected = cells()
    if args.write:
        args.write.mkdir(parents=True, exist_ok=True)
        (args.write / "value_resolution.sv").write_text(design(selected)[0])
        (args.write / "value_resolution.json").write_text(
            json.dumps({c.name: expected(c) for c in selected}, indent=1))
    else:
        print(f"{len(selected)} cells")


if __name__ == "__main__":
    main()
