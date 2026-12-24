#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Generate the matrix of concurrent properties on several clocks (IEEE
1800-2023 16.13, 16.16 and F.5.1; P16 M5,
docs/notes/p16-m5-several-clocks-proposal.md) in tests/suite/proc/.

  tools/gen_sva_multiclock_matrix.py           # writes the files
  tools/gen_sva_multiclock_matrix.py --check   # exit 1 if a file differs

Each cell is one property on the clocks c, d and e. The trace is a list of
instants, at each of which one or more of the clocks tick. In the traces named
`apart` one clock ticks at a time. In those named `mixed` several may, and
then c changes in the Active region, e after a #0 and d by a nonblocking
assignment, which is one instant for a property. The data change at the same
time by nonblocking assignments, so that a property which read the new values
would differ from one which reads the Preponed samples (16.5.1).

What the property gives comes from tools/sva_oracle.py, which rewrites the
program to one without clocks (F.5.1) and evaluates it at every instant. An
attempt begins at each tick of the leading clock, c (16.16.1). The counters of
the cells go to tests/cli/sva_multiclock_counts.json.
"""
import argparse
import json
import random
import sys
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import sva_oracle  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "tests/suite/proc"
COUNTS = ROOT / "tests/cli/sva_multiclock_counts.json"
PREFIX = "sva_multiclock_"
VERSION = 1
INSTANTS = 48
CLOCKS = ["c", "d", "e"]
DATA = ["a", "b", "x", "y"]  # predicates 0 to 3
EXTRA = 4  # the first predicate of a cell's own columns

A, B, X, Y = "(b 0)", "(b 1)", "(b 2)", "(b 3)"


def on(clock, program):
    return f"(clk {clock} {program})"


# Each form: name, SystemVerilog, where @c, @d and @e are the clocks, and the
# program. A sequence as a property is weak in an assertion (16.12.2).
FORMS = [
    # 16.13.1: only ##1 and ##0 join sequences on different clocks.
    ("concat", "@c a ##1 @d b", f"(weak (delay 1 1 {A} {on(1, B)}))"),
    ("fuse", "@c a ##0 @d b", f"(weak (delay 0 0 {A} {on(1, B)}))"),
    ("chain", "@c a ##1 @d b ##1 @e x", f"(weak (delay 1 1 (delay 1 1 {A} {on(1, B)}) {on(2, X)}))"),
    ("back", "@c a ##0 @d b ##1 @c x", f"(weak (delay 1 1 (delay 0 0 {A} {on(1, B)}) {X}))"),
    ("longer", "@c a ##[1:2] b ##1 @d x[*2] ##1 y",
     f"(weak (delay 1 1 (delay 1 2 {A} {B}) {on(1, f'(delay 1 1 (rep 2 2 {X}) {Y})')}))"),
    # The clock does not flow out of the parentheses (16.13.3).
    ("paren", "@c (a ##1 @d b) ##1 x", f"(weak (delay 1 1 (delay 1 1 {A} {on(1, B)}) {X}))"),
    ("goto", "@c a[->2] ##1 @d b[->1]", f"(weak (delay 1 1 (goto 2 2 0) {on(1, '(goto 1 1 1)')}))"),
    ("ncons", "@c a[=1] ##1 @d b", f"(weak (delay 1 1 (ncons 1 1 0) {on(1, B)}))"),
    ("first", "@c first_match(a ##[1:2] b) ##1 @d x",
     f"(weak (delay 1 1 (first (delay 1 2 {A} {B})) {on(1, X)}))"),
    ("and_first", "@c (a and (b ##1 x)) ##1 @d y",
     f"(weak (delay 1 1 (and {A} (delay 1 1 {B} {X})) {on(1, Y)}))"),
    ("intersect", "@c ((a ##[1:2] b) intersect (x ##[1:2] y)) ##1 @d a",
     f"(weak (delay 1 1 (isect (delay 1 2 {A} {B}) (delay 1 2 {X} {Y})) {on(1, A)}))"),
    ("within", "@c a ##1 @d (b within (x ##2 y))",
     f"(weak (delay 1 1 {A} {on(1, f'(within {B} (delay 2 2 {X} {Y}))')}))"),
    ("throughout", "@c a ##1 @d (b throughout (x ##[1:2] y))",
     f"(weak (delay 1 1 {A} {on(1, f'(thru 1 (delay 1 2 {X} {Y}))')}))"),
    ("leading_delay", "@c ##1 a ##0 @d b",
     f"(weak (delay 0 0 (delay 1 1 (rep 1 1 true) {A}) {on(1, B)}))"),
    ("strong", "@c strong(a ##1 @d b)", f"(strong (delay 1 1 {A} {on(1, B)}))"),
    # 16.13.2 and 16.13.3.
    ("overlap", "@c a |-> @d b", f"(ovl {A} {on(1, f'(weak {B})')})"),
    ("overlap_longer", "@c a ##1 b |-> @d x ##1 y",
     f"(ovl (delay 1 1 {A} {B}) {on(1, f'(weak (delay 1 1 {X} {Y}))')})"),
    ("nonoverlap", "@c a |=> @d b", f"(novl {A} {on(1, f'(weak {B})')})"),
    ("nonoverlap_twice", "@c a |=> @d b |=> @e x",
     f"(novl {A} {on(1, f'(novl {B} (clk 2 (weak {X})))')})"),
    ("flow", "@c a ##1 @d b |-> x", f"(ovl (delay 1 1 {A} {on(1, B)}) {on(1, f'(weak {X})')})"),
    ("flow_next", "@c a ##1 @d b |=> x ##1 y",
     f"(novl (delay 1 1 {A} {on(1, B)}) {on(1, f'(weak (delay 1 1 {X} {Y}))')})"),
    ("flow_paren", "@c (a ##1 @d b) |=> x", f"(novl (delay 1 1 {A} {on(1, B)}) (weak {X}))"),
    ("flow_followed", "@c a ##0 @d b #=# x",
     f"(nfol (delay 0 0 {A} {on(1, B)}) {on(1, f'(weak {X})')})"),
    ("followed", "@c a #-# @d b", f"(fol {A} {on(1, f'(weak {B})')})"),
    ("nonoverlap_followed", "@c a #=# @d b", f"(nfol {A} {on(1, f'(weak {B})')})"),
    ("not", "@c not (a ##1 @d b)", f"(not (weak (delay 1 1 {A} {on(1, B)})))"),
    ("and", "@c a |=> (@d b) and (@e x)",
     f"(novl {A} (pand {on(1, f'(weak {B})')} {on(2, f'(weak {X})')}))"),
    # One operand on the clock around the clocking event, the other on its own.
    ("and_outer", "@c a |=> @d (x and (@c y ##1 b))",
     f"(novl {A} {on(1, f'(pand (weak {X}) (clk 0 (weak (delay 1 1 {Y} {B}))))')})"),
    ("or_outer", "@c a |=> @d ((@c y) or (x ##1 b))",
     f"(novl {A} {on(1, f'(por (clk 0 (weak {Y})) (weak (delay 1 1 {X} {B})))')})"),
    ("or", "@c (a ##1 @d b) or (x ##1 y)",
     f"(por (weak (delay 1 1 {A} {on(1, B)})) (weak (delay 1 1 {X} {Y})))"),
    ("or_clocks", "@c a |=> (@d b) or (@e x ##1 y)",
     f"(novl {A} (por {on(1, f'(weak {B})')} {on(2, f'(weak (delay 1 1 {X} {Y}))')}))"),
    ("implies", "@c (a |=> @d b) implies (x |-> @e y)",
     f"(implies (novl {A} {on(1, f'(weak {B})')}) (ovl {X} {on(2, f'(weak {Y})')}))"),
    ("iff", "@c (a |=> @d b) iff (x ##1 y)",
     f"(iff (novl {A} {on(1, f'(weak {B})')}) (weak (delay 1 1 {X} {Y})))"),
    ("if", "@c if (a) @d b", f"(if 0 {on(1, f'(weak {B})')})"),
    ("if_else", "@c if (a) @d b else @e x", f"(ifelse 0 {on(1, f'(weak {B})')} {on(2, f'(weak {X})')})"),
    # The condition is on another clock than the assertion: q begins where the
    # condition is read (16.13.2).
    ("if_else_later", "@c a |=> @d if (b) (@e x) else (@c y)",
     f"(novl {A} {on(1, f'(ifelse 1 (clk 2 (weak {X})) (clk 0 (weak {Y})))')})"),
    ("nexttime", "@c nexttime @d b", f"(next 1 {on(1, f'(weak {B})')})"),
    ("s_nexttime", "@c a |=> @d s_nexttime [2] (@c b)",
     f"(novl {A} {on(1, f'(snext 2 (clk 0 (weak {B})))')})"),
    ("nexttime_zero", "@c a |=> @d nexttime [0] (@e b)",
     f"(novl {A} {on(1, f'(next 0 (clk 2 (weak {B})))')})"),
    ("always", "@c always (a |-> @d (b || x))", f"(always 0 $ (ovl {A} {on(1, '(weak (b 4))')}))"),
    ("always_range", "@c always [1:2] (@d (b || x))", f"(always 1 2 {on(1, '(weak (b 4))')})"),
    ("s_always", "@c s_always [0:2] (@d (b || x))", f"(salways 0 2 {on(1, '(weak (b 4))')})"),
    ("eventually", "@c eventually [0:1] (@d b)", f"(event 0 1 {on(1, f'(weak {B})')})"),
    ("s_eventually", "@c s_eventually (@d b ##1 x)",
     f"(sevent 0 $ {on(1, f'(weak (delay 1 1 {B} {X}))')})"),
    ("until", "@c (a |=> @d b) until (x ##1 y)",
     f"(until (novl {A} {on(1, f'(weak {B})')}) (weak (delay 1 1 {X} {Y})))"),
    ("until_clock", "@c (a || y) until (@d b)", f"(until (weak (b 5)) {on(1, f'(weak {B})')})"),
    ("s_until", "@c (@d (b || x)) s_until (@e a)",
     f"(suntil {on(1, '(weak (b 4))')} {on(2, f'(weak {A})')})"),
    ("until_with", "@c (@d (b || x)) until_with (a ##1 y)",
     f"(untilw {on(1, '(weak (b 4))')} (weak (delay 1 1 {A} {Y})))"),
    ("accept_on", "@c sync_accept_on (x) (a |=> @d b ##1 y)",
     f"(accept 2 (novl {A} {on(1, f'(weak (delay 1 1 {B} {Y}))')}))"),
    ("reject_on", "@c a |=> @d sync_reject_on (x) (b ##2 (@e y))",
     f"(novl {A} {on(1, f'(reject 2 (weak (delay 1 1 (delay 1 1 {B} true) (clk 2 {Y}))))')})"),
    # The leading clock is not the outermost one (16.16.1).
    ("override", "@e @c a ##1 @d b", f"(weak (delay 1 1 {A} {on(1, B)}))"),
    ("leading_inner", "@e (@c a |=> b) and (@c x |=> @d y)",
     f"(pand (novl {A} (weak {B})) (novl {X} {on(1, f'(weak {Y})')}))"),
]
FORMS = [(name, sv.replace("(b ##2 (@e y))", "(b ##1 1 ##1 @e y)"), program)
         for name, sv, program in FORMS]
# The columns 4 and 5 that some of them read.
EITHER = [lambda run: [r[1] or r[2] for r in run.rows], lambda run: [r[0] or r[3] for r in run.rows]]

# The same through named sequences and properties: the clock flows in, and does
# not flow out (16.13.3).
NAMED = [
    ("named_clocked", "@c a |=> sd", ["sequence sd; @d b ##1 x; endsequence"],
     f"(novl {A} {on(1, f'(weak (delay 1 1 {B} {X}))')})"),
    ("named_no_flow_out", "@c a ##1 sd ##1 y", ["sequence sd; @d b ##1 x; endsequence"],
     f"(weak (delay 1 1 (delay 1 1 {A} {on(1, f'(delay 1 1 {B} {X})')}) {Y}))"),
    ("named_flow_in", "@c a ##1 @d s ##1 y", ["sequence s; b ##1 x; endsequence"],
     f"(weak (delay 1 1 {A} {on(1, f'(delay 1 1 (delay 1 1 {B} {X}) {Y})')}))"),
    ("named_no_flow_implication", "@c m |=> x", ["sequence m; a ##1 @d b; endsequence"],
     f"(novl (delay 1 1 {A} {on(1, B)}) (weak {X}))"),
    # No clock around it: the leading clock is that of the sequence.
    ("named_alone", "sc |=> pd", ["sequence sc; @c a ##1 b; endsequence",
                                  "property pd; @d x; endproperty"],
     f"(novl (delay 1 1 {A} {B}) {on(1, f'(weak {X})')})"),
    ("named_arguments", "p(posedge c, posedge d, b ##1 x)",
     ["property p(event k, event j, sequence s); @(k) a |=> @(j) s; endproperty"],
     f"(novl {A} {on(1, f'(weak (delay 1 1 {B} {X}))')})"),
    ("named_property", "q", ["property q; @c a |-> r1; endproperty",
                             "property r1; b |=> @d x; endproperty"],
     f"(ovl {A} (novl {B} {on(1, f'(weak {X})')}))"),
]

# What gives the clock d of `a ##1 @d b |=> @c x` its form: the declarations
# and the clocking event. They all tick where d has its positive edge.
CLOCK_FORMS = {
    "negedge": ("@(negedge dn)", ["wire dn = !d;"]),
    "change": ("@(dt)", ["bit dt;", "always @(posedge d) dt = !dt;"]),
    "terms": ("@(posedge d1 or posedge d2)",
              ["bit sel;", "wire d1 = d && sel, d2 = d && !sel;", "always @(negedge d) sel = !sel;"]),
    "iff": ("@(posedge any iff gate)", []),
    "event": ("@(ev)", ["event ev;", "always @(posedge d) -> ev;"]),
    "block": ("@(cb)", ["clocking cb @(posedge d); input b; endclocking"]),
    "global": ("@($global_clock)", ["global clocking @(posedge d); endclocking"]),
}

# Sequence methods: the property, its declarations, its program and its
# columns, each a detector's sequence and whether it is `matched` on a clock.
AB = f"(delay 1 1 {A} {B})"
METHODS = [
    ("matched", "@d sc.matched ##1 x", ["sequence sc; @c a ##1 b; endsequence"],
     f"(weak (delay 1 1 {on(1, '(b 4)')} {on(1, X)}))", 1, [(AB, 1)]),
    ("matched_implication", "@d x |-> sc.matched", ["sequence sc; @c a ##1 b; endsequence"],
     f"(clk 1 (ovl {X} (weak (b 4))))", 1, [(AB, 1)]),
    ("matched_later", "@c x |=> @d sc.matched ##0 y", ["sequence sc; @c a ##1 b; endsequence"],
     f"(novl {X} {on(1, f'(weak (delay 0 0 (b 4) {Y}))')})", 0, [(AB, 1)]),
    ("matched_two", "@e sc.matched && !sd.matched |-> x",
     ["sequence sc; @c a ##1 b; endsequence", "sequence sd; @d a ##1 b; endsequence"],
     f"(clk 2 (ovl (b 6) (weak {X})))", 2, [(AB, 2), (f"(clk 1 {AB})", 2)]),
    ("matched_multiclocked", "@e m.matched ##1 x", ["sequence m; @c a ##1 @d b; endsequence"],
     f"(clk 2 (weak (delay 1 1 (b 4) {X})))", 2, [(f"(delay 1 1 {A} {on(1, B)})", 2)]),
    ("matched_same_clock", "@c a ##1 @c sc.matched ##1 @d x",
     ["sequence sc; @c a ##1 b; endsequence"],
     f"(weak (delay 1 1 (delay 1 1 {A} (b 4)) {on(1, X)}))", 0, [(AB, 0)]),
    ("triggered_multiclocked", "@d m.triggered |-> x", ["sequence m; @c a ##1 @d b; endsequence"],
     f"(clk 1 (ovl (b 4) (weak {X})))", 1, [(f"(delay 1 1 {A} {on(1, B)})", None)]),
    ("triggered_later", "@c x |=> @d m.triggered", ["sequence m; @c a ##1 @d b; endsequence"],
     f"(novl {X} {on(1, '(weak (b 4))')})", 0, [(f"(delay 1 1 {A} {on(1, B)})", None)]),
]


class Run:
    """A trace: the clocks that tick at each instant, the sampled data, a
    number and whether the attempts are disabled."""

    def __init__(self, name, mixed, disable):
        rng = random.Random(zlib.crc32(name.encode()))
        self.ticks, self.rows, self.numbers = [], [], []
        for _ in range(INSTANTS):
            if mixed:
                now = {k for k in range(3) if rng.random() < 0.55} or {rng.randrange(3)}
            else:
                now = {rng.choice([0, 0, 1, 1, 2])}
            self.ticks.append(now)
            self.rows.append([rng.random() < 0.6 for _ in DATA])
            self.numbers.append(rng.randrange(4))
        self.disable = [False] * INSTANTS
        if disable:
            for t in rng.sample(range(4, INSTANTS - 2), 4):
                self.disable[t] = True

    def at_ticks(self, clock, column):
        """A value that only the ticks of a clock see and move on."""
        out, seen = [], []
        for t, now in enumerate(self.ticks):
            out.append(column(seen, t) if clock in now else False)
            if clock in now:
                seen.append(t)
        return out


def end_points(run, program):
    """The instants at which a sequence has a match that began anywhere."""
    text, columns = sva_oracle.rewrite_clocks(program, EXTRA)
    rows = sva_oracle.clocked_trace(run.rows, run.ticks, columns)
    ends = {r["tick"] for r in sva_oracle.evaluate(text, rows)}
    return [t in ends for t in range(INSTANTS)]


def method(program, reader):
    """`triggered` of a sequence, or `matched` read on a clock: a match at or
    after its last tick and before this one (16.13.5)."""
    def column(run):
        ends = end_points(run, program)
        if reader is None:
            return ends
        return run.at_ticks(reader, lambda seen, t: any(ends[seen[-1] if seen else 0:t]))
    return column


def past(col, clock, n=1):
    return lambda run: run.at_ticks(
        clock, lambda seen, t: len(seen) >= n and run.rows[seen[-n]][col])


def edge(col, clock, rise):
    return lambda run: run.at_ticks(
        clock, lambda seen, t: run.rows[t][col] == rise
        and (run.rows[seen[-1]][col] if seen else False) != rise)


# Sampled value functions take the clock that flows to them (16.9.3).
SAMPLED = [
    ("past", "@c a |-> $past(b) ##1 @d $past(x)", f"(ovl {A} (weak (delay 1 1 (b 4) {on(1, '(b 5)')})))",
     [past(1, 0), past(2, 1)]),
    ("rose_fell", "@c $rose(a) |=> @d $fell(b)", f"(novl (b 4) {on(1, '(weak (b 5))')})",
     [edge(0, 0, True), edge(1, 1, False)]),
    ("past_two", "@c a |=> @d $past(b, 2) ##1 @c $past(b, 2)",
     f"(novl {A} {on(1, '(weak (delay 1 1 (b 4) (clk 0 (b 5))))')})", [past(1, 1, 2), past(1, 0, 2)]),
    ("past_flow", "@c a ##1 @d b |=> $past(x)", f"(novl (delay 1 1 {A} {on(1, B)}) {on(1, '(weak (b 4))')})",
     [past(2, 1)]),
]

# Local variables (16.10): the property, its declarations, its program, its
# items and the predicates over the variables. n is the number of the trace.
LOCALS = [
    ("local_flow", "p", ["property p; int v; @c (a, v = n) ##1 @d b |=> @e (n >= v); endproperty"],
     f"(novl (delay 1 1 (delay 0 0 {A} (assign 0)) {on(1, B)}) {on(2, '(weak (b 5))')})",
     [lambda n, v: n >= v]),
    ("local_declared", "@c a |=> q", ["property q; int v = n; @d b |=> @c (n != v); endproperty"],
     f"(novl {A} {on(1, f'(novl (delay 0 0 (assign 0) {B}) (clk 0 (weak (b 5))))')})",
     [lambda n, v: n != v]),
    # Each leading clock has its own copy of the variable (16.10).
    ("local_declared_two", "@c a |=> q",
     ["property q; int v = n; (@d b ##1 n != v) and (@e x ##1 n >= v); endproperty"],
     f"(novl {A} (pand {on(1, f'(weak (delay 1 1 (delay 0 0 (assign 0) {B}) (b 5)))')}"
     f" {on(2, f'(weak (delay 1 1 (delay 0 0 (assign 0) {X}) (b 6)))')}))",
     [lambda n, v: n != v, lambda n, v: n >= v]),
    # An item runs where its sequence ends, on whatever clock.
    ("local_end", "p", ["property p; int v; @c ((a ##1 @d b), v = n) |=> (n >= v); endproperty"],
     f"(novl (delay 0 0 (delay 1 1 {A} {on(1, B)}) {on(1, '(assign 0)')}) (weak (b 5)))",
     [lambda n, v: n >= v]),
    ("local_argument", "@c a |=> s(n)",
     ["sequence s(local input int v); @d b ##1 (n >= v); endsequence"],
     f"(novl {A} {on(1, f'(weak (scope 0 0 (delay 1 1 (delay 0 0 (assign 0) {B}) (b 5))))')})",
     [lambda n, v: n >= v]),
]


def written(text):
    """The clocks @c, @d and @e of a cell in full."""
    for clock in CLOCKS:
        text = text.replace(f"@{clock} ", f"@(posedge {clock}) ")
    return text


def evaluate(program, run, leading, columns, items=None, over=()):
    """The oracle's results for the attempts that begin at the leading clock."""
    rows = [list(row) for row in run.rows]
    for column in columns:
        for row, value in zip(rows, column(run)):
            row.append(value)
    if items is None:
        text, made = sva_oracle.rewrite_clocks(program, len(rows[0]))
        trace = sva_oracle.clocked_trace(rows, run.ticks, made)
        results = sva_oracle.evaluate(text, trace, run.disable)
    else:
        for row in rows:
            row += [False] * (5 - len(row) + len(over))
        text, made = sva_oracle.rewrite_clocks(program, len(rows[0]))
        trace = sva_oracle.clocked_trace(rows, run.ticks, made)
        predicates = {}
        for k, (kind, clock, *which) in enumerate(made, len(rows[0])):
            if which and which[0] >= 5:
                predicates[k] = (lambda t, L, det, c=clock, f=over[which[0] - 5], want=kind == "on":
                                 c in run.ticks[t] and f(run.numbers[t], L[0]) == want)
        results = sva_oracle.evaluate(text, trace, run.disable, predicates=predicates,
                                      items={0: lambda t, L, det: {0: run.numbers[t]}},
                                      assigns={0: 0})
        results = [r for r in results if r["outcome"] != "calls"]
    return text, trace, [r for r in results if leading in run.ticks[r["start"]]]


