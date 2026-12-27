#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Generate the matrix of local variables, match item calls and sequence
methods of concurrent assertions (IEEE 1800-2023 16.10, 16.11, 16.13.6,
F.4.3, F.5.4 to F.5.6; P5.4 slice 2, docs/notes/p5-sva-proposal.md).

Each cell is one mechanism: where a local is assigned (an antecedent, a
repetition, a branch of or, an operand of intersect, and, within or
throughout, first_match, a named sequence or property), how it is written
(an item v = e, an operator assignment, an increment or decrement, a
declaration assignment, a local formal argument), how it is read (by a
Boolean, by another item, by a call), and what holds it (the clock and
disable in the directive or in the declaration). Each cell runs under its
directives on one trace of clock events, with and without `disable iff`.
The expected pass, fail, match and call lines come from tools/sva_oracle.py,
a reference evaluator written from Annex F independently of the engine; the
cells go to tests/suite/proc.

Within one clock event the calls come before the action blocks; the calls
of the attempts in the order the attempts began, and of one attempt in the
order of their items and then of their values (UNSPECIFIED.md L9).
"""
import argparse
import random
import sys
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import sva_oracle  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "tests/suite/proc"
PREFIX = "sva_local_"
TICKS = 32

# Predicates the cells share: K -> the value at tick t of the trace.
A, B, C, D = 0, 3, 5, 6


def col(name):
    return lambda tr: (lambda t, L, det: tr[t][name])


def pred(f):
    """A predicate over the trace and the locals."""
    return lambda tr: (lambda t, L, det: bool(f(tr[t], L, det, t)))


def item(f):
    return lambda tr: (lambda t, L, det: f(tr[t], L))


BASE = {A: col("a"), B: col("b"), C: col("c"), D: col("d")}

# A cell: name, kind ("property" or "sequence"), the local declarations or the
# formal list, the body, the program for the oracle, its predicates and items
# (K -> a function of the trace giving the callable), the locals each assign
# item writes, other declarations, and which containers it runs in.
CELLS = []


def cell(name, kind, locals_, body, program, preds=None, items=None, assigns=None,
         decls="", formal="", actual="", containers=("outer", "inner"), directives=None):
    CELLS.append({
        "name": name, "kind": kind, "locals": locals_, "body": body, "program": program,
        "preds": {**BASE, **(preds or {})}, "items": items or {}, "assigns": assigns or {},
        "decls": decls, "formal": formal, "actual": actual, "containers": containers,
        "directives": directives or (("assert property", "cover property") if kind == "property"
                                     else ("cover sequence", "assert property")),
    })


V = lambda r, L: {0: r["v"]}  # noqa: E731
X0 = "bit [1:0] x;"

# 16.10: an item in the antecedent, read in the consequent.
cell("capture_ovl", "property", X0, "(a, x = v) |-> ##1 (v == x)",
     "(ovl (delay 0 0 (b 0) (assign 1)) (weak (delay 1 1 true (b 2))))",
     {2: pred(lambda r, L, d, t: r["v"] == L[0])}, {1: item(V)}, {1: 0})
cell("capture_novl", "property", X0, "(a, x = v) |=> (v != x)",
     "(novl (delay 0 0 (b 0) (assign 1)) (weak (b 2)))",
     {2: pred(lambda r, L, d, t: r["v"] != L[0])}, {1: item(V)}, {1: 0})
cell("capture_goto", "property", X0, "(a, x = v) ##1 b[->1] |-> (v == x)",
     "(ovl (delay 1 1 (delay 0 0 (b 0) (assign 1)) (goto 1 1 3)) (weak (b 2)))",
     {2: pred(lambda r, L, d, t: r["v"] == L[0])}, {1: item(V)}, {1: 0})

# Each way of writing a local, accumulated over a repetition.
SPELLINGS = [
    ("plus", "n += v", lambda n, v: n + v),
    ("sum", "n = n + v", lambda n, v: n + v),
    ("minus", "n -= v", lambda n, v: n - v),
    ("xor", "n ^= v", lambda n, v: n ^ v),
    ("postinc", "n++", lambda n, v: n + 1),
    ("preinc", "++n", lambda n, v: n + 1),
    ("postdec", "n--", lambda n, v: n - 1),
    ("predec", "--n", lambda n, v: n - 1),
]
for spelling, sv, f in SPELLINGS:
    cell(f"accumulate_{spelling}", "property", "bit [1:0] n;",
         f"(a, n = v) ##1 (b, {sv})[*2] |-> ##1 (v == n)",
         "(ovl (delay 1 1 (delay 0 0 (b 0) (assign 1)) (rep 2 2 (delay 0 0 (b 3) (assign 4))))"
         " (weak (delay 1 1 true (b 2))))",
         {2: pred(lambda r, L, d, t: r["v"] == L[0])},
         {1: item(V), 4: item(lambda r, L, f=f: {0: f(L[0], r["v"]) & 3})}, {1: 0, 4: 0},
         containers=("outer",), directives=("assert property",))

# A part of a local as the target, which leaves its other bits (16.10; A.8.4
# asks for constant selects).
PARTS = [
    ("bit", "bit [1:0] n;", "n[0] = v[1]", lambda n, v: (n & 2) | (v >> 1)),
    ("bit_ascending", "bit [0:1] n;", "n[0] = v[0]", lambda n, v: (n & 1) | (v & 1) << 1),
    ("range", "bit [2:0] n;", "n[2:1] = v", lambda n, v: (n & 1) | v << 1),
    ("up", "bit [2:0] n;", "n[1 +: 2] = v", lambda n, v: (n & 1) | v << 1),
    ("down", "bit [2:0] n;", "n[1 -: 2] = v", lambda n, v: (n & 4) | v),
    # 11.5.1: a bit outside the variable goes nowhere.
    ("above", "bit [1:0] n;", "n[2:1] = v", lambda n, v: (n & 1) | (v & 1) << 1),
    ("below", "bit [1:0] n;", "n[0 -: 2] = v", lambda n, v: (n & 2) | (v >> 1)),
    ("outside", "bit [1:0] n;", "n[5] = v[0]", lambda n, v: n),
    ("element", "bit [1:0][0:0] n;", "n[1] = v[0]", lambda n, v: (n & 1) | (v & 1) << 1),
    ("operator", "bit [2:0] n;", "n[2:1] += v", lambda n, v: (n & 1) | ((n >> 1) + v & 3) << 1),
    ("postinc", "bit [2:0] n;", "n[1:0]++", lambda n, v: (n & 4) | (n + 1 & 3)),
    ("predec", "bit [2:0] n;", "--n[2:1]", lambda n, v: (n & 1) | ((n >> 1) - 1 & 3) << 1),
    # A member of a packed structure (A.8.5).
    ("member", "struct packed {bit hi, lo;} n;", "n.lo = v[1]", lambda n, v: (n & 2) | (v >> 1)),
    ("bit_of_member", "struct packed {bit [1:0] m; bit lo;} n;", "n.m[1] = v[0]",
     lambda n, v: (n & 3) | (v & 1) << 2),
    ("member_operator", "struct packed {bit hi, lo;} n;", "n.hi ^= v[0]",
     lambda n, v: n ^ (v & 1) << 1),
]
for part, decl, sv, f in PARTS:
    mask = 7 if "[2:0]" in decl or "[1:0] m;" in decl else 3
    cell(f"part_{part}", "property", decl, f"(a, n = v) ##1 (b, {sv})[*2] |-> ##1 (v == 2'(n))",
         "(ovl (delay 1 1 (delay 0 0 (b 0) (assign 1)) (rep 2 2 (delay 0 0 (b 3) (assign 4))))"
         " (weak (delay 1 1 true (b 2))))",
         {2: pred(lambda r, L, d, t: r["v"] == L[0] & 3)},
         {1: item(V), 4: item(lambda r, L, f=f, m=mask: {0: f(L[0], r["v"]) & m})}, {1: 0, 4: 0},
         containers=("outer",), directives=("assert property",))

# One context per number of iterations.
cell("count_range", "property", "bit [1:0] n;", "(a, n = 0) ##1 (b, n++)[*1:3] ##1 c |-> (v == n)",
     "(ovl (delay 1 1 (delay 1 1 (delay 0 0 (b 0) (assign 1)) (rep 1 3 (delay 0 0 (b 3) (assign 4))))"
     " (b 5)) (weak (b 2)))",
     {2: pred(lambda r, L, d, t: r["v"] == L[0])},
     {1: item(lambda r, L: {0: 0}), 4: item(lambda r, L: {0: (L[0] + 1) & 3})}, {1: 0, 4: 0})

# Flow through or (F.5.4): assigned in both branches, or only read inside one.
cell("or_both", "property", X0, "((a, x = v) or (b, x = 3)) ##1 c |-> (v == x)",
     "(ovl (delay 1 1 (or (delay 0 0 (b 0) (assign 1)) (delay 0 0 (b 3) (assign 4))) (b 5))"
     " (weak (b 2)))",
     {2: pred(lambda r, L, d, t: r["v"] == L[0])},
     {1: item(V), 4: item(lambda r, L: {0: 3})}, {1: 0, 4: 0})
cell("or_inner", "property", X0, "((a, x = v) ##1 (v != x)) or (b ##1 c) |-> d",
     "(ovl (or (delay 1 1 (delay 0 0 (b 0) (assign 1)) (b 2)) (delay 1 1 (b 3) (b 5))) (weak (b 6)))",
     {2: pred(lambda r, L, d, t: r["v"] != L[0])}, {1: item(V)}, {1: 0})

# Flow through the operators that join two threads (F.5.4).
XY = "bit [1:0] x, y;"
cell("intersect", "property", XY,
     "((a, x = v) ##[1:2] b) intersect (c ##1 (1, y = v) ##[0:1] 1) |-> (x == y)",
     "(ovl (isect (delay 1 2 (delay 0 0 (b 0) (assign 1)) (b 3))"
     " (delay 0 1 (delay 1 1 (b 5) (delay 0 0 true (assign 4))) true)) (weak (b 2)))",
     {2: pred(lambda r, L, d, t: L[0] == L[1])},
     {1: item(V), 4: item(lambda r, L: {1: r["v"]})}, {1: 0, 4: 1})
cell("and", "property", XY, "((a, x = v) ##1 b) and (c ##2 (1, y = v)) |-> ##1 (v == (x ^ y))",
     "(ovl (and (delay 1 1 (delay 0 0 (b 0) (assign 1)) (b 3))"
     " (delay 2 2 (b 5) (delay 0 0 true (assign 4)))) (weak (delay 1 1 true (b 2))))",
     {2: pred(lambda r, L, d, t: r["v"] == L[0] ^ L[1])},
     {1: item(V), 4: item(lambda r, L: {1: r["v"]})}, {1: 0, 4: 1})
cell("within", "property", X0, "((a, x = v) ##1 b) within (c ##[2:3] d) |-> (v == x)",
     "(ovl (within (delay 1 1 (delay 0 0 (b 0) (assign 1)) (b 3)) (delay 2 3 (b 5) (b 6)))"
     " (weak (b 2)))",
     {2: pred(lambda r, L, d, t: r["v"] == L[0])}, {1: item(V)}, {1: 0})
cell("throughout", "property", X0, "c throughout ((a, x = v) ##1 b) |-> ##1 (v == x)",
     "(ovl (thru 5 (delay 1 1 (delay 0 0 (b 0) (assign 1)) (b 3))) (weak (delay 1 1 true (b 2))))",
     {2: pred(lambda r, L, d, t: r["v"] == L[0])}, {1: item(V)}, {1: 0})
cell("first_match", "property", X0, "first_match(a ##[1:3] b, x = v) |-> ##1 (v != x)",
     "(ovl (first (delay 0 0 (delay 1 3 (b 0) (b 3)) (assign 1))) (weak (delay 1 1 true (b 2))))",
     {2: pred(lambda r, L, d, t: r["v"] != L[0])}, {1: item(V)}, {1: 0})

# Named sequences: a local of their own (scoped), and a local formal argument.
cell("sequence_local", "property", "", "a |-> s_y",
     "(ovl (b 0) (weak (scope 0 0 (delay 1 1 (delay 0 0 (b 3) (assign 1)) (b 2)))))",
     {2: pred(lambda r, L, d, t: r["v"] == L[0])}, {1: item(V)}, {1: 0},
     decls="  sequence s_y;\n    bit [1:0] y;\n    (b, y = v) ##1 (v == y);\n  endsequence\n")
cell("sequence_argument", "property", X0, "(a, x = v) |-> s_arg(x)",
     "(ovl (delay 0 0 (b 0) (assign 1)) (weak (scope 1 1 (delay 0 0 (assign 4)"
     " (delay 1 1 (delay 0 0 (b 3) (assign 7)) (b 2))))))",
     {2: pred(lambda r, L, d, t: r["v"] == L[1])},
     {1: item(V), 4: item(lambda r, L: {1: L[0]}),
      7: item(lambda r, L: {1: (L[1] + r["v"]) & 3})}, {1: 0, 4: 1, 7: 1},
     decls="  sequence s_arg(local input bit [1:0] y);\n    (b, y = y + v) ##1 (v == y);\n"
           "  endsequence\n")

# Declaration assignments of a property, pushed down (F.4.3).
XV = "bit [1:0] x = v;"
cell("declared_implication", "property", XV, "a |-> ##1 (v == x)",
     "(ovl (delay 0 0 (assign 1) (b 0)) (weak (delay 1 1 true (b 2))))",
     {2: pred(lambda r, L, d, t: r["v"] == L[0])}, {1: item(V)}, {1: 0})
cell("declared_ifelse", "property", XV, "if (a) ##1 (v == x) else (b |-> ##1 (v != x))",
     "(ovl (assign 1) (ifelse 0 (weak (delay 1 1 true (b 2)))"
     " (ovl (b 3) (weak (delay 1 1 true (b 4))))))",
     {2: pred(lambda r, L, d, t: r["v"] == L[0]), 4: pred(lambda r, L, d, t: r["v"] != L[0])},
     {1: item(V)}, {1: 0})
cell("declared_not", "property", XV, "not (a ##1 (v == x))",
     "(not (weak (delay 0 0 (assign 1) (delay 1 1 (b 0) (b 2)))))",
     {2: pred(lambda r, L, d, t: r["v"] == L[0])}, {1: item(V)}, {1: 0},
     directives=("assert property",))
cell("argument_implication", "property", "", "a |-> ##1 (v == x)",
     "(ovl (delay 0 0 (assign 1) (b 0)) (weak (delay 1 1 true (b 2))))",
     {2: pred(lambda r, L, d, t: r["v"] == L[0])}, {1: item(V)}, {1: 0},
     formal="local input bit [1:0] x", actual="v")

# Calls of match items (16.11): with the values of the locals at the call.
N = lambda k: item(lambda r, L, k=k: (k, L[0], r["v"]))  # noqa: E731
cell("call_items", "property", X0, "(a, x = v, note(0, x, 0)) ##1 (b, note(1, x, v)) |-> c",
     "(ovl (delay 1 1 (delay 0 0 (delay 0 0 (b 0) (assign 1)) (call 8))"
     " (delay 0 0 (b 3) (call 9))) (weak (b 5)))",
     items={1: item(V), 8: item(lambda r, L: (0, L[0], 0)), 9: N(1)}, assigns={1: 0})
cell("call_repetition", "property", "bit [1:0] n;",
     "(a, n = 0) ##1 (b, n++, note(2, n, v))[*1:3] ##1 c |-> d",
     "(ovl (delay 1 1 (delay 1 1 (delay 0 0 (b 0) (assign 1))"
     " (rep 1 3 (delay 0 0 (delay 0 0 (b 3) (assign 4)) (call 8)))) (b 5)) (weak (b 6)))",
     items={1: item(lambda r, L: {0: 0}), 4: item(lambda r, L: {0: (L[0] + 1) & 3}), 8: N(2)},
     assigns={1: 0, 4: 0})
cell("call_contexts", "property", X0, "((a, x = 1) or (b, x = 2)) ##1 (c, note(3, x, v)) |-> d",
     "(ovl (delay 1 1 (or (delay 0 0 (b 0) (assign 1)) (delay 0 0 (b 3) (assign 4)))"
     " (delay 0 0 (b 5) (call 8))) (weak (b 6)))",
     items={1: item(lambda r, L: {0: 1}), 4: item(lambda r, L: {0: 2}), 8: N(3)},
     assigns={1: 0, 4: 0})
cell("call_consequent", "property", "", "a |-> ##1 (b, note(4, 0, v)) ##1 c",
     "(ovl (b 0) (weak (delay 1 1 (delay 1 1 true (delay 0 0 (b 3) (call 8))) (b 5))))",
     items={8: item(lambda r, L: (4, 0, r["v"]))})
# One call for threads whose locals differ only in locals that no longer
# flow: one assigned in one branch of or (F.5.5, or), and the locals of a
# named sequence after it ends (F.5.5, its own scope).
cell("call_or_one_branch", "property", X0, "((a, x = v) or b) ##1 (c, note(6, 0, v)) |-> d",
     "(ovl (delay 1 1 (or (delay 0 0 (b 0) (assign 1)) (b 3)) (delay 0 0 (b 5) (call 8)))"
     " (weak (b 6)))",
     items={1: item(V), 8: item(lambda r, L: (6, 0, r["v"]))}, assigns={1: 0})
cell("call_scope_ends", "property", "", "a ##[1:2] s_w ##1 (b, note(7, 0, v)) |-> c",
     "(ovl (delay 1 1 (delay 1 2 (b 0) (scope 0 0 (delay 0 1 (delay 0 0 true (assign 1)) true)))"
     " (delay 0 0 (b 3) (call 8))) (weak (b 5)))",
     items={1: item(V), 8: item(lambda r, L: (7, 0, r["v"]))}, assigns={1: 0},
     decls="  sequence s_w;\n    bit [1:0] w;\n    (1, w = v) ##[0:1] 1;\n  endsequence\n")

# Named sequences as the directive's sequence.
cell("sequence_capture", "sequence", X0, "(a, x = v) ##1 b[*1:2] ##1 (v == x)",
     "(scope 0 0 (delay 1 1 (delay 1 1 (delay 0 0 (b 0) (assign 1)) (rep 1 2 (b 3))) (b 2)))",
     {2: pred(lambda r, L, d, t: r["v"] == L[0])}, {1: item(V)}, {1: 0})
cell("sequence_call", "sequence", X0, "(a, x = v) ##1 (b, note(5, x, v)) ##1 c",
     "(scope 0 0 (delay 1 1 (delay 1 1 (delay 0 0 (b 0) (assign 1)) (delay 0 0 (b 3) (call 8)))"
     " (b 5)))",
     items={1: item(V), 8: N(5)}, assigns={1: 0})
cell("sequence_count", "sequence", "bit [1:0] n;",
     "(a, n = 0) ##1 (b, n += v)[*1:3] ##1 (c && n == v)",
     "(scope 0 0 (delay 1 1 (delay 1 1 (delay 0 0 (b 0) (assign 1))"
     " (rep 1 3 (delay 0 0 (b 3) (assign 4)))) (b 2)))",
     {2: pred(lambda r, L, d, t: r["c"] and L[0] == r["v"])},
     {1: item(lambda r, L: {0: 0}), 4: item(lambda r, L: {0: (L[0] + r["v"]) & 3})},
     {1: 0, 4: 0})
cell("sequence_declared", "sequence", XV, "a ##1 (v != x)",
     "(scope 0 0 (delay 0 0 (assign 1) (delay 1 1 (b 0) (b 2))))",
     {2: pred(lambda r, L, d, t: r["v"] != L[0])}, {1: item(V)}, {1: 0})
# A declaration assignment of a sequence that admits an empty match (F.4.3).
cell("sequence_declared_empty", "sequence", "", "c ##1 s_e ##1 d",
     "(delay 1 1 (delay 1 1 (b 5) (scope 0 0 (or (delay 0 0 (assign 1)"
     " (rep 0 1 (delay 1 1 (b 0) (b 2)))) (rep 0 0 true)))) (b 6))",
     {2: pred(lambda r, L, d, t: r["v"] == L[0])}, {1: item(V)}, {1: 0},
     decls="  sequence s_e;\n    bit [1:0] x = v;\n    (a ##1 (v == x))[*0:1];\n  endsequence\n")

# Sequence methods (16.13.6): end points kept by a detector of each sequence.
AB = "  sequence e_ab;\n    @(posedge clk) a ##1 b;\n  endsequence\n"
CD = "  sequence e_cd;\n    @(posedge clk) c ##1 d;\n  endsequence\n"
cell("triggered", "property", "", "c |-> e_ab.triggered",
     "(detect (delay 1 1 (b 0) (b 3)) (ovl (b 5) (weak (b 10))))",
     {10: pred(lambda r, L, d, t: d.triggered(0, t))}, decls=AB)
cell("matched", "property", "", "c |-> e_ab.matched",
     "(detect (delay 1 1 (b 0) (b 3)) (ovl (b 5) (weak (b 10))))",
     {10: pred(lambda r, L, d, t: d.matched(0, t))}, decls=AB)
cell("triggered_in_sequence", "property", "", "a ##1 e_cd.triggered ##1 b |-> d",
     "(detect (delay 1 1 (b 5) (b 6)) (ovl (delay 1 1 (delay 1 1 (b 0) (b 10)) (b 3)) (weak (b 6))))",
     {10: pred(lambda r, L, d, t: d.triggered(0, t))}, decls=CD)
cell("triggered_local", "property", "", "b |-> e_y.triggered",
     "(detect (scope 0 0 (delay 1 1 (delay 0 0 (b 0) (assign 1)) (b 2))) (ovl (b 3) (weak (b 10))))",
     {2: pred(lambda r, L, d, t: r["v"] == L[0]), 10: pred(lambda r, L, d, t: d.triggered(0, t))},
     {1: item(V)}, {1: 0},
     decls="  sequence e_y;\n    bit [1:0] y;\n    @(posedge clk) (a, y = v) ##1 (v == y);\n"
           "  endsequence\n")
cell("two_detectors", "property", "", "c |-> e_ab.triggered || e_cd.matched",
     "(detect (delay 1 1 (b 0) (b 3)) (detect (delay 1 1 (b 5) (b 6)) (ovl (b 5) (weak (b 10)))))",
     {10: pred(lambda r, L, d, t: d.triggered(0, t) or d.matched(1, t))}, decls=AB + CD)


def trace_of(name, guarded):
    rng = random.Random(zlib.crc32(name.encode()))
    ticks = [{"a": rng.random() < 0.55, "b": rng.random() < 0.55, "c": rng.random() < 0.55,
              "d": rng.random() < 0.55, "v": rng.randrange(4)} for _ in range(TICKS)]
    disable = [False] * TICKS
    if guarded:
        for t in rng.sample(range(4, TICKS - 2), 3):
            disable[t] = True
    return ticks, disable


def design(name, c, directive, container, ticks, disable, guarded):
    guard = f" disable iff ({guarded})" if guarded else ""
    clock = f"@(posedge clk){guard} " if container == "outer" else ""
    inner = "" if container == "outer" else "@(posedge clk) "
    word = "sequence" if c["kind"] == "sequence" else "property"
    head = f"{word} p" + (f"({c['formal']})" if c["formal"] else "")
    lines = [f"  {head};"]
    if c["locals"]:
        lines.append(f"    {c['locals']}")
    lines += [f"    {inner}{c['body']};", f"  end{word}"]
    instance = "p" + (f"({c['actual']})" if c["actual"] else "")
    if container == "inner" and guarded:
        clock = f"disable iff ({guarded}) "
    spec = f"{clock}{instance}"
    if directive == "cover sequence":
        line = f'  cover sequence ({spec}) $display("%0d match", t);'
    elif directive == "cover property":
        line = f'  cover property ({spec}) $display("%0d pass", t);'
    else:
        line = (f'  assert property ({spec}) $display("%0d pass", t);\n'
                '    else $display("%0d fail", t);')
    rows = ", ".join(
        "7'b" + "".join("1" if tick[s] else "0" for s in "abcd") + ("1" if r else "0") +
        format(tick["v"], "02b") for tick, r in zip(ticks, disable))
    header = ["/*", f":name: {name}",
              f":description: {directive} with assertion local variables, match item calls or "
              "sequence methods against the Annex F oracle", ":tags: proc assert",
              ":type: simulation", ":lrm: 1800-2023 16.10 16.11 16.13.6 F.4.3 F.5.4 F.5.5",
              ":oracle: spec", ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
              ":generator: gen_sva_local_matrix.py@1", ":top_module: top",
              f":expected_stdout: @{name}.expected", "*/"]
    body = ["module top;", "  bit clk, a, b, c, d, r;", "  bit [1:0] v;", "  int t;",
            "  function automatic void note(int k, int x, int y);",
            '    $display("%0d note %0d %0d %0d", t, k, x, y);', "  endfunction",
            *c["decls"].rstrip("\n").split("\n")[: None if c["decls"] else 0], *lines, line,
            "  initial begin",
            f"    automatic bit [6:0] trace [{len(ticks)}] = '{{{rows}}};",
            "    foreach (trace[i]) begin", "      {a, b, c, d, r, v} = trace[i];",
            "      #5 clk = 1; t = i;", "      #5 clk = 0;", "    end", "  end", "endmodule"]
    return "\n".join(header + body) + "\n"


def expectations(c, directive, ticks, disable):
    program = c["program"]
    if c["kind"] == "sequence" and directive == "assert property":
        program = f"(weak {program})"
    if c["kind"] == "property" and directive == "cover property":
        program = program.replace("(weak ", "(strong ")
    preds = {k: f(ticks) for k, f in c["preds"].items()}
    items = {k: f(ticks) for k, f in c["items"].items()}
    results = sva_oracle.evaluate(program, [[0] for _ in ticks], disable, predicates=preds,
                                  items=items, assigns=c["assigns"])
    calls, actions = [], []
    for r in results:
        for tick, _, record in r.get("calls", []):
            calls.append((tick, r["start"], record))
        if r["outcome"] == "calls":
            continue
        if directive == "cover sequence":
            if r["outcome"] == "match":
                actions.append((r["tick"], r["start"], "match"))
            continue
        if r["outcome"] in ("pass", "vacuous"):
            actions.append((r["tick"], r["start"], "pass"))
        elif r["outcome"] == "fail" and directive == "assert property":
            actions.append((r["tick"], r["start"], "fail"))
    lines = [(tick, 0, start, tuple(record), f"{tick} note " + " ".join(map(str, record[:3])))
             for tick, start, record in calls]
    lines += [(tick, 1, start, (), f"{tick} {word}") for tick, start, word in actions]
    lines.sort(key=lambda x: x[:4])
    return "".join(text + "\n" for *_, text in lines)


def cells():
    for c in CELLS:
        for directive in c["directives"]:
            tag = directive.split()[0] + ("_sequence" if directive == "cover sequence" else "")
            for container in c["containers"]:
                yield f"{c['name']}_{tag}_{container}", c, directive, container


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    files = {}
    for base, c, directive, container in cells():
        for suffix, guarded in (("", ""), ("_disable", "r")):
            name = PREFIX + base + suffix
            ticks, disable = trace_of(name, guarded)
            files[name + ".sv"] = design(name, c, directive, container, ticks, disable, guarded)
            files[name + ".expected"] = expectations(c, directive, ticks, disable)
    stale = {f.name for f in OUT.glob(PREFIX + "*")} - files.keys()
    for name, text in files.items():
        path = OUT / name
        if not path.exists() or path.read_text() != text:
            if args.check:
                stale.add(name)
            else:
                path.write_text(text)
    for name in sorted(stale):
        if args.check:
            print("out of date:", name)
        elif (OUT / name).exists():
            (OUT / name).unlink()
    return int(args.check and bool(stale))


if __name__ == "__main__":
    raise SystemExit(main())
