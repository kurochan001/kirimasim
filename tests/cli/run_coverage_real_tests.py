#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Coverpoints of real expressions and tolerance ranges (IEEE 1800-2023
19.5.1, 19.5.7, 19.7.1, 11.4.13; ASSERTION_COVERAGE_SPEC, "Coverpoints of real
expressions") against a model with exact fractions.

A random covergroup has one to three points, each real, shortreal, an integer
read as real or an integral one with tolerance ranges. The matrix crosses the
form of a bin (one bin, an open array, a fixed array, ignored, illegal,
default), of an entry (a value, a range, a range with $, an empty one, both
tolerances) and of its spelling (a literal, an integer, a parameter, an
argument of the constructor), the place of real_interval, and the container (a
module, a class, arguments of sample, a ref argument, a sampling event). Every
design runs on both tiers, from source and from saved SIR."""

import argparse
from dataclasses import dataclass, field
from fractions import Fraction as F
import json
from pathlib import Path
import random
import subprocess
import tempfile

PARAMETERS = {"P_HALF": F(1, 2), "P_TWO": F(2), "P_NEG": F(-5, 4)}


def number(value, integer=False):
    if integer:
        return str(int(value))
    text = f"{float(value):.10g}"
    return text if any(c in text for c in ".e") else text + ".0"


@dataclass
class Entry:
    """A value, or a range whose bounds are None for $."""
    text: str
    low: F | None
    high: F | None
    value: bool = False


@dataclass
class Bin:
    kind: str           # bins, ignore_bins, illegal_bins, default
    shape: object       # None, "open" or a number
    entries: list
    guard: bool = False
    name: str = ""


@dataclass
class Point:
    name: str
    type: str           # real, shortreal, int
    interval: F | None
    bins: list = field(default_factory=list)


@dataclass
class Group:
    name: str
    container: str
    points: list
    interval: F | None
    cross: list | None
    formals: list
    samples: list


# The model: an item is (low, high, whether high is out), with None for $.
def items_of(entry, integral, interval, divide):
    if entry.low is not None and entry.high is not None and entry.low > entry.high:
        return []
    if integral:
        return [(F(n), F(n), False) for n in range(int(entry.low), int(entry.high) + 1)]
    if entry.value or not divide or entry.low is None or entry.high is None:
        return [(entry.low, entry.high, False)]
    count = -((entry.low - entry.high) // interval) if entry.high > entry.low else 1
    out = []
    for i in range(count):
        low = entry.low + i * interval
        last = i + 1 == count
        out.append((low, entry.high if last else low + interval, not last))
    return out


def holds(item, x):
    low, high, out = item
    return (low is None or x >= low) and (high is None or (x < high if out else x <= high))


def covered(item, excluded):
    """Whether closed ranges take every number of an item."""
    low, high, _ = item
    merged = []
    big = F(10**9)
    for l, h, _ in sorted(excluded, key=lambda r: -big if r[0] is None else r[0]):
        l, h = -big if l is None else l, big if h is None else h
        if merged and l <= merged[-1][1]:
            merged[-1][1] = max(merged[-1][1], h)
        else:
            merged.append([l, h])
    low, high = -big if low is None else low, big if high is None else high
    return any(l <= low and high <= h for l, h in merged)


@dataclass
class Counter:
    items: list
    guard: bool
    bin: Bin


def layout(group, point):
    integral = point.type == "int"
    interval = point.interval or group.interval or F(1)
    excluded, declared, counters = [], [], []
    for b in point.bins:
        if b.kind == "default":
            continue
        array = b.kind == "bins" and b.shape is not None
        items, seen = [], set()
        for e in b.entries:
            for item in items_of(e, integral, interval, array):
                # A real value and a range of that one number have two names.
                key = (item, e.value and not integral)
                if array and b.shape == "open" and key in seen:
                    continue
                seen.add(key)
                items.append(item)
        declared += items
        if b.kind != "bins":
            excluded += items
            continue
        if b.shape is None:
            shares = [items] if items else []
        elif b.shape == "open":
            shares = [[i] for i in items]
        else:
            count = min(b.shape, len(items))
            per = len(items) // count if count else 0
            shares = [items[i * per:None if i + 1 == count else (i + 1) * per]
                      for i in range(count)]
        counters += [Counter(s, b.guard, b) for s in shares]
    if integral:
        gone = [c for c in counters if all(i in excluded for i in c.items)]
    else:
        gone = [c for c in counters if all(covered(i, excluded) for i in c.items)]
    return [c for c in counters if c not in gone], excluded, declared


def expected(group):
    plans = [layout(group, p) for p in group.points]
    hits = [[0] * len(c) for c, _, _ in plans]
    defaults = [0 for _ in plans]
    cross = {}
    for values, guard in group.samples:
        matched = []
        for k, (x, (counters, excluded, declared)) in enumerate(zip(values, plans)):
            out = any(holds(i, x) for i in excluded)
            now = [n for n, c in enumerate(counters)
                   if (guard or not c.guard) and not out and any(holds(i, x) for i in c.items)]
            for n in now:
                hits[k][n] += 1
            matched.append(now)
            if any(b.kind == "default" for b in group.points[k].bins):
                defaults[k] += not any(holds(i, x) for i in declared)
        if group.cross is not None:
            for a in matched[0]:
                for b in matched[1]:
                    cross[a, b] = cross.get((a, b), 0) + 1
    result = {}
    for k, p in enumerate(group.points):
        result[p.name] = hits[k]
        if any(b.kind == "default" for b in p.bins):
            result[p.name + ".default"] = [defaults[k]]
    if group.cross is not None:
        # The tuples that binsof(...) intersect chooses are one bin, the
        # others one each; of two items a common number is needed.
        def meets(a, b):
            low = max((x for x in (a[0], b[0]) if x is not None), default=None)
            highs = [(h, o) for _, h, o in (a, b) if h is not None]
            if low is None or not highs:
                return True
            high = min(h for h, _ in highs)
            return low < high or (low == high and not any(o for h, o in highs if h == high))

        integral = group.points[0].type == "int"
        chosen = [i for e in group.cross for i in items_of(e, integral, F(1), False)]
        excluded = plans[0][1]

        def picked(counter):
            # The generator keeps intersect lists clear of what is excluded.
            return any(meets(i, c) for i in counter.items for c in chosen
                       if not covered((max(x for x in (i[0], c[0], F(-10**6)) if x is not None),) +
                                      (min(x for x in (i[1], c[1], F(10**6)) if x is not None),
                                       False), excluded))

        first = [picked(c) for c in plans[0][0]]
        size = len(plans[1][0])
        tuples = [(a, b) for a in range(len(first)) for b in range(size)]
        out = []
        if any(first) and size:
            out.append(sum(any((a, b) == t for t in tuples if first[t[0]] and t in now)
                           for now in crossings(group, plans) for a, b in [next(
                               (t for t in now if first[t[0]]), (-1, -1))]))
        out += [cross.get(t, 0) for t in tuples if not first[t[0]]]
        result["x"] = out
    return result


def crossings(group, plans):
    """The tuples that each sample hits."""
    for values, guard in group.samples:
        matched = []
        for x, (counters, excluded, _) in zip(values, plans):
            out = any(holds(i, x) for i in excluded)
            matched.append([n for n, c in enumerate(counters)
                            if (guard or not c.guard) and not out and
                            any(holds(i, x) for i in c.items)])
        yield [(a, b) for a in matched[0] for b in matched[1]]


# The generator.
def spell(rng, value, integral, formals):
    choice = rng.randrange(6)
    if choice == 0 and not integral:
        for name, v in PARAMETERS.items():
            if v == value:
                return name
    if choice == 1 and formals is not None and len(formals) < 6:
        name = f"f{len(formals)}"
        formals.append((name, value, integral))
        return name
    if choice == 2 and value.denominator == 1:
        return str(int(value)) if value >= 0 else f"-{int(-value)}"
    if choice == 3 and not integral:
        half = value / 2
        return f"({number(half)} + {number(value - half)})"
    return number(value, integral)


def entry(rng, integral, step, formals, tolerance=True):
    grid = lambda: F(rng.randint(-12, 24)) if integral else rng.randint(-12, 24) * step
    s = lambda v: spell(rng, v, integral, formals)
    kind = rng.choice(["value", "value", "range", "range", "range", "low", "high", "empty",
                       "absolute", "relative"])
    if kind == "value":
        v = grid()
        return Entry(s(v), v, v, True)
    if kind in ("absolute", "relative") and tolerance:
        a = grid()
        if kind == "absolute":
            t = rng.randint(-4, 12) * (F(1, 2) if integral else step)
            # The tolerance of an integral value is truncated (11.4.13).
            part = F(int(t)) if integral else t
            text = f"[{s(a)} +/- {number(t) if t.denominator > 1 else s(t)}]"
        else:
            t = F(rng.choice([25, 50, 100, -50]))
            part = a * t / 100
            if integral:
                part = F(int(part))  # truncated
            text = f"[{s(a)} +%- {number(t)}]"
        low, high = sorted((a - part, a + part))
        return Entry(text, low, high)
    a, b = sorted((grid(), grid()))
    if kind == "empty" and a != b:
        return Entry(f"[{s(b)}:{s(a)}]", b, a)
    if kind == "low" and not integral:
        return Entry(f"[$:{s(b)}]", None, b)
    if kind == "high" and not integral:
        return Entry(f"[{s(a)}:$]", a, None)
    return Entry(f"[{s(a)}:{s(b)}]", a, b)


def group(rng, n):
    container = rng.choice(["module", "module", "class", "sample", "ref", "event"])
    formals = [] if container in ("module", "ref") and rng.random() < 0.6 else None
    # Steps that a float holds exactly, so that a shortreal has each value.
    step = rng.choice([F(1, 4), F(1, 2), F(1)])
    g = Group(f"g{n}", container, [], rng.choice([None, None, F(1, 2), F(3, 4)]), None, formals,
              [])
    for k in range(rng.randint(1, 3)):
        kind = rng.choice(["real", "real", "real", "shortreal", "integer", "int"])
        integral = kind == "int"
        p = Point(f"p{k}", kind, rng.choice([None, F(1, 4), F(3, 2)]) if not integral else None)
        for b in range(rng.randint(1, 3)):
            shape = rng.choice([None, "open", "open", rng.randint(1, 7)])
            p.bins.append(Bin("bins", shape, [entry(rng, integral, step, formals)
                                             for _ in range(rng.randint(1, 4))],
                              rng.random() < 0.2, f"b{b}"))
        if rng.random() < 0.4:
            p.bins.append(Bin("ignore_bins", None, [entry(rng, integral, step, formals)
                                                   for _ in range(rng.randint(1, 2))], False, "i"))
        if rng.random() < 0.4:
            p.bins.append(Bin("default", None, [], False, "d"))
        rng.shuffle(p.bins)
        g.points.append(p)
    if len(g.points) > 1 and rng.random() < 0.6:
        integral = g.points[0].type == "int"
        g.cross = [entry(rng, integral, step, formals) for _ in range(rng.randint(1, 2))]
    for _ in range(12):
        values = []
        for p in g.points:
            whole = p.type in ("int", "integer")
            values.append(F(rng.randint(-14, 26)) if whole else
                          rng.randint(-28, 52) * step / 2 + rng.choice([0, 0, F(1, 64)]))
        g.samples.append((values, rng.random() < 0.7))
    return g


def declaration(g):
    types = {"real": "real", "shortreal": "shortreal", "integer": "int", "int": "int"}
    head = f"covergroup {g.name}"
    arguments = []
    if g.container == "ref":
        arguments += [f"ref {types[p.type]} r{k}" for k, p in enumerate(g.points)]
    if g.formals:
        arguments += [f"input {'int' if i else 'real'} {name}" for name, _, i in g.formals]
    if arguments:
        head += " (" + ", ".join(arguments) + ")"
    if g.container == "sample":
        head += " with function sample (" + ", ".join(
            f"{types[p.type]} s{k}" for k, p in enumerate(g.points)) + ", bit on)"
    if g.container == "event":
        head += f" @(posedge clk_{g.name})"
    source = {"sample": "s{k}", "ref": "r{k}", "class": "m{k}"}.get(g.container,
                                                                   f"{g.name}_v{{k}}")
    guard = {"sample": "on", "class": "on"}.get(g.container, f"{g.name}_on")
    lines = [head + ";"]
    if g.interval is not None:
        lines.append(f"  type_option.real_interval = {number(g.interval)};")
    for k, p in enumerate(g.points):
        declared = "real " if p.type == "integer" else ""
        lines.append(f"  {declared}{p.name}: coverpoint {source.format(k=k)} {{")
        if p.interval is not None:
            lines.append(f"    type_option.real_interval = {number(p.interval)};")
        for b in p.bins:
            if b.kind == "default":
                lines.append(f"    bins {b.name} = default;")
                continue
            shape = {None: "", "open": "[]"}.get(b.shape, f"[{b.shape}]")
            iff = f" iff ({guard})" if b.guard else ""
            lines.append(f"    {b.kind} {b.name}{shape} = {{"
                         f"{', '.join(e.text for e in b.entries)}}}{iff};")
        lines.append("  }")
    if g.cross is not None:
        lines.append(f"  x: cross p0, p1 {{ bins q = binsof(p0) intersect {{"
                     f"{', '.join(e.text for e in g.cross)}}}; }}")
    lines.append("endgroup")
    return lines, types


def design(groups):
    out = ["module t;"]
    out += [f"  localparam real {name} = {number(v)};" for name, v in PARAMETERS.items()]
    body = []
    for g in groups:
        lines, types = declaration(g)
        variables = [f"{types[p.type]} {{0}}{k};" for k, p in enumerate(g.points)]
        actuals = []
        if g.container == "ref":
            actuals += [f"{g.name}_v{k}" for k in range(len(g.points))]
        if g.formals:
            actuals += [number(v, i) for _, v, i in g.formals]
        new = f"new({', '.join(actuals)})" if actuals else "new"
        if g.container == "class":
            out.append(f"  class c_{g.name};")
            out += ["    " + v.format("m") for v in variables] + ["    bit on;"]
            out += ["    " + line for line in lines]
            out += [f"    function new(); {g.name} = new; endfunction", "  endclass",
                    f"  c_{g.name} o_{g.name} = new;"]
        else:
            out += ["  " + v.format(g.name + "_v") for v in variables]
            out.append(f"  bit {g.name}_on;")
            if g.container == "event":
                out.append(f"  bit clk_{g.name};")
            out += ["  " + line for line in lines]
            out.append(f"  {g.name} o_{g.name} = {new};")
        for values, guard in g.samples:
            text = [number(v, p.type in ("int", "integer")) for v, p in zip(values, g.points)]
            if g.container == "sample":
                body.append(f"    o_{g.name}.sample({', '.join(text)}, {int(guard)});")
                continue
            place = f"o_{g.name}.m" if g.container == "class" else f"{g.name}_v"
            on = f"o_{g.name}.on" if g.container == "class" else f"{g.name}_on"
            body.append("    " + " ".join(f"{place}{k} = {t};" for k, t in enumerate(text)) +
                        f" {on} = {int(guard)};")
            if g.container == "event":
                body.append(f"    #1 clk_{g.name} = 1; #1 clk_{g.name} = 0;")
            elif g.container == "class":
                body.append(f"    o_{g.name}.{g.name}.sample();")
            else:
                body.append(f"    o_{g.name}.sample();")
    return "\n".join(out + ["  initial begin"] + body + ["  end", "endmodule", ""])


def run(exe, work, *args, code=0):
    result = subprocess.run([exe, *args], cwd=work, capture_output=True, text=True, timeout=600)
    assert result.returncode == code, (args, result.returncode, result.stderr[-3000:])
    return result


def counts(path):
    doc = json.loads(path.read_text())
    names = {tuple(i["id"]): i["type"].split(".")[-1].split("::")[-1] for i in doc["instances"]}
    out = {name: {} for name in names.values()}
    for row in doc["points"]:
        label = row["label"] + (".default" if row["kind"].endswith("default-bin") else "")
        out[names[tuple(row["instance"])]].setdefault(label, []).append(row["hits"])
    return out


def check(exe, work, groups, name):
    source = work / f"{name}.sv"
    source.write_text(design(groups))
    (work / f"{name}.sir").write_text(run(exe, work, "--dump-sir=1", source.name).stdout)
    want = {g.name: {k: v for k, v in expected(g).items() if v} for g in groups}
    for tier in ("vm", "native"):
        for form in ([source.name], [f"--load-sir={name}.sir"]):
            run(exe, work, f"--tier={tier}", f"--coverage={name}.json", *form)
            got = counts(work / f"{name}.json")
            for g in groups:
                assert got[g.name] == want[g.name], (
                    tier, form, g.name, got[g.name], want[g.name], "\n".join(declaration(g)[0]),
                    [[str(x) for x in v] + [on] for v, on in g.samples])


# The bins that the standard shows in 19.5.1, by samples that tell them apart,
# with the intervals of a decimal size, which no binary number has.
CLAUSE = """module t;
  real a;
  covergroup cg;
    a1: coverpoint a { bins b[] = {[0.75:0.85]}; }
    a2: coverpoint a { bins b[3] = {[0.75:0.85]}; }
    a3: coverpoint a { bins b[] = {[1.0:5.0]}; }
    a5: coverpoint a { bins b = {[0.1:$]}; bins d = default; }
    b1: coverpoint a { type_option.real_interval = 0.01; bins b[] = {[0.75:0.85]}; }
    b2: coverpoint a { type_option.real_interval = 0.01; bins b[] = {[0.75:0.85], [0.90:0.92]}; }
    b3: coverpoint a { type_option.real_interval = 0.01; bins b[] = {[0.75:0.80], 0.902}; }
    b5: coverpoint a { type_option.real_interval = 0.01;
                       bins b[] = {[0.75:0.85], [0.753+/-0.01], 0.902}; }
    c1: coverpoint a { bins b[] = {[1.0:3.0], 7.5, [8.5+/-0.1]}; }
    c2: coverpoint a { bins b[] = {[1.0:4.0], [2.0:5.0], [1.1:3.1], 3.3, [1.5+/-0.5]}; }
    c3: coverpoint a { type_option.real_interval = 0.1; bins b[] = {[1.0:4.0], [2.0:5.0]}; }
  endgroup
  cg g = new;
  int c, n;
  `define SHOW(p) void'(g.p.get_inst_coverage(c, n)); $write(" %0d/%0d", c, n);
  task show(real v);
    a = v; g.sample();
    $write("%0.3f:", v);
    `SHOW(a1) `SHOW(a2) `SHOW(a3) `SHOW(a5) `SHOW(b1) `SHOW(b2) `SHOW(b3) `SHOW(b5) `SHOW(c1)
    `SHOW(c2) `SHOW(c3)
    $display;
  endtask
  initial begin
    show(0.755); show(0.85); show(0.902); show(1.5); show(2.0); show(3.3); show(5.0);
    $display("%0.2f %0.2f %0.2f", cg::type_option.real_interval, cg::a1::type_option.real_interval,
             g.b1.type_option.real_interval);
  end