def design(name, about, checks, run):
    rows = []
    for now, row, number, off in zip(run.ticks, run.rows, run.numbers, run.disable):
        bits = [off, *(k in now for k in range(3)), *row]
        rows.append("10'b" + "".join("1" if v else "0" for v in bits) + f"{number:02b}")
    lines = [", ".join(rows[i:i + 6]) for i in range(0, len(rows), 6)]
    return "\n".join([
        "/*", f":name: {name}", f":description: {about}, against the Annex F oracle",
        ":tags: proc assert", ":type: simulation",
        ":lrm: 1800-2023 16.10 16.13 16.16.1 F.5.1", ":oracle: spec", ":spec_check: ai",
        ":fourstate: no", ":nondeterministic: no",
        f":generator: gen_sva_multiclock_matrix.py@{VERSION}", ":top_module: top",
        f":expected_stdout: @{name}.expected", "*/",
        "module top;", "  bit c, d, e, a, b, x, y, r, any, gate;", "  bit [1:0] n;", "  int t;",
        *("  " + line for line in checks),
        "  initial begin",
        f"    automatic bit [9:0] trace [{len(rows)}] = '{{",
        *("      " + line + "," for line in lines[:-1]), "      " + lines[-1] + "};",
        "    {a, b, x, y, n} = trace[0][5:0];",
        "    foreach (trace[i]) begin",
        "      #5 t = i; r = trace[i][9]; gate = trace[i][7];",
        "      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];",
        "      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];",
        "      #5 {c, d, e, any} = 0;", "    end", "  end", "endmodule"]) + "\n"


