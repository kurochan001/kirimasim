#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The matrix of crosses (IEEE 1800-2023 19.6; ASSERTION_COVERAGE_SPEC,
"Crosses of P5.5"): arity and points x select expression x exclusion x
sampling (`sample()` or a clock edge) x bin guard.

Each cell is a covergroup with the points of its cross and one cross with a
counted bin of the select expression under test, perhaps with an `iff`, and
perhaps an `ignore_bins` or an `illegal_bins` whose `iff` stays false in the
main design. A few more cells hit an illegal bin and run alone. The model
below is written from 19.5 and 19.6 and shares no code with kirimasim: it
takes the bins of each point from their declarations, the tuples of each
select expression as sets, the automatic bins as the tuples no bin of the
cross chooses, and the hits of a sequence of samples. The same cells can also
pass the numbers of the bins of the points, of the cross or of both as
arguments of the covergroup, whose construction then lays the bins out
("Bins that read values of the run").
tests/cli/run_coverage_cross_forms.py runs the cells on both tiers and from
saved SIR, and compares the coverage file and the queries."""

import argparse
import itertools
import json
import re
from dataclasses import dataclass, field
from pathlib import Path


@dataclass(frozen=True)
class Bin:
    name: str  # the bins declaration
    values: tuple  # the values of a value bin, or of the last item of a transition
    transition: tuple = ()  # the values of a transition, in order


@dataclass(frozen=True)
class Point:
    key: str
    var: str
    decl: str  # declaration of the variable
    width: int
    text: str  # the coverpoint declaration, or "" for a crossed variable
    bins: tuple

    def lo_hi(self):
        return 0, (1 << self.width) - 1


def auto(width):
    return tuple(Bin("auto", (v,)) for v in range(1 << width))


# Points: value bins with arrays, a with clause, overlapping bins, a
# transition bin (whose values in a cross are those of its last item), and
# crossed variables, which declare implicit coverpoints with automatic bins.
PA = Point("pa", "a", "bit [3:0]", 4,
           "pa: coverpoint a { bins lo[] = {[0:2]}; bins mid = {[3:9]}; bins hi = {[10:15]}; }",
           (Bin("lo", (0,)), Bin("lo", (1,)), Bin("lo", (2,)), Bin("mid", tuple(range(3, 10))),
            Bin("hi", tuple(range(10, 16)))))
PB = Point("pb", "b", "bit [2:0]", 3,
           "pb: coverpoint b { bins e[] = pb with (item % 2 == 0); bins odd = {1, 3, 5, 7}; }",
           (Bin("e", (0,)), Bin("e", (2,)), Bin("e", (4,)), Bin("e", (6,)), Bin("odd", (1, 3, 5, 7))))
# Overlapping bins: a sample of 1 or 2 hits two tuples of a cross, which a
# bin of the cross counts once.
PC = Point("pc", "c", "logic [1:0]", 2, "pc: coverpoint c { bins low = {[0:2]}; bins high = {[1:3]}; }",
           (Bin("low", (0, 1, 2)), Bin("high", (1, 2, 3))))
# Value bins come before transition bins in a point's bin order.
PD = Point("pd", "d", "bit [1:0]", 2, "pd: coverpoint d { bins t = (1 => 2); bins v[] = {0, 3}; }",
           (Bin("v", (0,)), Bin("v", (3,)), Bin("t", (2,), (1, 2))))
# A crossed variable has the automatic bins of its type: one per value here.
VA = Point("a", "a", "bit [3:0]", 4, "", auto(4))
VB = Point("b", "b", "bit [2:0]", 3, "", auto(3))

CROSSES = {
    "x2": (PA, PB),
    "x2t": (PD, PB),
    "x3": (PA, PB, PC),
    "x4": (PA, PB, PC, PD),
    "xv": (VA, VB),
}


# Select expressions as small trees: ("binsof", point index, bin name or None,
# intersect list or None), ("not", e), ("and", l, r), ("or", l, r),
# ("cross",), ("with", e, function name, matches), ("set", tuples, matches).
# An intersect list holds values and (low, high) ranges.
def binsof(k, name=None, inter=None):
    return ("binsof", k, name, inter)


FILTERS = {
    # name: (SystemVerilog text over the point names, model)
    "sum": ("{0} + {1} < 5", lambda v: v[0] + v[1] < 5),
    "gt": ("{0} > {1}", lambda v: v[0] > v[1]),
    "eq": ("{0} == {1}", lambda v: v[0] == v[1]),
    "odd": ("({0} ^ {1}) % 2 == 1", lambda v: (v[0] ^ v[1]) % 2 == 1),
}


def selects(points):
    """The select expressions of a cross with these points."""
    p0, p1 = points[0], points[1]
    first = p0.bins[-1].name  # a declaration of the first point
    second = p1.bins[0].name
    tuples = [tuple(((i * 3 + k * 5) % (1 << p.width)) for k, p in enumerate(points))
              for i in range(6)]
    tuples.append(tuples[0])  # a repeated value tuple counts once
    # A second value tuple in the bin tuple of tuples[1], where the first
    # point's bin has another value, so that `matches 2` can choose it.
    second_value = [v for b in p0.bins if not b.transition and tuples[1][0] in b.values
                    for v in b.values if v != tuples[1][0]]
    extra = ((second_value[0],) + tuples[1][1:] if second_value else
             tuple((v + 1) % (1 << p.width) for v, p in zip(tuples[1], points)))
    out = {
        "binsof": binsof(0),
        "intersect": binsof(0, inter=[(1, 3)]),
        "not_intersect": ("not", binsof(0, inter=[(1, 3)])),
        "bin_and": ("and", binsof(0, first), binsof(1, inter=[2, (5, 6)])),
        "bin_or": ("or", binsof(0, first), binsof(1, second)),
        "and_or": ("or", ("and", binsof(0, inter=[0, (12, 15)]), binsof(1, inter=[(0, 1)])),
                   binsof(len(points) - 1, inter=[2])),
        "cross_with": ("with", ("cross",), "sum", None),
        "with_matches": ("with", binsof(0), "gt", 2),
        "with_all": ("with", binsof(1, inter=[(0, 3)]), "eq", "$"),
        "with_odd": ("with", ("cross",), "odd", 3),
        "set": ("set", tuples, None),
        "set_matches": ("set", tuples + [extra], 2),
        "set_all": ("set", [tuple(v for v in vals) for vals in itertools.product(
            *[(0,) if k else (0, 1, 2) for k in range(len(points))])], "$"),
    }
    if p0.var in ("a",) and p0.text == "":
        # binsof of a crossed variable names its implicit coverpoint.
        out = {k: v for k, v in out.items() if k in
               ("binsof", "intersect", "not_intersect", "cross_with", "with_matches", "set")}
    return out


EXCLUSIONS = {
    "none": None,
    "ignore": ("ignore", binsof(1, inter=[(4, 5)])),
    "illegal": ("illegal", ("and", binsof(0, inter=[(0, 1)]), binsof(1, inter=[7]))),
}


def render(e, points, cross):
    names = [p.key for p in points]
    kind = e[0]
    if kind == "binsof":
        _, k, name, inter = e
        text = f"binsof({names[k]}{'.' + name if name else ''})"
        if inter is not None:
            items = ", ".join(f"[{v[0]}:{v[1]}]" if isinstance(v, tuple) else str(v) for v in inter)
            text += f" intersect {{{items}}}"
        return text
    if kind == "not":
        return "!" + render(e[1], points, cross)
    if kind in ("and", "or"):
        op = " && " if kind == "and" else " || "
        return "(" + render(e[1], points, cross) + op + render(e[2], points, cross) + ")"
    if kind == "cross":
        return cross
    if kind == "with":
        text = FILTERS[e[2]][0].format(*names)
        out = f"{render(e[1], points, cross)} with ({text})"
        return out + (f" matches {e[3]}" if e[3] is not None else "")
    if kind == "set":
        items = ", ".join("'{" + ", ".join(str(v) for v in t) + "}" for t in e[1])
        return f"'{{{items}}}" + (f" matches {e[2]}" if e[2] is not None else "")
    raise ValueError(kind)


def tuples_of(points):
    return list(itertools.product(*[range(len(p.bins)) for p in points]))


def evaluate(e, points):
    """The set of bin tuples a select expression chooses (19.6.1)."""
    every = tuples_of(points)
    kind = e[0]
    if kind == "binsof":
        _, k, name, inter = e
        bins = points[k].bins

        def meets(b):
            if name is not None and b.name != name:
                return False
            if inter is None:
                return True
            for v in inter:
                lo, hi = v if isinstance(v, tuple) else (v, v)
                if any(lo <= x <= hi for x in b.values):
                    return True
            return False
        return {t for t in every if meets(bins[t[k]])}
    if kind == "not":
        return set(every) - evaluate(e[1], points)
    if kind == "and":
        return evaluate(e[1], points) & evaluate(e[2], points)
    if kind == "or":
        return evaluate(e[1], points) | evaluate(e[2], points)
    if kind == "cross":
        return set(every)
    if kind == "with":
        under = evaluate(e[1], points)
        test = FILTERS[e[2]][1]
        need = e[3]
        out = set()
        for t in under:
            values = [sorted(set(points[k].bins[b].values)) for k, b in enumerate(t)]
            satisfied = [test(v) for v in itertools.product(*values)]
            if need == "$":
                ok = all(satisfied)
            else:
                ok = sum(satisfied) >= (need or 1)
            if ok:
                out.add(t)
        return out
    if kind == "set":
        need = e[2]
        distinct = set(e[1])
        out = set()
        for t in every:
            values = [set(points[k].bins[b].values) for k, b in enumerate(t)]
            present = sum(all(v[k] in values[k] for k in range(len(t))) for v in distinct)
            size = 1
            for v in values:
                size *= len(v)
            if (present == size if need == "$" else present >= (need or 1)) and present:
                out.add(t)
        return out
    raise ValueError(kind)


@dataclass
class Cell:
    name: str
    cross: str
    select: str
    exclusion: str
    clocked: bool
    guarded: bool
    samples: list = field(default_factory=list)  # (values per variable, en, ill)
    error_at: int = -1  # the sample that hits the illegal bin, for an error cell


def layout(cell):
    """The counted bins of the cross (as tuple sets) in counter order, and
    the illegal tuples."""
    points = CROSSES[cell.cross]
    chosen = evaluate(selects(points)[cell.select], points)
    excluded, illegal = set(), set()
    exclusion = EXCLUSIONS[cell.exclusion]
    if exclusion:
        excluded = evaluate(exclusion[1], points)
        if exclusion[0] == "illegal":
            illegal = excluded
    every = tuples_of(points)
    bins = []
    if chosen - excluded:
        bins.append(("user", chosen - excluded))
    for t in every:
        if t not in chosen and t not in excluded:
            bins.append(("auto", {t}))
    return bins, illegal


def point_hits(points, samples):
    """For each sample, the bins each point hits (19.5)."""
    out = []
    previous = {}
    for values, _, _ in samples:
        hits = []
        for p in points:
            v = values[p.var]
            h = []
            for i, b in enumerate(p.bins):
                if b.transition:
                    if previous.get(p.var) == b.transition[0] and v == b.transition[1]:
                        h.append(i)
                elif v in b.values:
                    h.append(i)
            hits.append(h)
        for p in points:
            previous[p.var] = values[p.var]
        out.append(hits)
    return out


def expected(cell):
    points = CROSSES[cell.cross]
    bins, illegal = layout(cell)
    counts = [0] * len(bins)
    error = None
    for n, (hits, (values, en, ill)) in enumerate(zip(point_hits(points, cell.samples),
                                                      cell.samples)):
        sampled = set(itertools.product(*hits))
        if ill and sampled & illegal:
            error = n
            break
        for i, (kind, tuples) in enumerate(bins):
            if kind == "user" and cell.guarded and not en:
                continue
            if sampled & tuples:
                counts[i] += 1
    covered = sum(1 for c in counts if c >= 1)
    return {"hits": counts, "covered": covered, "total": len(bins), "error": error}


VARIABLES = {"a": 4, "b": 3, "c": 2, "d": 2}


def make_samples(seed, count, error_at=-1):
    """A fixed pseudo-random sequence of samples: values, the bin guard, and
    the guard of the illegal bin, true only at error_at."""
    state = seed * 2654435761 % (1 << 32) or 1
    out = []
    for n in range(count):
        values = {}
        for var, width in VARIABLES.items():
            state = (state * 1103515245 + 12345) % (1 << 31)
            values[var] = (state >> 8) % (1 << width)
        state = (state * 1103515245 + 12345) % (1 << 31)
        en = (state >> 9) % 4 != 0
        out.append((values, en, n == error_at))
    if error_at >= 0:
        # The sample at error_at hits the illegal tuples: a in [0:1], b == 7,
        # and d in a value bin of pd.
        out[error_at][0].update(a=1, b=7, d=0)
    return out


def cells():
    out = []
    seed = 1
    for cross, points in CROSSES.items():
        for select in selects(points):
            for exclusion in EXCLUSIONS:
                for clocked in (False, True):
                    guarded = (seed % 3) == 0
                    name = f"{cross}_{select}_{exclusion}_{'clk' if clocked else 'smp'}"
                    out.append(Cell(name, cross, select, exclusion, clocked, guarded,
                                    make_samples(seed, 48)))
                    seed += 1
    return out


def error_cells():
    """Cells that hit the illegal bin while its guard holds."""
    out = []
    for i, (cross, clocked) in enumerate([("x2", False), ("x2", True), ("x3", False),
                                          ("x4", True)]):
        at = 5 + 3 * i
        out.append(Cell(f"err_{cross}_{'clk' if clocked else 'smp'}", cross, "intersect",
                        "illegal", clocked, False, make_samples(100 + i, 20, at), at))
    return out


def covergroup(c, passed=""):
    """The lines of the covergroup and the arguments of its construction:
    `passed` names whose numbers are arguments, "points" or "cross"."""
    points = CROSSES[c.cross]
    lines = [""]
    numbers = set()

    def written(part, text):
        if part not in passed:
            return text
        numbers.update(int(n) for n in re.findall(r"\b\d+\b", text))
        return re.sub(r"\b(\d+)\b", r"n\1", text)

    for p in points:
        if p.text:
            text = p.text.replace(f"coverpoint {p.var} ", f"coverpoint {p.var}_{c.name} ").replace(
                f"coverpoint {p.var};", f"coverpoint {p.var}_{c.name};")
            lines.append("    " + written("points", text))
    cross = "x"
    targets = ", ".join(p.key if p.text else f"{p.var}_{c.name}" for p in points)
    names = points if all(p.text for p in points) else [
        Point(f"{p.var}_{c.name}", p.var, p.decl, p.width, p.text, p.bins) for p in points]
    select = render(selects(points)[c.select], names, cross)
    guard = f" iff (en_{c.name})" if c.guarded else ""
    body = [f"bins s = {select}{guard};"]
    exclusion = EXCLUSIONS[c.exclusion]
    if exclusion:
        kind = "ignore_bins" if exclusion[0] == "ignore" else "illegal_bins"
        ill = f" iff (ill_{c.name})" if exclusion[0] == "illegal" else ""
        body.append(f"{kind} e = {render(exclusion[1], names, cross)}{ill};")
    lines.append(f"    {cross}: cross {targets} {{ {written('cross', ' '.join(body))} }}")
    lines.append("  endgroup")
    clock = f" @(posedge clk_{c.name})" if c.clocked else ""
    formals = f"({', '.join(f'int n{n}' for n in sorted(numbers))})" if numbers else ""
    lines[0] = f"  covergroup cg_{c.name}{formals}{clock};"
    return lines, sorted(numbers)


# Whose numbers the cells pass as arguments, in turn: the six cells of a
# select expression over the points of a cross have each of them twice.
PASSED = ("points", "cross", "points and cross")


def design(selected, report=True, passed=False):
    """The design and, for each cell, the lines of its covergroup, its
    construction and its sampling loop."""
    lines = ["module top;"]
    if passed:
        lines.append(f"  int v[16] = '{{{', '.join(map(str, range(16)))}}};")
    where = {}
    for i, c in enumerate(selected):
        for var, width in VARIABLES.items():
            kind = "logic" if var == "c" else "bit"
            lines.append(f"  {kind} [{width - 1}:0] {var}_{c.name};")
        lines.append(f"  bit en_{c.name}, ill_{c.name}, clk_{c.name};")
        start = len(lines) + 1
        group, numbers = covergroup(c, PASSED[i % len(PASSED)] if passed else "")
        lines += group
        for n in range(start, len(lines) + 1):
            where[n] = c.name
        # The construction reads variables, which are not constant.
        actuals = f"({', '.join(f'v[{n}]' for n in numbers)})" if numbers else ""
        lines.append(f"  cg_{c.name} h_{c.name} = new{actuals};")
        where[len(lines)] = c.name
    lines.append("  initial begin")
    for c in selected:
        # Each sample packs its values, the bin guard and the illegal guard.
        lines.append("    begin")
        packed = []
        for values, en, ill in c.samples:
            word = 0
            for var, width in VARIABLES.items():
                word = (word << width) | values[var]
            packed.append(str((word << 2) | (int(en) << 1) | int(ill)))
        lines.append(f"      automatic bit [12:0] s[{len(packed)}] = '{{{', '.join(packed)}}};")
        step = f"#1 clk_{c.name} = 1; #1 clk_{c.name} = 0;" if c.clocked else f"h_{c.name}.sample();"
        lines.append(f"      foreach (s[i]) begin {{a_{c.name}, b_{c.name}, c_{c.name}, d_{c.name}, "
                     f"en_{c.name}, ill_{c.name}}} = s[i]; {step} end")
        # An illegal bin is reported at the call of sample(), or for a
        # clock edge at the construction.
        where[len(lines)] = c.name
        lines.append("    end")
    if report:
        lines.append("    begin int n, t;")
        for c in selected:
            lines.append(f"      void'(h_{c.name}.x.get_inst_coverage(n, t));"
                         f" $display(\"Q {c.name} %0d %0d\", n, t);")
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
        (args.write / "cross_forms.sv").write_text(design(selected)[0])
        (args.write / "cross_forms.json").write_text(
            json.dumps({c.name: expected(c) for c in selected}, indent=1))
    else:
        print(f"{len(selected)} cells, {len(error_cells())} error cells")


if __name__ == "__main__":
    main()