endmodule
"""
# b1 has 10 intervals of 0.01, b2 2 more, b3 5 and a value, b5 10, 2 and 1; c1
# has 4 bins and c2 9 (19.5.1 names them); c3 has 30 intervals up to 4.0 and 30
# from 2.0, of which 19 are the same: 2.0 to 3.9, but the last to 4.0 ends the
# first range with its bound.
CLAUSE_OUTPUT = """\
0.755: 1/1 1/1 0/4 1/1 1/10 1/12 1/6 2/13 0/4 0/9 0/41
0.850: 1/1 1/1 0/4 1/1 2/10 2/12 1/6 3/13 0/4 0/9 0/41
0.902: 1/1 1/1 0/4 1/1 2/10 3/12 2/6 4/13 0/4 0/9 0/41
1.500: 1/1 1/1 1/4 1/1 2/10 3/12 2/6 4/13 1/4 3/9 1/41
2.000: 1/1 1/1 2/4 1/1 2/10 3/12 2/6 4/13 2/4 4/9 2/41
3.300: 1/1 1/1 3/4 1/1 2/10 3/12 2/6 4/13 2/4 7/9 3/41
5.000: 1/1 1/1 4/4 1/1 2/10 3/12 2/6 4/13 2/4 8/9 4/41
1.00 1.00 0.01
"""

# (what the module holds, an error or a warning, whether the design runs).
MESSAGES = [
    ("covergroup cg; cp: coverpoint r { type_option.real_interval = /*@*/0; bins a = {1.0}; } "
     "endgroup", "error: a real_interval that is not positive (19.7.1)", 2),
    ("covergroup cg; type_option.real_interval = /*@*/-1.0; cp: coverpoint r { bins a = {1.0}; } "
     "endgroup", "error: a real_interval that is not positive (19.7.1)", 2),
    ("covergroup cg; cp: coverpoint r { bins a[] = {/*@*/[0.0:1.0e9]}; } endgroup",
     "error: unsupported: large coverage bin array", 2),
    ("covergroup cg; cp: coverpoint f { bins a = {/*@*/0.1, 0.5}; } endgroup",
     "warning: a coverage bin value that the coverpoint type does not hold takes no part "
     "(19.5.7)", 0),
    ("covergroup cg; cp: coverpoint r { bins a = {/*@*/4'bx, 0.5}; } endgroup",
     "warning: a coverage bin value that the coverpoint type does not hold takes no part "
     "(19.5.7)", 0),
    ("covergroup cg; cp: coverpoint r { bins a = {/*@*/[4'bx:1.0], 0.5}; } endgroup",
     "warning: only the values of a coverage bin range that the coverpoint type holds take part "
     "(19.5.7)", 0),
    ("covergroup cg; cp: coverpoint k { bins a = {/*@*/[2 +/- 5]}; } endgroup",
     "warning: only the values of a coverage bin range that the coverpoint type holds take part "
     "(19.5.7)", 0),
    ("covergroup cg; cp: coverpoint k { bins a = {1, /*@*/[2 +/- 3'bx]}; } endgroup",
     "warning: only the values of a coverage bin range that the coverpoint type holds take part "
     "(19.5.7)", 0),
    ("covergroup cg; p: coverpoint r { bins a[] = {[0.0:2.0]}; } q: coverpoint k; "
     "x: cross p, q { bins w = x with (/*@*/p > 1.0); } endgroup",
     "error: unsupported: a with clause over more than 1048576 values", 2),
    # slang keeps the rules of 19.5 for real points.
    ("covergroup cg; /*@*/cp: coverpoint r; endgroup",
     "error: coverpoints of real expressions must specify at least one explicit bin", 2),
]

ILLEGAL = """module t;
  real r;
  covergroup cg; cp: coverpoint r { bins a = {[0.0:9.0]}; illegal_bins bad = {[2.0+/-0.5]}; }
  endgroup
  cg g = new;
  initial begin r = 1.25; g.sample(); $display("ok"); r = 2.5; g.sample(); $display("no"); end
