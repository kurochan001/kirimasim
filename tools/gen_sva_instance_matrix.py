#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Generate the matrix of recursive properties and of output arguments of
sequences (IEEE 1800-2023 16.12.17, F.7 and 16.8.2; P16 M6,
docs/notes/p16-m6-aborts-recursion-proposal.md) in tests/suite/proc/.

  tools/gen_sva_instance_matrix.py           # writes the files
  tools/gen_sva_instance_matrix.py --check   # exit 1 if a file differs

The designs, their traces and the counters are those of
tools/gen_sva_abort_matrix.py. In the program of a cell, (rec N) is the
property (prop N P) again, which tools/sva_oracle.py unfolds, and an argument
of direction inout or output is the variable of the caller itself. The
counters go to tests/cli/sva_instance_counts.json.
"""
import sys

import gen_sva_abort_matrix as aborts
from gen_sva_abort_matrix import AB, A, B, X, Y

PREFIX = "sva_instance_"
VERSION = 1


def col(f):
    """A column of the cell, from the values of a, b, x and y."""
    return lambda run: [f(*r[:4]) for r in run.rows]


def n_of(run, t):
    return run.numbers[t]


# Recursion. Each form: name, the assertion, the declarations, the program and
# its own columns, 5 and up. `rest` is an instance one tick later.
ALWAYS = f"(prop 0 (pand (weak {AB}) (novl true (rec 0))))"
FORMS = [
    ("always", "@c a |=> r(a || b)", ["property r(p); p and (1'b1 |=> r(p)); endproperty"],
     f"(novl {A} {ALWAYS})", []),
    ("weak_until", "@c a |=> r(a || b, x && y)",
     ["property r(p, q); q or (p and (1'b1 |=> r(p, q))); endproperty"],
     f"(novl {A} (prop 0 (por (weak (b 5)) (pand (weak {AB}) (novl true (rec 0))))))",
     [col(lambda a, b, x, y: x and y)]),
    # The assertion is the instance itself, with the clock around or inside it.
    ("top", "@c r(a || b)", ["property r(p); p and (1'b1 |=> r(p)); endproperty"], ALWAYS, []),
    ("top_clock_inside", "r(a || b)", ["property r(p); @c p and (1'b1 |=> r(p)); endproperty"],
     ALWAYS, []),
    ("no_arguments", "@c a |=> r", ["property r; (a || b) and (1'b1 |=> r); endproperty"],
     f"(novl {A} {ALWAYS})", []),
    ("swapped", "@c a |=> r(a || x, b || y)",
     ["property r(p, q); p and (1'b1 |=> r(q, p)); endproperty"],
     f"(novl {A} (prop 0 (pand (weak (b 5)) (novl true (pand (weak (b 6)) (novl true (rec 0)))))))",
     [col(lambda a, b, x, y: a or x), col(lambda a, b, x, y: b or y)]),
    ("named_arguments", "@c a |=> r(.q(b || y), .p(a || x))",
     ["property r(p, q); p and (1'b1 |=> r(.p(q), .q(p))); endproperty"],
     f"(novl {A} (prop 0 (pand (weak (b 5)) (novl true (pand (weak (b 6)) (novl true (rec 0)))))))",
     [col(lambda a, b, x, y: a or x), col(lambda a, b, x, y: b or y)]),
    ("default", "@c a |=> r(a || b, x)",
     ["property r(p, bit q = 1'b0); (p || q) and (1'b1 |=> r(p)); endproperty"],
     f"(novl {A} (pand (weak (b 5)) (novl true {ALWAYS})))",
     [col(lambda a, b, x, y: a or b or x)]),
    ("constant", "@c a |=> r(x || y)", ["property r(p); (p || a) and (1'b1 |=> r(b)); endproperty"],
     f"(novl {A} (pand (weak (b 5)) (novl true {ALWAYS})))",
     [col(lambda a, b, x, y: a or x or y)]),
    ("typed", "@c a |=> r(n)",
     ["property r(bit p); (p || a || b) and (1'b1 |=> r(p)); endproperty"],
     f"(novl {A} (prop 0 (pand (weak (b 5)) (novl true (rec 0)))))",
     [lambda run: [r[4] or n & 1 for r, n in zip(run.rows, run.numbers)]]),
    ("sequence_property", "@c r(a ##1 b, y |-> a)",
     ["property r(sequence s, property q); s |=> q and r(s, q); endproperty"],
     f"(prop 0 (novl (delay 1 1 {A} {B}) (pand (ovl {Y} (weak {A})) (rec 0))))", []),
    ("mutual", "@c a |=> even(a || x, b || y)",
     ["property even(p, q); p and (1'b1 |=> odd(p, q)); endproperty",
      "property odd(p, q); q and (1'b1 |=> even(p, q)); endproperty"],
     f"(novl {A} (prop 0 (pand (weak (b 5)) (novl true (pand (weak (b 6)) (novl true (rec 0)))))))",
     [col(lambda a, b, x, y: a or x), col(lambda a, b, x, y: b or y)]),
    ("mutual_swapped", "@c a |=> even(a || x, b || y)",
     ["property even(p, q); p and (1'b1 |=> odd(q, p)); endproperty",
      "property odd(p, q); q and (1'b1 |=> even(p, q)); endproperty"],
     # p, p, q, q and so on.
     f"(novl {A} (prop 0 (pand (weak (b 5)) (novl true (pand (weak (b 5)) (novl true"
     f" (pand (weak (b 6)) (novl true (pand (weak (b 6)) (novl true (rec 0)))))))))))",
     [col(lambda a, b, x, y: a or x), col(lambda a, b, x, y: b or y)]),
    ("two_instances", "@c a |=> r",
     ["property r; (a || b) and (x |=> r) and (y ##1 a |=> r); endproperty"],
     f"(novl {A} (prop 0 (pand (pand (weak {AB}) (novl {X} (rec 0)))"
     f" (novl (delay 1 1 {Y} {A}) (rec 0)))))", []),
    # What gives the advance in time.
    ("antecedent", "@c r", ["property r; a ##1 b |-> (a || y) and r; endproperty"],
     f"(prop 0 (ovl (delay 1 1 {A} {B}) (pand (weak (b 5)) (rec 0))))",
     [col(lambda a, b, x, y: a or y)]),
    ("leading_delay", "@c r", ["property r; ##1 a |-> (b || x) and r; endproperty"],
     f"(prop 0 (ovl (delay 1 1 true {A}) (pand (weak (b 5)) (rec 0))))",
     [col(lambda a, b, x, y: b or x)]),
    ("nexttime", "@c a |=> r", ["property r; (a || b) and nexttime [2] r; endproperty"],
     f"(novl {A} (prop 0 (pand (weak {AB}) (next 2 (rec 0)))))", []),
    ("always_range", "@c a |=> r", ["property r; (a || b) and always [1:2] r; endproperty"],
     f"(novl {A} (prop 0 (pand (weak {AB}) (always 1 2 (rec 0)))))", []),
    ("if_else", "@c a |=> r", ["property r; if (a) (1'b1 |=> r) else b; endproperty"],
     f"(novl {A} (prop 0 (ifelse 0 (novl true (rec 0)) (weak {B}))))", []),
    ("case", "@c a |=> r",
     ["property r; case (n) 0, 1: 1'b1 |=> r; 2: a || b; default: b ##1 r2; endcase endproperty",
      "sequence r2; a || y; endsequence"],
     f"(novl {A} (prop 0 (ifelse 5 (novl true (rec 0)) (ifelse 6 (weak {AB})"
     f" (weak (delay 1 1 {B} (b 7)))))))",
     [lambda run: [n < 2 for n in run.numbers], lambda run: [n == 2 for n in run.numbers],
      col(lambda a, b, x, y: a or y)]),
    # Aborts inside a recursion and around it.
    ("accept_on", "@c a |=> r",
     ["property r; accept_on (x && y) ((a || b) and (1'b1 |=> r)); endproperty"],
     f"(novl {A} (prop 0 (aaccept 5 (pand (weak {AB}) (novl true (rec 0))))))",
     [col(lambda a, b, x, y: x and y)]),
    ("sync_reject_on", "@c a |=> r",
     ["property r; sync_reject_on (x && y) ((a || b) and (1'b1 |=> r)); endproperty"],
     f"(novl {A} (prop 0 (reject 5 (pand (weak {AB}) (novl true (rec 0))))))",
     [col(lambda a, b, x, y: x and y)]),
    ("in_accept_on", "@c accept_on (x) (a |=> r)",
     ["property r; (a || b) and (1'b1 |=> r); endproperty"],
     f"(aaccept 2 (novl {A} {ALWAYS}))", []),
    # Two clocks (16.13).
    ("clock_inside", "@c a |=> r", ["property r; @d (a || b) and (1'b1 |=> r); endproperty"],
     f"(novl {A} (clk 1 {ALWAYS}))", []),
    ("clocks", "r", ["property r; @c a |=> @d ((b || y) and (1'b1 |=> r)); endproperty"],
     f"(prop 0 (novl {A} (clk 1 (pand (weak (b 5)) (novl true (clk 0 (rec 0)))))))",
     [col(lambda a, b, x, y: b or y)]),
]

# Local variables (16.10): the items, with the variables that each writes, and
# the predicates that read them. The arguments of a recursive instance are
# assigned together, from their old values.
ONE = "(novl true (ovl (assign 1) (rec 0)))"
LOCALS = [
    ("local_count", "@c a |=> r(n)",
     ["property r(local input int k); k > 0 |-> (a || b) and (1'b1 |=> r(k - 1)); endproperty"],
     f"(novl {A} (ovl (assign 0) (prop 0 (ovl (b 5) (pand (weak {AB}) {ONE})))))",
     {0: ((0,), lambda run, t, L: (n_of(run, t),)), 1: ((0,), lambda run, t, L: (L[0] - 1,))},
     {5: lambda run, t, L: L[0] > 0}),
    ("local_top", "r(n)",
     ["property r(local input int k); @c k > 0 |-> (a || b) and (1'b1 |=> r(k - 1)); endproperty"],
     f"(ovl (assign 0) (prop 0 (ovl (b 5) (pand (weak {AB}) {ONE}))))",
     {0: ((0,), lambda run, t, L: (n_of(run, t),)), 1: ((0,), lambda run, t, L: (L[0] - 1,))},
     {5: lambda run, t, L: L[0] > 0}),
    ("local_together", "@c a |=> r(n, 2'd1)",
     ["property r(local input bit [1:0] u, local input bit [1:0] v);"
      " (n != u || a) and (1'b1 |=> r(v, u + v)); endproperty"],
     f"(novl {A} (ovl (assign 0) (prop 0 (pand (weak (b 5)) {ONE}))))",
     {0: ((0, 1), lambda run, t, L: (n_of(run, t), 1)),
      1: ((0, 1), lambda run, t, L: (L[1], (L[0] + L[1]) % 4))},
     {5: lambda run, t, L: n_of(run, t) != L[0] or run.rows[t][0]}),
    ("local_same", "@c a |=> r(n)",
     ["property r(local input bit [1:0] v); (n >= v || a) and (1'b1 |=> r(v)); endproperty"],
     f"(novl {A} (ovl (assign 0) (prop 0 (pand (weak (b 5)) (novl true (rec 0))))))",
     {0: ((0,), lambda run, t, L: (n_of(run, t),))},
     {5: lambda run, t, L: n_of(run, t) >= L[0] or run.rows[t][0]}),
    ("local_declared", "@c a |=> r",
     ["property r; bit [1:0] v = n; (a || b) and (1'b1 |=> (n != v || y) and r); endproperty"],
     f"(novl {A} (prop 0 (ovl (assign 0) (pand (weak {AB}) (novl true (pand (weak (b 5))"
     " (rec 0)))))))",
     {0: ((0,), lambda run, t, L: (n_of(run, t),))},
     {5: lambda run, t, L: n_of(run, t) != L[0] or run.rows[t][3]}),
    ("local_item", "@c r(a)",
     ["property r(p); bit [1:0] v; (p, v = n) |=> (n >= v || y) and r(p); endproperty"],
     f"(prop 0 (novl (delay 0 0 {A} (assign 0)) (pand (weak (b 5)) (rec 0))))",
     {0: ((0,), lambda run, t, L: (n_of(run, t),))},
     {5: lambda run, t, L: n_of(run, t) >= L[0] or run.rows[t][3]}),
    # A variable of the caller as an ordinary argument.
    ("local_actual", "p",
     ["property p; bit [1:0] w; @c (a, w = n) |=> r(w); endproperty",
      "property r(p); (n != p || b) and (1'b1 |=> r(p)); endproperty"],
     f"(novl (delay 0 0 {A} (assign 0)) (prop 0 (pand (weak (b 5)) (novl true (rec 0)))))",
     {0: ((0,), lambda run, t, L: (n_of(run, t),))},
     {5: lambda run, t, L: n_of(run, t) != L[0] or run.rows[t][1]}),
    ("local_clocks", "r(n)",
     ["property r(local input bit [1:0] v);"
      " @c a |=> @d ((n >= v || b) and (1'b1 |=> @c r2(v + 1))); endproperty",
      "property r2(local input bit [1:0] v);"
      " @c (n >= v || b) and (1'b1 |=> r2(v + 1)); endproperty"],
     f"(ovl (assign 0) (novl {A} (clk 1 (pand (weak (b 5)) (novl true (clk 0 (ovl (assign 1)"
     f" (prop 0 (pand (weak (b 5)) {ONE})))))))))",
     {0: ((0,), lambda run, t, L: (n_of(run, t),)),
      1: ((0,), lambda run, t, L: ((L[0] + 1) % 4,))},
     {5: lambda run, t, L: n_of(run, t) >= L[0] or run.rows[t][1]}),
]


def number(run, t, L):
    return (n_of(run, t),)


# Arguments of direction inout and output (16.8.2).
SV = "local inout bit [1:0] v"
OUT = "local output bit [1:0] w"
LATER = "|=> (n != k || y)"
OUTPUTS = [
    ("inout", f"@c (1'b1, k = n) ##0 s(k) {LATER}",
     [f"sequence s({SV}); (a, v = v + 1) ##1 b; endsequence"],
     f"(novl (delay 0 0 (assign 0) (delay 1 1 (delay 0 0 {A} (assign 1)) {B})) (weak (b 5)))",
     {0: ((0,), number), 1: ((0,), lambda run, t, L: ((L[0] + 1) % 4,))}),
    ("output", f"@c s(k) {LATER}", [f"sequence s({OUT}); a ##1 (b, w = n); endsequence"],
     f"(novl (delay 1 1 {A} (delay 0 0 {B} (assign 0))) (weak (b 5)))", {0: ((0,), number)}),
    # Each match gives its own value.
    ("output_matches", f"@c s(k) {LATER}",
     [f"sequence s({OUT}); a ##[1:2] (a || b, w = n); endsequence"],
     f"(novl (delay 1 2 {A} (delay 0 0 {AB} (assign 0))) (weak (b 5)))", {0: ((0,), number)}),
    ("inout_repeated", f"@c (1'b1, k = n) ##0 s(k)[*2] {LATER}",
     [f"sequence s({SV}); (a || b, v = v + n); endsequence"],
     f"(novl (delay 0 0 (assign 0) (rep 2 2 (delay 0 0 {AB} (assign 1)))) (weak (b 5)))",
     {0: ((0,), number), 1: ((0,), lambda run, t, L: ((L[0] + n_of(run, t)) % 4,))}),
    ("two", "@c (1'b1, k = n) ##0 s(k, m) |=> (n != k || n >= m)",
     [f"sequence s({SV}, {OUT}); (a, v = v + 1) ##1 (b, w = v ^ n); endsequence"],
     f"(novl (delay 0 0 (assign 0) (delay 1 1 (delay 0 0 {A} (assign 1))"
     f" (delay 0 0 {B} (assign 2)))) (weak (b 6)))",
     {0: ((0,), number), 1: ((0,), lambda run, t, L: ((L[0] + 1) % 4,)),
      2: ((1,), lambda run, t, L: (L[0] ^ n_of(run, t),))}),
    ("nested", f"@c outer(k) {LATER}",
     [f"sequence outer({OUT}); s(w) ##1 a; endsequence",
      f"sequence s({OUT}); (b, w = n) ##1 (a || b); endsequence"],
     f"(novl (delay 1 1 (delay 1 1 (delay 0 0 {B} (assign 0)) {AB}) {A}) (weak (b 5)))",
     {0: ((0,), number)}),
    ("or", f"@c (s(k) or u(k)) {LATER}",
     [f"sequence s({OUT}); (a, w = n) ##1 b; endsequence",
      f"sequence u({OUT}); a ##2 (b, w = n + 1); endsequence"],
     f"(novl (or (delay 1 1 (delay 0 0 {A} (assign 0)) {B}) (delay 2 2 {A} (delay 0 0 {B}"
     " (assign 1)))) (weak (b 5)))",
     {0: ((0,), number), 1: ((0,), lambda run, t, L: ((n_of(run, t) + 1) % 4,))}),
    # The value is cast to the type of each variable on its way.
    ("types", "@c (1'b1, k = n) ##0 s(k) |=> (n >= k || y)",
     ["sequence s(local inout bit [2:0] v); (a, v = v + 6) ##1 (b, v = v >> 1); endsequence"],
     f"(novl (delay 0 0 (assign 0) (delay 1 1 (delay 0 0 {A} (assign 1)) (delay 0 0 {B}"
     " (assign 2)))) (weak (b 7)))",
     {0: ((0,), number), 1: ((0,), lambda run, t, L: ((L[0] + 6) % 8,)),
      2: ((0,), lambda run, t, L: ((L[0] >> 1) % 4,))}),
    ("declared", f"@c s(k) {LATER}",
     [f"sequence s({OUT}); bit [1:0] u = n; (a || b) ##1 (b, w = u + n); endsequence"],
     f"(novl (scope 1 1 (delay 1 1 (delay 0 0 (assign 1) {AB}) (delay 0 0 {B} (assign 0))))"
     " (weak (b 5)))",
     {0: ((0,), lambda run, t, L: ((L[1] + n_of(run, t)) % 4,)), 1: ((1,), number)}),
    ("clocks", f"@c s(k) {LATER}",
     [f"sequence s({OUT}); a ##1 @d (b, w = n); endsequence"],
     f"(novl (delay 1 1 {A} (clk 1 (delay 0 0 {B} (assign 0)))) (weak (b 5)))",
     {0: ((0,), number)}),
    # An item after a sequence whose last clock is another one.
    ("item_clocks", f"@c ((a ##1 @d b), k = n) {LATER}", [],
     f"(novl (delay 1 1 {A} (clk 1 (delay 0 0 {B} (assign 0)))) (weak (b 5)))",
     {0: ((0,), number)}),
]
READS = {5: lambda run, t, L: n_of(run, t) != L[0] or run.rows[t][3],
         6: lambda run, t, L: n_of(run, t) != L[0] or n_of(run, t) >= L[1],
         7: lambda run, t, L: n_of(run, t) >= L[0] or run.rows[t][3]}


def cells():
    def one(form, about, text, declared, program, **more):
        return aborts.cell(PREFIX + form, about, aborts.written(text, "accept_on"),
                           [aborts.written(line, "accept_on") for line in declared], program,
                           generator=f"gen_sva_instance_matrix.py@{VERSION}", **more)

    recursion = {"clauses": "16.12.17 F.7"}
    forms = {form: rest for form, *rest in FORMS}
    for form, text, declared, program, columns in FORMS:
        yield one("recursive_" + form, "a recursive property", text, declared, program,
                  columns=columns, exact=form != "always_range", **recursion)
    for form, text, declared, program, items, over in LOCALS:
        yield one("recursive_" + form, "local variables of a recursive property", text, declared,
                  program, items=items, over=over, clauses="16.10 16.12.17 F.7")
    text, declared, program, columns = forms["weak_until"]
    yield one("recursive_disable", "a recursive property and a disable condition",
              text.replace("@c ", "@c disable iff (off) "), declared, program, columns=columns,
              disable=True, **recursion)
    yield one("recursive_cover", "a recursive property that is covered", text, declared,
              program.replace("(weak", "(strong"), columns=columns, directive="cover property",
              **recursion)
    for form, text, declared, program, items in OUTPUTS:
        used = {k: f for k, f in READS.items() if f"(b {k})" in program}
        yield one("argument_" + form, "the values that a sequence gives to its caller", "p",
                  [*declared, f"property p; bit [1:0] k, m; {text}; endproperty"], program,
                  items=items, over=used, clauses="16.8.2 16.10 F.5.5")


if __name__ == "__main__":
    sys.exit(aborts.main(cells, PREFIX, "sva_instance_counts.json", __doc__))