def cell(form, about, text, declared, program, *, leading=0, columns=(), over=None,
         directive="assert property", disable=False, exact=True):
    out, counts = {}, {}
    for relation in ("apart", "mixed"):
        name = PREFIX + form + "_" + relation
        run = Run(name, relation == "mixed", disable)
        ran, trace, results = evaluate(program, run, leading, columns, over and [0], over or ())
        attempts = sum(leading in now for now in run.ticks)
        if directive == "cover sequence":
            many = sva_oracle.match_counts(ran, trace)
            lines = [(r["tick"], r["start"], "match") for r in results
                     for _ in range(many[(r["start"], r["tick"])])]
            count = {"attempts": attempts, "successes": len(lines)}
        else:
            lines = [(r["tick"], r["start"], "fail" if r["outcome"] == "fail" else "pass")
                     for r in results if r["outcome"] in ("pass", "vacuous", "fail")]
            if directive == "cover property":
                lines = [line for line in lines if line[2] == "pass"]
            count = {"attempts": attempts} | {
                key: sum(r["outcome"] == word for r in results)
                for key, word in (("successes", "pass"), ("vacuous", "vacuous"),
                                  ("failures", "fail"), ("disabled", "disabled"),
                                  ("pending", "pending"))}
        checks = [written(line) for line in declared]
        action = f'{directive} ({written(text)}) $display("%0d {{}}", t);'
        if directive == "cover sequence":
            checks.append(action.format("match"))
        else:
            checks.append(action.format("pass"))
        if directive == "assert property":
            checks.append('  else $display("%0d fail", t);')
        out[name + ".sv"] = design(name, about, checks, run)
        out[name + ".expected"] = "".join(f"{t} {word}\n" for t, _, word in sorted(lines))
        if exact:
            counts[name] = {"program": program, **count}
    return out, counts