endmodule
"""


def fixed(exe, work):
    (work / "clause.sv").write_text(CLAUSE)
    for tier in ("vm", "native"):
        got = run(exe, work, f"--tier={tier}", "clause.sv").stdout
        assert got == CLAUSE_OUTPUT, (tier, got)
    for body, message, code in MESSAGES:
        text = "module t;\n  real r; shortreal f; bit [3:0] k;\n  " + body + "\n  cg g = new;\nendmodule\n"
        at = text.index("/*@*/") + 5
        line, column = text.count("\n", 0, at) + 1, at - text.rindex("\n", 0, at)
        (work / "message.sv").write_text(text)
        errors = run(exe, work, "message.sv", code=code).stderr
        assert f"message.sv:{line}:{column}: {message}" in errors, (body, errors)
    (work / "illegal.sv").write_text(ILLEGAL)
    for tier in ("vm", "native"):
        got = run(exe, work, f"--tier={tier}", "illegal.sv", code=2)
        assert got.stdout == "ok\n" and "illegal coverage bin 'bad' matched" in got.stderr, got


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("kirimasim")
    parser.add_argument("--count", type=int, default=160)
    parser.add_argument("--seed", type=int, default=1)
    options = parser.parse_args()
    exe = str(Path(options.kirimasim).resolve())
    rng = random.Random(options.seed)
    groups = [group(rng, n) for n in range(options.count)]
    with tempfile.TemporaryDirectory(prefix="kirimasim-real-") as root:
        work = Path(root)
        fixed(exe, work)
        for at in range(0, len(groups), 40):
            check(exe, work, groups[at:at + 40], f"d{at}")
    print(f"{len(groups)} covergroups, {len(MESSAGES)} messages")


if __name__ == "__main__":
    main()