def cells():
    # The vacuity of a range of ticks and of until_with is not that of the
    # program they are rewritten to.
    ranges = {"always_range", "s_always", "eventually", "until_with"}
    for form, text, program in FORMS:
        yield cell(form, "a property on several clocks", text, [], program, columns=EITHER,
                   exact=form not in ranges)
    for form, text, declared, program in NAMED:
        yield cell(form, "clocks through named sequences and properties", text, declared, program)
    program = f"(novl (delay 1 1 {A} {on(1, B)}) (clk 0 (weak {X})))"
    for form, (clock, declared) in CLOCK_FORMS.items():
        yield cell("clock_" + form, "one form of the second clock",
                   f"@c a ##1 {clock} b |=> @c x", declared, program)
        yield cell("clock_" + form + "_leading", "one form of the leading clock",
                   f"{clock} a ##1 @c b |=> @d x", declared,
                   f"(clk 1 (novl (delay 1 1 {A} (clk 0 {B})) (weak {X})))", leading=1)
    # An operand that a block samples is the sample of the block's event, and
    # the block gives it in the Observed region (14.13, 16.18).
    blocks = ["clocking cb @(posedge d); input b; endclocking",
              "clocking cc @(posedge c); input a, x; endclocking"]
    yield cell("clockvar", "operands that clocking blocks sample",
               "@(posedge c) cc.a ##1 @(posedge d) cb.b |=> @(cc) cc.x", blocks, program)
    yield cell("clock_default", "a leading clock from the default clocking",
               "a ##1 @d b |=> @c x", ["default clocking cc @(posedge c); endclocking"], program)
    for form, text, declared, program, leading, columns in METHODS:
        made = [method(sequence, reader) for sequence, reader in columns]
        if form == "matched_two":
            first, second = made
            made.append(lambda run, p=first, q=second:
                        [m and not o for m, o in zip(p(run), q(run))])
        yield cell(form, "a sequence method between clocks", text, declared, program,
                   leading=leading, columns=made)
    for form, text, program, columns in SAMPLED:
        yield cell("sampled_" + form, "sampled value functions on the clocks that flow to them",
                   text, [], program, columns=columns)
    for form, text, declared, program, over in LOCALS:
        yield cell(form, "local variables on several clocks", text, declared, program, over=over)
    forms = {form: (text, program) for form, text, program in FORMS}
    for form in ("concat", "chain", "paren", "goto", "longer"):
        text, program = forms[form]
        yield cell("cover_sequence_" + form, "the matches of a sequence on several clocks", text,
                   [], program[len("(weak "):-1], directive="cover sequence")
    for form in ("nonoverlap", "or", "until"):
        text, program = forms[form]
        yield cell("cover_property_" + form, "the successes of a property on several clocks", text,
                   [], program.replace("(weak", "(strong"), columns=EITHER,
                   directive="cover property")
    for form in ("concat", "nonoverlap", "and", "until", "flow_next"):
        text, program = forms[form]
        clock, rest = text.split(" ", 1)
        yield cell("disable_" + form, "a disable condition of a property on several clocks",
                   f"{clock} disable iff (r) {rest}", [], program, columns=EITHER, disable=True)


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    files, counts = {}, {}
    for out, count in cells():
        files |= {OUT / name: text for name, text in out.items()}
        counts |= count
    files[COUNTS] = json.dumps(counts, indent=1, sort_keys=True) + "\n"
    stale = set(OUT.glob(PREFIX + "*")) - files.keys()
    for path, text in files.items():
        if not path.exists() or path.read_text(encoding="utf-8") != text:
            stale.add(path)
            if not args.check:
                path.write_text(text, encoding="utf-8")
    if args.check:
        for path in sorted(stale):
            print("out of date; run tools/gen_sva_multiclock_matrix.py:", path.name, file=sys.stderr)
        return 1 if stale else 0
    for path in stale - files.keys():
        path.unlink()
    return 0


if __name__ == "__main__":
    sys.exit(main())
