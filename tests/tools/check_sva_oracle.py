#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Hand-worked cases for tools/sva_oracle.py.

Each case names the clause of IEEE 1800-2023 it rests on and says why the
expected answer is right. Traces are written one string per clock tick, one
character per predicate: predicate 0 is called a, 1 b, 2 c and 3 d below.
Property results are "outcome@tick" per attempt in start order ("pending"
has no tick); cover-sequence results are (start, end) pairs.

Every case is also run with a doubled look-ahead horizon, without the
oracle's reuse of decided values and with its internal checks on, and with
the predicates given as callables (the oracle's path for local variables),
and must give the same answer; a fixed-seed sweep of generated programs
checks the same agreement.

The cases for local variables, subroutine calls and sequence methods (16.10,
16.11, 16.13.6) give each tick as a dict of named signals; predicates and
items are callables over that trace. Their calls are shown per attempt start
as (tick, item, record).
"""

import json
import random
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import sva_oracle  # noqa: E402

failures = []


def trace(rows):
    return [[ch == "1" for ch in row] for row in rows]


def flags(text):
    return None if text is None else [ch == "1" for ch in text]


def show(result):
    if result and result[0]["outcome"] == "match":
        return [(r["start"], r["tick"]) for r in result]
    return [r["outcome"] if r["tick"] is None else f"{r['outcome']}@{r['tick']}" for r in result]


def as_callables(rows):
    """Predicates 0 to 3 as callables reading the columns of rows."""
    return {k: (lambda k: lambda t, L, det: rows[t][k])(k) for k in range(4)}


def without_calls(result):
    return [{k: v for k, v in r.items() if k != "calls"} for r in result
            if r["outcome"] != "calls"]


def check(name, program, rows, expected, disable=None):
    try:
        got = show(sva_oracle.evaluate(program, trace(rows), flags(disable)))
        again = show(sva_oracle._evaluate(program, trace(rows), flags(disable),
                                          horizon_scale=2, shortcut=False, check=True))
        padded = trace([row.ljust(4, "0") for row in rows])
        extended = show(without_calls(sva_oracle._evaluate(
            program, padded, flags(disable), check=True, predicates=as_callables(padded))))
    except Exception as err:  # noqa: BLE001 - report and go on
        failures.append(f"{name}: {program}: raised {err!r}")
        return
    if got != list(expected):
        failures.append(f"{name}: {program}\n  expected {list(expected)}\n  got      {got}")
    if again != got:
        failures.append(f"{name}: {program}: the checked evaluation differs\n  {again}\n  {got}")
    if extended != got:
        failures.append(f"{name}: {program}: the evaluation with callables differs\n"
                        f"  {extended}\n  {got}")


def signals(n, **columns):
    """n ticks of named signals: a column is a string of 0/1 or a list of values."""
    return [{name: int(v[t]) if isinstance(v, str) else v[t] for name, v in columns.items()}
            for t in range(n)]


def sig(ticks, name):
    """A predicate that reads one signal."""
    return lambda t, L, det: bool(ticks[t][name])


def context(t, L, det):
    """A call record: the context at the call."""
    return tuple(sorted(L.items()))


def check_locals(name, program, ticks, expected, calls=None, predicates=None, items=None,
                 assigns=None, disable=None):
    """Like check(), with callables; `calls` maps an attempt start to its calls."""
    kwargs = {"predicates": predicates or {}, "items": items, "assigns": assigns}
    try:
        result = sva_oracle.evaluate(program, ticks, flags(disable), **kwargs)
        again = sva_oracle._evaluate(program, ticks, flags(disable), horizon_scale=2,
                                     shortcut=False, check=True, **kwargs)
    except Exception as err:  # noqa: BLE001 - report and go on
        failures.append(f"{name}: {program}: raised {err!r}")
        return
    got = show(without_calls(result))
    fired = {}
    for r in result:
        if r["calls"]:
            fired.setdefault(r["start"], []).extend(tuple(c) for c in r["calls"])
    want = {k: [tuple(c) for c in v] for k, v in (calls or {}).items()}
    if got != list(expected) or fired != want:
        failures.append(f"{name}: {program}\n  expected {list(expected)} {want}\n"
                        f"  got      {got} {fired}")
    if again != result:
        failures.append(f"{name}: {program}: the checked evaluation differs\n  {again}\n"
                        f"  {result}")


def sequences():
    # 16.7, F.5.2: a Boolean matches the one tick at which it holds.
    check("bool", "(b 0)", ["1", "0", "1"], [(0, 0), (2, 2)])
    # 16.7: `true` matches every existing tick, whatever the samples.
    check("true", "true", ["0", "0", "0"], [(0, 0), (1, 1), (2, 2)])
    # 16.7, F.3.4.2.2: a ##[1:2] b. From 0, a holds and b holds at 1 and at
    # 2, so two matches; from 2, b holds at 3 and tick 4 does not exist.
    check("delay range", "(delay 1 2 (b 0) (b 1))", ["10", "01", "11", "01"],
          [(0, 1), (0, 2), (2, 3)])
    # F.3.4.2.2, F.5.2: ##0 is fusion, both on the same tick; only tick 2
    # has a and b together.
    check("fusion", "(delay 0 0 (b 0) (b 1))", ["10", "01", "11", "01"], [(2, 2)])
    # F.3.4.2.2: a ##[2:$] b from 0 ends at every later b from tick 2 on;
    # from 4, no tick 6 exists.
    check("delay unbounded", "(delay 2 $ (b 0) (b 1))", ["10", "01", "00", "01", "11"],
          [(0, 3), (0, 4)])
    # 16.7: a leading ##1 b is `true ##1 b`: b one tick after the start.
    check("leading delay", "(delay 1 1 true (b 1))", ["01", "00", "01"], [(1, 2)])
    # 16.7: a leading ##[0:2] b ends at any b in the start tick or the next two.
    check("leading delay range", "(delay 0 2 true (b 1))", ["00", "00", "01"],
          [(0, 2), (1, 2), (2, 2)])
    # 16.9.2, F.3.4.2.1: a[*2:3] needs two or three consecutive ticks of a.
    check("rep range", "(rep 2 3 (b 0))", ["1", "1", "1", "0", "1", "1"],
          [(0, 1), (0, 2), (1, 2), (4, 5)])
    # 16.9.2: a[+] ends at every tick of an unbroken run of a from the start.
    check("rep unbounded", "(rep 1 $ (b 0))", ["1", "1", "0", "1"],
          [(0, 0), (0, 1), (1, 1), (3, 3)])
    # 16.9.2: (a ##1 b)[*2] puts the second iteration right after the first.
    check("rep of a sequence", "(rep 2 2 (delay 1 1 (b 0) (b 1)))",
          ["10", "01", "10", "01", "10"], [(0, 3)])
    # 16.9.2: a[->2] ends at the second tick (counted from the start) at
    # which a holds.
    check("goto", "(goto 2 2 0)", ["0", "1", "0", "1", "1"], [(0, 3), (1, 3), (2, 4), (3, 4)])
    # 16.9.2: a[->1:2] ends at the first and at the second occurrence.
    check("goto range", "(goto 1 2 0)", ["0", "1", "1", "0"],
          [(0, 1), (0, 2), (1, 1), (1, 2), (2, 2)])
    # 16.9.2: a[=1] ends at the occurrence and at each later tick until a
    # holds again.
    check("ncons", "(ncons 1 1 0)", ["0", "1", "0", "0", "1"],
          [(0, 1), (0, 2), (0, 3), (1, 1), (1, 2), (1, 3), (2, 4), (3, 4), (4, 4)])
    # 16.9.2: followed by ##1 b, goto must end on the occurrence, so b must
    # come right after a; nonconsecutive may stretch over ticks without a.
    check("goto then b", "(delay 1 1 (goto 1 1 0) (b 1))", ["00", "10", "01", "01"],
          [(0, 2), (1, 2)])
    check("ncons then b", "(delay 1 1 (ncons 1 1 0) (b 1))", ["00", "10", "01", "01"],
          [(0, 2), (0, 3), (1, 2), (1, 3)])
    # 16.9.5: `and` ends when the later operand ends: a at 0 and b ##1 c
    # over 0..1 end together at 1; from 2, c fails at 3.
    check("and", "(and (b 0) (delay 1 1 (b 1) (b 2)))", ["110", "001", "110", "000"], [(0, 1)])
    # 16.9.7: `or` has the matches of both operands.
    check("or", "(or (b 0) (delay 1 1 (b 1) (b 2)))", ["110", "001", "110", "000"],
          [(0, 0), (0, 1), (2, 2)])
    # 16.9.6: a[+] intersect a three-tick sequence: three ticks of a.
    check("intersect", "(isect (rep 1 $ (b 0)) (delay 2 2 true true))", ["1", "1", "1", "1", "0"],
          [(0, 2), (1, 3)])
    # 16.9.10: b within (a ##2 c): from 0, b at 1 lies inside 0..2; from 3,
    # no b inside 3..5.
    check("within", "(within (b 1) (delay 2 2 (b 0) (b 2)))",
          ["100", "010", "001", "100", "000", "001"], [(0, 2)])
    # 16.9.9: a throughout (b ##1 c): from 2, b ##1 c matches but a is low at 2.
    check("throughout", "(thru 0 (delay 1 1 (b 1) (b 2)))", ["110", "101", "010", "101"],
          [(0, 1)])
    # 16.9.8: first_match keeps only the earliest end (2, not 3).
    check("first_match", "(first (delay 1 3 (b 0) (b 1)))", ["10", "00", "01", "01"], [(0, 2)])


def empty_matches():
    # 16.9.2.1: an empty match fused (##0) with anything never matches, so
    # only the c branch matches.
    check("empty ##0 seq", "(or (delay 0 0 (rep 0 0 (b 0)) (b 1)) (b 2))", ["110", "111", "010"],
          [(1, 1)])
    check("seq ##0 empty", "(or (delay 0 0 (b 0) (rep 0 0 (b 1))) (b 2))", ["100", "001"],
          [(1, 1)])
    # 16.9.2.1: the fusion does not match at all, so nothing can follow it,
    # not even when b holds one tick before c.
    check("empty ##0 seq, then more", "(delay 1 1 (delay 0 0 (rep 0 0 (b 0)) (b 1)) (b 2))",
          ["010", "001"], [])
    # 16.9.2.1: (empty ##1 b) is (##0 b), that is b at the start.
    check("empty ##1 seq", "(delay 1 1 (rep 0 0 (b 0)) (b 1))", ["01", "00", "01"],
          [(0, 0), (2, 2)])
    # 16.9.2.1: (empty ##2 b) is (##1 b).
    check("empty ##2 seq", "(delay 2 2 (rep 0 0 (b 0)) (b 1))", ["01", "00", "01"], [(1, 2)])
    # 16.9.2.1: (a ##1 empty) is (a ##0 true), that is a.
    check("seq ##1 empty", "(delay 1 1 (b 0) (rep 0 0 (b 1)))", ["10", "00", "10"],
          [(0, 0), (2, 2)])
    # 16.9.2.1: (a ##2 empty) is (a ##1 true); from 2, tick 3 does not exist.
    check("seq ##2 empty", "(delay 2 2 (b 0) (rep 0 0 (b 1)))", ["10", "00", "10"], [(0, 1)])
    # 16.9.2.1: a[*0:1] ##2 b splits into (##1 b) or (a ##2 b).
    check("optional ##2", "(delay 2 2 (rep 0 1 (b 0)) (b 1))", ["10", "01", "01"],
          [(0, 1), (0, 2), (1, 2)])
    # 16.9.5, F.3.4.2.4: an empty operand of `and` ends first, so the
    # composite ends with the other operand.
    check("and with empty", "(and (rep 0 1 (b 0)) (b 1))", ["01", "10", "11"], [(0, 0), (2, 2)])
    # 16.9.2, F.5.2: iterations of (a[*0:1])[*2] may be empty; only the
    # nonempty matches are reported.
    check("rep of optional", "(rep 2 2 (rep 0 1 (b 0)))", ["1", "1", "0"],
          [(0, 0), (0, 1), (1, 1)])
    # 16.9.2, 16.9.2.1: a[->0:1] may match empty, so b may come at the start.
    check("goto zero ##1", "(delay 1 1 (goto 0 1 0) (b 1))", ["01", "10", "01"],
          [(0, 0), (0, 2), (1, 2), (2, 2)])


def properties():
    # 16.12.2, F.5.3.2: a ##1 b decides at its end; a missing a or b fails.
    check("weak", "(weak (delay 1 1 (b 0) (b 1)))", ["10", "11", "00"],
          ["pass@1", "fail@2", "fail@2"])
    # 16.12.2: weak and strong decide alike here; at the end of the trace
    # both stay pending (the simulator's documented choice).
    check("weak at end", "(weak (delay 1 1 (b 0) (b 1)))", ["10", "11", "10"],
          ["pass@1", "fail@2", "pending"])
    check("strong at end", "(strong (delay 1 1 (b 0) (b 1)))", ["10", "11", "10"],
          ["pass@1", "fail@2", "pending"])
    # 16.12.3; 16.14.8 c), d): not of a sequence is nonvacuous.
    check("not", "(not (weak (b 0)))", ["1", "0"], ["fail@0", "pass@1"])
    # 16.12.9, 16.14.8 d), j): #-# with no antecedent match is false and
    # vacuous, so its negation passes vacuously; with a match whose
    # consequent fails, the negation passes nonvacuously.
    check("not of followed-by", "(not (fol (b 0) (weak (b 1))))", ["00", "10", "11"],
          ["vacuous@0", "pass@1", "fail@2"])
    # 16.12.5; 16.14.8 f), h): one nonvacuous side is enough; both vacuous is
    # vacuous; one false side fails.
    check("and property", "(pand (ovl (b 0) (weak (b 1))) (ovl (b 2) (weak (b 3))))",
          ["1100", "0000", "0010"], ["pass@0", "vacuous@1", "fail@2"])
    # 16.12.4; 16.14.8 e): at 1 the left side fails nonvacuously and the
    # right holds vacuously; the `or` holds and is nonvacuous because the
    # left evaluation is.
    check("or property", "(por (ovl (b 0) (weak (b 1))) (ovl (b 2) (weak (b 3))))",
          ["0000", "1000", "1010"], ["vacuous@0", "pass@1", "fail@2"])
    # 16.12.8; 16.14.8 z): implies is nonvacuous only when its left side is
    # true and nonvacuous and its right side nonvacuous.
    check("implies", "(implies (ovl (b 0) (weak (b 1))) (weak (b 2)))",
          ["111", "001", "100", "110"], ["pass@0", "vacuous@1", "vacuous@2", "fail@3"])
    # 16.12.8; 16.14.8 aa): iff of sequences, equal or not.
    check("iff", "(iff (weak (b 0)) (weak (b 1)))", ["11", "00", "10"],
          ["pass@0", "pass@1", "fail@2"])
    check("iff vacuous", "(iff (ovl (b 0) (weak (b 1))) (ovl (b 2) (weak (b 3))))",
          ["0000", "1111"], ["vacuous@0", "pass@1"])
    # 16.12.7; 16.14.8 h): from 0 the consequent holds at the end 1; from 1
    # it fails at the end 2; from 2 and 3, a is low, so no end can come and
    # the success is vacuous at once.
    check("overlapped", "(ovl (delay 1 1 (b 0) (b 1)) (weak (b 2)))",
          ["100", "111", "010", "000"], ["pass@1", "fail@2", "vacuous@2", "vacuous@3"])
    # 16.12.7: every end of the antecedent starts a consequent; the one at 2
    # fails.
    check("overlapped, two ends", "(ovl (delay 1 2 (b 0) (b 1)) (weak (b 2)))",
          ["100", "011", "010"], ["fail@2", "vacuous@1", "vacuous@2"])
    # 16.12.7, F.5.3.1: |-> ignores an empty match of the antecedent.
    check("overlapped, empty antecedent", "(ovl (rep 0 1 (b 0)) (weak (b 1)))",
          ["00", "11", "01", "11"], ["vacuous@0", "pass@1", "vacuous@2", "pass@3"])
    # 16.12.7: a |=> b checks b one tick after a.
    check("nonoverlapped", "(novl (b 0) (weak (b 1)))", ["10", "01", "10", "00"],
          ["pass@1", "vacuous@1", "fail@3", "vacuous@3"])
    # 16.12.7 with 16.9.2.1: an empty match of the antecedent starts the
    # consequent at the start tick itself, and a match of a starts it one
    # tick later. From 0: b holds at 0 and a is low, decided at 0 and
    # nonvacuous (16.14.8 h)). From 1: b at 1 holds but b at 2 fails. From
    # 2: b fails at 2. From 3: b at 4 is not in the trace.
    check("nonoverlapped, empty antecedent", "(novl (rep 0 1 (b 0)) (weak (b 1)))",
          ["01", "11", "00", "11"], ["pass@0", "fail@2", "fail@2", "pending"])
    # 16.12.9: a #-# b needs a and b at the start tick.
    check("followed-by", "(fol (b 0) (weak (b 1)))", ["11", "10", "01"],
          ["pass@0", "fail@1", "fail@2"])
    # 16.12.9; 16.14.8 j): the consequent holds vacuously, so the
    # followed-by holds vacuously.
    check("followed-by vacuous", "(fol (b 0) (ovl (b 1) (weak (b 2))))",
          ["100", "110", "111"], ["vacuous@0", "fail@1", "pass@2"])
    # 16.12.9: a #=# b; from 1 and 2, a is low and there is no empty match.
    check("nonoverlapped followed-by", "(nfol (b 0) (weak (b 1)))", ["10", "01", "00"],
          ["pass@1", "fail@1", "fail@2"])
    # 16.12.9 with 16.9.2.1; 16.14.8 k): the empty match starts b at the
    # start tick. From 1: b fails there and a is low, so false. From 2: b
    # fails at 2 but a at 2 starts b at 3, which holds.
    check("nonoverlapped followed-by, empty", "(nfol (rep 0 1 (b 0)) (weak (b 1)))",
          ["01", "00", "10", "01"], ["pass@0", "fail@1", "pass@3", "pass@3"])
    # 16.12.6, F.3.4.3.4; 16.14.8 g): a false condition without else is a
    # vacuous success.
    check("if", "(if 0 (weak (b 1)))", ["00", "11", "10"], ["vacuous@0", "pass@1", "fail@2"])
    # 16.14.8 g): with else, the vacuity is the chosen branch's.
    check("if-else", "(ifelse 0 (weak (b 1)) (ovl (b 2) (weak (b 3))))",
          ["0000", "0011", "1100", "0010"], ["vacuous@0", "pass@1", "pass@2", "fail@3"])


def temporal():
    # 16.12.10: nexttime[1] looks at the next tick; the last attempt has none.
    check("nexttime", "(next 1 (weak (b 0)))", ["0", "1", "0"], ["pass@1", "fail@2", "pending"])
    # F.3.4.3.9: nexttime[0] is the start tick itself.
    check("nexttime 0", "(next 0 (weak (b 0)))", ["1", "0"], ["pass@0", "fail@1"])
    # 16.14.8 m): nonvacuous iff the property two ticks on is.
    check("nexttime vacuity", "(next 2 (ovl (b 0) (weak (b 1))))", ["00", "00", "00", "11"],
          ["vacuous@2", "pass@3", "pending", "pending"])
    # 16.14.8 e), l): the `or` is decided at the start tick by its vacuous
    # left side; the nexttime attempt has not reached its next tick then,
    # so it is vacuous at that cut although c later holds.
    check("nexttime not yet started", "(por (ovl (b 0) (weak (b 1))) (next 1 (weak (b 2))))",
          ["001", "001"], ["vacuous@0", "vacuous@1"])
    # 16.12.10: s_nexttime[2].
    check("s_nexttime", "(snext 2 (weak (b 0)))", ["0", "0", "1", "0"],
          ["pass@2", "fail@3", "pending", "pending"])
    # 16.14.8 n): vacuous when the property at the next tick is.
    check("s_nexttime vacuity", "(snext 1 (ovl (b 0) (weak (b 1))))", ["11", "00"],
          ["vacuous@1", "pending"])
    # 16.12.11: unbounded always never passes on a finite trace and fails
    # at the first low a.
    check("always", "(always 0 $ (weak (b 0)))", ["1", "1", "0", "1"],
          ["fail@2", "fail@2", "fail@2", "pending"])
    # 16.12.11: always [2:$] ignores the first two ticks.
    check("always from 2", "(always 2 $ (weak (b 0)))", ["0", "0", "1", "0"],
          ["fail@3", "fail@3", "pending", "pending"])
    # 16.12.11; 16.14.8 q): always [1:2] of a |-> b. From 0: tick 1 holds
    # vacuously, tick 2 nonvacuously. From 1 and 2: tick 3 fails. From 3:
    # ticks 4 and 5 both hold vacuously. From 4 and 5: past the trace.
    check("always bounded", "(always 1 2 (ovl (b 0) (weak (b 1))))",
          ["00", "00", "11", "10", "00", "00"],
          ["pass@2", "fail@3", "fail@3", "vacuous@5", "pending", "pending"])
    # 16.14.8 e), p): the right side holds vacuously and decides the `or`;
    # the always is nonvacuous at 1 only, where c |-> d holds nonvacuously.
    check("always vacuity", "(por (always 0 $ (ovl (b 2) (weak (b 3)))) (ovl (b 0) (weak (b 1))))",
          ["0000", "0011", "0000"], ["vacuous@0", "pass@1", "vacuous@2"])
    # 16.14.8 p) at the cut: the `or` is decided at 1 by its vacuous right
    # side. Inside the always, the tick-0 attempt (d, or a ##2 b, |-> c) is
    # still pending at 1: it has not failed, so the nonvacuous tick-1
    # attempt (d at 1, then c) makes the always, and the `or`, nonvacuous.
    check("always with a pending earlier tick",
          "(por (always 0 1 (ovl (or (b 3) (delay 2 2 (b 0) (b 1))) (weak (b 2))))"
          " (next 1 (ovl (b 0) (weak (b 0)))))", ["1000", "0011"], ["pass@1", "pending"])
    # 16.12.11: s_always [0:1].
    check("s_always", "(salways 0 1 (weak (b 0)))", ["1", "1", "0"],
          ["pass@1", "fail@2", "fail@2"])
    # 16.14.8 r): both ticks vacuous from 0; tick 2 nonvacuous from 1.
    check("s_always vacuity", "(salways 0 1 (ovl (b 0) (weak (b 1))))", ["00", "00", "11"],
          ["vacuous@1", "pass@2", "pending"])
    # 16.12.13: eventually [1:2]; from 2, neither 3 nor 4 has a.
    check("eventually", "(event 1 2 (weak (b 0)))", ["0", "0", "1", "0", "0"],
          ["pass@2", "pass@2", "fail@4", "pending", "pending"])
    # 16.14.8 u): the first tick holds vacuously and decides it.
    check("eventually vacuity", "(event 0 1 (ovl (b 0) (weak (b 1))))", ["00", "11"],
          ["vacuous@0", "pass@1"])
    # 16.12.13: s_eventually waits for a.
    check("s_eventually", "(sevent 0 $ (weak (b 0)))", ["0", "0", "1", "0"],
          ["pass@2", "pass@2", "pass@2", "pending"])
    # 16.14.8 s).
    check("s_eventually vacuity", "(sevent 0 $ (ovl (b 0) (weak (b 1))))", ["00", "11"],
          ["vacuous@0", "pass@1"])
    # 16.14.8 t): from 0, tick 1 fails nonvacuously (and does not hold), so
    # the success at 2 is nonvacuous; from 1, tick 2 holds vacuously first.
    check("s_eventually bounded vacuity", "(sevent 1 2 (ovl (b 0) (weak (b 1))))",
          ["11", "10", "00", "11"], ["pass@2", "vacuous@2", "pass@3", "pending"])
    # 16.12.12: a until b needs a up to the tick before b.
    check("until", "(until (weak (b 0)) (weak (b 1)))", ["10", "10", "01", "00", "10"],
          ["pass@2", "pass@2", "pass@2", "fail@3", "pending"])
    check("s_until", "(suntil (weak (b 0)) (weak (b 1)))", ["10", "10", "01", "00", "10"],
          ["pass@2", "pass@2", "pass@2", "fail@3", "pending"])
    # 16.12.12: a until_with b needs a up to and including the tick of b.
    check("until_with", "(untilw (weak (b 0)) (weak (b 1)))", ["10", "11", "00"],
          ["pass@1", "pass@1", "fail@2"])
    check("s_until_with", "(suntilw (weak (b 0)) (weak (b 1)))", ["10", "11", "00"],
          ["pass@1", "pass@1", "fail@2"])
    # 16.14.8 v), w): at 0 both operands are vacuous and the right one
    # holds, so no later tick can count.
    check("until vacuity", "(until (ovl (b 0) (weak (b 1))) (ovl (b 2) (weak (b 3))))",
          ["0000", "0011"], ["vacuous@0", "pass@1"])
    check("s_until vacuity", "(suntil (ovl (b 0) (weak (b 1))) (ovl (b 2) (weak (b 3))))",
          ["0000", "0011"], ["vacuous@0", "pass@1"])
    # 16.14.8 x), y) count only the left operand's vacuity: at 0 the left
    # holds vacuously and c holds, so the success is vacuous. (Unrolling
    # Annex F's derived form p until (p and q) would count c's sequence too
    # and call it nonvacuous; the oracle follows 16.14.8.)
    check("until_with vacuity", "(untilw (ovl (b 0) (weak (b 1))) (weak (b 2)))",
          ["001", "111"], ["vacuous@0", "pass@1"])
    check("s_until_with vacuity", "(suntilw (ovl (b 0) (weak (b 1))) (weak (b 2)))",
          ["001", "111"], ["vacuous@0", "pass@1"])


def aborts():
    # 16.12.14, F.5.3.1; 16.14.8 ad): c at 1 aborts the attempts from 0
    # and 1 before a ##1 b was decided (from 0 it would fail at 1, but the
    # abort takes precedence at the same tick); both succeed vacuously. From
    # 2, the operand passes at 3 with no c; from 3, 4 and 5 it fails.
    rows = ["100", "001", "100", "010", "100", "000"]
    check("sync_accept_on", "(accept 2 (weak (delay 1 1 (b 0) (b 1))))", rows,
          ["vacuous@1", "vacuous@1", "pass@3", "fail@3", "fail@5", "fail@5"])
    # 16.12.14; 16.14.8 ae): the same aborts now fail.
    check("sync_reject_on", "(reject 2 (weak (delay 1 1 (b 0) (b 1))))", rows,
          ["fail@1", "fail@1", "pass@3", "fail@3", "fail@5", "fail@5"])
    # 16.12.14; 16.14.8 ad): from 0, a holds and decides the operand at 0,
    # before c comes; from 1, c at the start tick aborts it.
    check("accept after decision", "(accept 2 (weak (b 0)))", ["100", "001"],
          ["pass@0", "vacuous@1"])
    # 16.12.14: from 0, the operand of the reject holds at 0, so c at 1
    # changes nothing and the `and` passes with b at 1; from 1, c aborts at
    # once.
    check("abort after the operand was decided", "(pand (reject 2 (weak (b 0))) (next 1 (weak (b 1))))",
          ["100", "011"], ["pass@1", "fail@1"])
    # 16.14.8 ad) "clock events of that evaluation attempt": the accept is
    # decided at 0 by a, so c at 1 is outside its attempt and it stays
    # nonvacuous; the `and` is decided at 1, where its right side holds
    # vacuously, and is nonvacuous through the accept.
    check("abort condition after the decision", "(pand (accept 2 (weak (b 0)))"
          " (next 1 (ovl (b 1) (weak (b 1)))))", ["100", "001"], ["pass@1", "pending"])
    # 16.12.14: with both conditions at the same tick, the outer abort wins.
    check("nested aborts, same tick", "(accept 2 (reject 3 (weak (delay 1 1 (b 0) (b 1)))))",
          ["1000", "0011"], ["vacuous@1", "vacuous@1"])
    # 16.12.14: the inner reject at 1 decides false before the outer c at 2.
    check("nested aborts, inner first", "(accept 2 (reject 3 (weak (delay 1 1 (b 0) (b 1)))))",
          ["1000", "0001", "0010"], ["fail@1", "fail@1", "vacuous@2"])


def asynchronous_aborts():
    # 16.12.14, F.5.1: the time steps are the letters, and the clock ticks at
    # 0, 2 and 4. a holds at 0 and 4, b at 4, and c only at 1.
    rows = trace(["1000", "0010", "0000", "0000", "1100"])
    ticks = [{0}, set(), {0}, set(), {0}]
    operand = "(weak (delay 1 1 (b 0) (b 1))))"
    for name, program, expected in (
            # accept_on reads c at 1, before b decides at 2.
            ("accept_on between ticks", "(aaccept 2 " + operand, "vacuous@1"),
            ("reject_on between ticks", "(areject 2 " + operand, "fail@1"),
            # sync_accept_on reads it at ticks only: b fails at 2.
            ("sync_accept_on between ticks", "(accept 2 " + operand, "fail@2")):
        text, made = sva_oracle.rewrite_clocks(program, 4)
        result = show(sva_oracle.evaluate(text, sva_oracle.clocked_trace(rows, ticks, made)))
        # From 2, a is missing at once; from 4, b would come later.
        if [result[t] for t in (0, 2, 4)] != [expected, "fail@2", "pending"]:
            failures.append(f"{name}: {result}")


def recursion():
    # 16.12.17, F.7: p is a and (1 |=> p), which is `always a` (16.12.11).
    always = "(prop 0 (pand (weak (b 0)) (novl true (rec 0))))"
    check("recursive always", always, ["1", "1", "0", "1"],
          ["fail@2", "fail@2", "fail@2", "pending"])
    # b or (a and (1 |=> p)) is `a until b` (16.12.12).
    check("recursive weak until", "(prop 0 (por (weak (b 1)) (pand (weak (b 0))"
          " (novl true (rec 0)))))", ["10", "10", "01", "10", "00"],
          ["pass@2", "pass@2", "pass@2", "fail@4", "fail@4"])
    # An abort inside the recursion belongs to every instance: from 0, that
    # of the first ends the whole at 2.
    check("abort in a recursion", "(prop 0 (accept 1 (pand (weak (b 0)) (novl true (rec 0)))))",
          ["10", "10", "01", "00"], ["vacuous@2", "vacuous@2", "vacuous@2", "fail@3"])
    # The properties of two numbers, one inside the other: from 0, `always b`
    # begins at 1 and at 2, and b is missing at 3.
    check("two recursions", "(prop 0 (pand (prop 1 (pand (weak (b 1)) (novl true (rec 1))))"
          " (novl (b 0) (rec 0))))", ["11", "11", "01", "00"],
          ["fail@3", "fail@3", "fail@3", "fail@3"])


def disables():
    # 16.12 disable iff, F.5.3.1: the attempt from 0 failed at 1, before the
    # disable at 2; the one from 1 was undecided at 2; the one from 2 starts
    # in the disabled tick; the one from 3 is still waiting at the end.
    check("disable", "(weak (delay 1 1 (b 0) (b 1)))", ["11", "10", "11", "11"],
          ["fail@1", "disabled@2", "disabled@2", "pending"], disable="0010")
    # A disable at a start tick disables even an attempt that would pass there.
    check("disable at start", "(weak (b 0))", ["1", "1", "1"],
          ["pass@0", "disabled@1", "pass@2"], disable="010")
    # 16.14.8 ag): an attempt decided before the disable keeps its vacuity.
    check("disable after vacuous", "(ovl (b 0) (weak (b 1)))", ["00", "11"],
          ["vacuous@0", "disabled@1"], disable="01")
    # Cover sequence: a match ending at or after a disable is not reported,
    # one reported before it stays.
    check("cover disable", "(delay 1 1 (b 0) (b 1))", ["11", "11", "11", "11"],
          [(0, 1)], disable="0010")


def free_future():
    # The cut rule: ticks after the cut are free at each occurrence. Here
    # true ##1 ((first_match(a or ##1 true) ##1 true) intersect true[*3])
    # matches only if a is low one tick after the start. At the start tick
    # the oracle must keep the attempt pending, as a may still be low; with
    # Annex F's top letter (F.5.3.2), which satisfies every Boolean, a would
    # count as high and the attempt would already fail there.
    check("first_match with a free future",
          "(weak (delay 1 1 true (isect (delay 1 1 (first (or (b 0) (delay 1 1 true true))) true)"
          " (rep 3 3 true))))", ["0", "0", "0", "0", "1", "0"],
          ["pass@3", "pass@4", "pass@5", "fail@4", "pending", "pending"])
    # 16.9.8 nested: W = (first_match(a or ##1 true) ##1 true) or (##3 b)
    # from the tick after the start; first_match(W) intersect true[*4]
    # needs W's first end three ticks later, which only the ##3 b branch
    # gives. While a is unknown, the inner first_match has no certain end,
    # so the ##3 b end is still possible and the attempt pending; once a is
    # known, the first branch ends certainly two or three ticks after the
    # start and cuts the later end off: fail one tick after the start.
    check("nested first_match",
          "(weak (delay 1 1 true (isect (first (or (delay 1 1 (first (or (b 0) (delay 1 1 true true)))"
          " true) (delay 3 3 true (b 1)))) (rep 4 4 true))))", ["00", "10", "01", "11"],
          ["fail@1", "fail@2", "fail@3", "pending"])
    # An unbounded antecedent keeps the implication pending while it can
    # still end: a[+] ##1 b |-> c; from 0 the end at 2 fails c.
    check("unbounded antecedent", "(ovl (delay 1 1 (rep 1 $ (b 0)) (b 1)) (weak (b 2)))",
          ["100", "100", "010", "000"], ["fail@2", "fail@2", "vacuous@2", "vacuous@3"])


def local_variables():
    # 16.10, F.5.5, F.5.6.1: a pipeline of latency 2. Where valid holds, x
    # takes `in`, and two ticks later `out` must be x plus one. Each attempt
    # keeps its own x, so the overlapping attempts from 0 (x = 3) and 1
    # (x = 5) are judged apart: out is 4 at 2 (pass) and 7 at 3, not 6
    # (fail). From 4, x = 0 and out is 1 at 6. Without valid, the
    # antecedent has no match: vacuous at the start.
    tk = signals(8, valid="11001000", inp=[3, 5, 0, 0, 0, 0, 0, 0], out=[0, 0, 4, 7, 0, 0, 1, 0])
    check_locals("pipeline", "(ovl (delay 0 0 (b 0) (assign 1)) (weak (delay 2 2 true (b 2))))",
                 tk, ["pass@2", "fail@3", "vacuous@2", "vacuous@3", "pass@6", "vacuous@5",
                      "vacuous@6", "vacuous@7"],
                 predicates={0: sig(tk, "valid"), 2: lambda t, L, det: tk[t]["out"] == L[0] + 1},
                 items={1: lambda t, L, det: {0: tk[t]["inp"]}}, assigns={1: 0})
    # 16.10, F.3.4.3.3: the antecedent is a, then a tick with a low that
    # stores `in` in x; from the tick after it, the consequent waits through
    # ticks without b for a tick with b whose `out` equals x. From 0, x =
    # in[1] = 6 and the first b, at 4, has out 6: pass. From 3, x = in[4] =
    # 2 and the first b, at 6, has out 7: fail there, since the wait cannot
    # go past a b. Elsewhere a is low at the start.
    tk = signals(8, a="10010000", b="00001010", inp=[0, 6, 0, 0, 2, 0, 0, 0],
                 out=[0, 0, 0, 0, 6, 0, 7, 0])
    check_locals("consequent reads the antecedent's local",
                 "(novl (delay 1 1 (b 0) (delay 0 0 (b 1) (assign 5)))"
                 " (weak (delay 1 1 (rep 0 $ (b 2)) (b 3))))",
                 tk, ["pass@4", "vacuous@1", "vacuous@2", "fail@6", "vacuous@4", "vacuous@5",
                      "vacuous@6", "vacuous@7"],
                 predicates={0: sig(tk, "a"), 1: lambda t, L, det: not tk[t]["a"],
                             2: lambda t, L, det: not tk[t]["b"],
                             3: lambda t, L, det: tk[t]["b"] and tk[t]["out"] == L[0]},
                 items={5: lambda t, L, det: {0: tk[t]["inp"]}}, assigns={5: 0})
    # 16.10, F.4.3: an instance declares x with the initial value 0 (written
    # as a scope whose first tick assigns 0). Twice in a row, it waits for
    # the next a, adds that tick's data to x and calls f with x; then b
    # holds, and on the tick after, c holds with `out` equal to x. From 0:
    # a at 0 and 2 add 1 and 2, so x = 3 at 2; b at 3, c at 4 with out 3.
    # From 1 and 2: a at 2 and 5 add 2 and 4, x = 6; b at 6, c at 7 with
    # out 6. From 3 to 5 the second a never comes, but the first
    # iteration's call (x = 4 at 5) has already fired: a cover attempt has
    # no decision, so its calls are bounded only by the trace.
    tk = signals(8, a="10100100", b="00010010", c="00001001", data=[1, 0, 2, 0, 0, 4, 0, 0],
                 out=[0, 0, 0, 0, 3, 0, 0, 6])
    check_locals("accumulation in a repetition",
                 "(scope 0 0 (delay 0 0 (assign 5) (delay 1 1 (delay 1 1 (rep 2 2"
                 " (delay 0 0 (delay 0 0 (goto 1 1 0) (assign 6)) (call 8))) (b 1)) (b 3))))",
                 tk, [(0, 4), (1, 7), (2, 7)],
                 {0: [(0, 8, 1), (2, 8, 3)], 1: [(2, 8, 2), (5, 8, 6)], 2: [(2, 8, 2), (5, 8, 6)],
                  3: [(5, 8, 4)], 4: [(5, 8, 4)], 5: [(5, 8, 4)]},
                 predicates={0: sig(tk, "a"), 1: sig(tk, "b"),
                             3: lambda t, L, det: tk[t]["c"] and tk[t]["out"] == L[0]},
                 items={5: lambda t, L, det: {0: 0},
                        6: lambda t, L, det: {0: L[0] + tk[t]["data"]},
                        8: lambda t, L, det: L[0]},
                 assigns={5: 0, 6: 0})
    # 16.10: counting ticks of a. Where a rises, x = 1; each following tick
    # with a adds one; the match ends at the first tick without a, if x is
    # at most a limit. a rises at 1 and 6. From 1: a holds at 2 and 3 (x =
    # 3) and falls at 4, so the match ends at 4 with the limit 3. From 6: a
    # holds at 7 to 10 (x = 5) and falls at 11, a match only with the limit
    # 5. Ends with fewer increments fail, as a still holds on the next tick.
    tk = signals(12, a="011100111110")
    for limit, expected in ((3, [(1, 4)]), (5, [(1, 4), (6, 11)])):
        check_locals(f"counting, limit {limit}",
                     "(delay 1 1 (delay 1 1 (delay 0 0 (b 0) (assign 5))"
                     " (rep 0 $ (delay 0 0 (b 1) (assign 6)))) (b 2))", tk, expected,
                     predicates={0: lambda t, L, det: tk[t]["a"] and (t == 0 or not tk[t - 1]["a"]),
                                 1: sig(tk, "a"),
                                 2: lambda t, L, det, m=limit: not tk[t]["a"] and L[0] <= m},
                     items={5: lambda t, L, det: {0: 1}, 6: lambda t, L, det: {0: L[0] + 1}},
                     assigns={5: 0, 6: 0})
    # F.5.6.1: ((a, x = d1) or (b, x = d2)) |-> ##1 out == x. Each distinct
    # (end, context) pair of the antecedent starts a consequent. At 0 both
    # give x = 3, one pair, and out is 3. At 2 they give 4 and 5 and out is
    # 4: the x = 5 consequent fails. At 4 only b, x = 6. With #-#, one
    # holding consequent is enough (pass at 3), and no antecedent match
    # fails.
    tk = signals(6, a="101000", b="101010", d1=[3, 0, 4, 0, 0, 0], d2=[3, 0, 5, 0, 6, 0],
                 out=[0, 3, 0, 4, 0, 6])
    kwargs = {"predicates": {0: sig(tk, "a"), 1: sig(tk, "b"),
                             2: lambda t, L, det: tk[t]["out"] == L[0]},
              "items": {5: lambda t, L, det: {0: tk[t]["d1"]},
                        6: lambda t, L, det: {0: tk[t]["d2"]}},
              "assigns": {5: 0, 6: 0}}
    antecedent = "(or (delay 0 0 (b 0) (assign 5)) (delay 0 0 (b 1) (assign 6)))"
    check_locals("one consequent per antecedent context",
                 f"(ovl {antecedent} (weak (delay 1 1 true (b 2))))", tk,
                 ["pass@1", "vacuous@1", "fail@3", "vacuous@3", "pass@5", "vacuous@5"], **kwargs)
    check_locals("followed-by over antecedent contexts",
                 f"(fol {antecedent} (weak (delay 1 1 true (b 2))))", tk,
                 ["pass@1", "fail@1", "pass@3", "fail@3", "pass@5", "fail@5"], **kwargs)


def local_flow():
    # The calls here record the context that reaches them.
    tk = signals(4, a="1000", b="1010", data=[4, 9, 6, 0])
    items = {5: lambda t, L, det: {0: 100}, 6: lambda t, L, det: {0: tk[t]["data"]},
             7: lambda t, L, det: {1: tk[t]["data"]}, 8: context,
             9: lambda t, L, det: {0: 10 * tk[t]["data"]}}
    kwargs = {"predicates": {0: sig(tk, "a"), 1: sig(tk, "b")}, "items": items,
              "assigns": {5: 0, 6: 0, 7: 1, 9: 0}}
    # 16.10 b), F.5.4: x (0) is assigned before the `or` and flows out of
    # both operands; y (1) is assigned only in the b branch and does not.
    # From 0 both branches match: x = 4 from a, x = 100 kept by b, two
    # contexts and two calls at 1. From 2 only b: x = 100.
    check_locals("or: a local assigned in one branch does not flow",
                 "(delay 1 1 (delay 0 0 (assign 5) (or (delay 0 0 (b 0) (assign 6))"
                 " (delay 0 0 (b 1) (assign 7)))) (call 8))", tk, [(0, 1), (2, 3)],
                 {0: [(1, 8, ((0, 100),)), (1, 8, ((0, 4),))], 2: [(3, 8, ((0, 100),))]},
                 **kwargs)
    # 16.10 b), F.5.4: with nothing assigned before, x from a and y from b
    # both stay inside the `or`: both threads reach the call with the empty
    # context, one call (16.11 fires once per distinct context).
    check_locals("or: nothing flows",
                 "(delay 1 1 (or (delay 0 0 (b 0) (assign 6)) (delay 0 0 (b 1) (assign 7)))"
                 " (call 8))", tk, [(0, 1), (2, 3)], {0: [(1, 8, ())], 2: [(3, 8, ())]}, **kwargs)
    # 16.10 c): x assigned in both branches flows, each thread with its own
    # value: 4 and 40 from 0, 60 from 2.
    check_locals("or: a local assigned in both branches flows",
                 "(delay 1 1 (or (delay 0 0 (b 0) (assign 6)) (delay 0 0 (b 1) (assign 9)))"
                 " (call 8))", tk, [(0, 1), (2, 3)],
                 {0: [(1, 8, ((0, 4),)), (1, 8, ((0, 40),))], 2: [(3, 8, ((0, 60),))]},
                 **kwargs)
    # F.3.4.2.1, F.5.4: (a, x = 7) ##1 (b, y = data, g())[*0:1] ##1 (1, f()).
    # S[*0:1] is S[*0] or S, so y, assigned only inside, does not flow out,
    # while x, assigned before, does. Inside the iteration g sees y = 9; f
    # fires after the empty iteration (at 1) and after the full one (at 2),
    # both times with x alone.
    tk = signals(4, a="1000", b="0100", data=[0, 9, 0, 0])
    check_locals("a local assigned only inside S[*0:1] does not flow",
                 "(delay 1 1 (delay 0 0 (b 0) (assign 5)) (delay 1 1 (rep 0 1"
                 " (delay 0 0 (delay 0 0 (b 1) (assign 6)) (call 9))) (call 8)))", tk,
                 [(0, 1), (0, 2)],
                 {0: [(1, 8, ((0, 7),)), (1, 9, ((0, 7), (1, 9))), (2, 8, ((0, 7),))]},
                 predicates={0: sig(tk, "a"), 1: sig(tk, "b")},
                 items={5: lambda t, L, det: {0: 7}, 6: lambda t, L, det: {1: tk[t]["data"]},
                        8: context, 9: context},
                 assigns={5: 0, 6: 1})
    # 16.10 d), F.5.4: (a, x = d, y = d + 1) and (b ##1 (1, x = 10 d)). x is
    # sampled in both operands, so it is blocked; y comes only from the left
    # and flows with its value 3. The `and` ends at 1, the call at 2.
    tk = signals(4, a="1001", b="1000", data=[2, 3, 0, 0])
    kwargs = {"predicates": {0: sig(tk, "a"), 1: sig(tk, "b")},
              "items": {5: lambda t, L, det: {0: tk[t]["data"]},
                        6: lambda t, L, det: {1: tk[t]["data"] + 1},
                        7: lambda t, L, det: {0: 10 * tk[t]["data"]}, 8: context},
              "assigns": {5: 0, 6: 1, 7: 0}}
    check_locals("and: a local assigned in both operands is blocked",
                 "(delay 1 1 (and (delay 0 0 (delay 0 0 (b 0) (assign 5)) (assign 6))"
                 " (delay 1 1 (b 1) (assign 7))) (call 8))", tk, [(0, 2)],
                 {0: [(2, 8, ((1, 3),))]}, **kwargs)
    # 16.10 d), F.5.5: the same with intersect of two two-tick operands;
    # both assign at 1, y = 4 flows and x is blocked.
    check_locals("intersect: a local assigned in both operands is blocked",
                 "(delay 1 1 (isect (delay 1 1 (b 0) (delay 0 0 (assign 5) (assign 6)))"
                 " (delay 1 1 (b 1) (assign 7))) (call 8))", tk, [(0, 2)],
                 {0: [(2, 8, ((1, 4),))]}, **kwargs)
    # 16.10, F.5.5 (t v; R): an instance that declares its own local 0. The
    # caller's x = 7 is hidden inside (call 10 sees no local), the instance
    # assigns its own (call 9 sees 5), and after it the caller's 7 is back
    # (call 8).
    tk = signals(2, a="10", data=[5, 0])
    kwargs = {"predicates": {0: sig(tk, "a")},
              "items": {5: lambda t, L, det: {0: 7}, 6: lambda t, L, det: {0: tk[t]["data"]},
                        8: context, 9: context, 10: context},
              "assigns": {5: 0, 6: 0}}
    check_locals("scope hides the caller's local",
                 "(delay 1 1 (delay 0 0 (assign 5) (scope 0 0 (delay 0 0 (delay 0 0"
                 " (delay 0 0 (b 0) (call 10)) (assign 6)) (call 9)))) (call 8))", tk, [(0, 1)],
                 {0: [(0, 9, ((0, 5),)), (0, 10, ()), (1, 8, ((0, 7),))]}, **kwargs)
    # 16.10: a local of the instance is not visible after it: unassigned
    # before, absent after.
    check_locals("scope: the instance's local does not flow out",
                 "(delay 1 1 (scope 0 0 (delay 0 0 (b 0) (assign 6))) (call 8))", tk, [(0, 1)],
                 {0: [(1, 8, ())]}, **kwargs)
    # 16.10 sub_seq2(lv): a local of the caller passed to the instance as an
    # untyped argument is the caller's own (no scope) and keeps the value
    # assigned inside.
    check_locals("a caller's local assigned in an instance flows out",
                 "(delay 1 1 (delay 0 0 (b 0) (assign 6)) (call 8))", tk, [(0, 1)],
                 {0: [(1, 8, ((0, 5),))]}, **kwargs)


def sequence_methods():
    # 16.13.6, F.6.1: detector 0 is a ##1 b. Its attempts from 0, 1 and 3
    # end at 1, 2 and 4, so triggered holds there; matched is triggered one
    # tick later (one clock): 2 and 3 (5 is past the trace).
    tk = signals(5, a="11010", b="01101")
    det_kwargs = {"predicates": {0: sig(tk, "a"), 1: sig(tk, "b"),
                                 2: lambda t, L, det: det.triggered(0, t),
                                 3: lambda t, L, det: det.matched(0, t)}}
    check_locals("triggered", "(detect (delay 1 1 (b 0) (b 1)) (b 2))", tk,
                 [(1, 1), (2, 2), (4, 4)], **det_kwargs)
    check_locals("matched", "(detect (delay 1 1 (b 0) (b 1)) (b 3))", tk,
                 [(2, 2), (3, 3)], **det_kwargs)
    # 16.13.6: an empty match does not trigger: a[*0:1] triggers only where
    # a holds.
    short = signals(3, a="101")
    check_locals("triggered ignores empty matches", "(detect (rep 0 1 (b 0)) (b 2))", short,
                 [(0, 0), (2, 2)],
                 predicates={0: sig(short, "a"), 2: lambda t, L, det: det.triggered(0, t)})
    # Detectors are numbered from the outside in: 0 is a ##1 b, 1 is a.
    # triggered(0) and not triggered(1) holds at 2 and 4. The disable at 1
    # disables the attempt from 1 only: detector 0's attempt from 1 still
    # ends at 2.
    check_locals("two detectors and a disable",
                 "(detect (delay 1 1 (b 0) (b 1)) (detect (b 0) (weak (b 2))))", tk,
                 ["fail@0", "disabled@1", "pass@2", "fail@3", "pass@4"], disable="01000",
                 predicates={0: sig(tk, "a"), 1: sig(tk, "b"),
                             2: lambda t, L, det: det.triggered(0, t) and not det.triggered(1, t)})
    # 16.13.6 (e2 of the clause, in short): detector 1 is c ##1
    # triggered(0). c at 0 and 3 with detector 0 ending at 1 and 4.
    tk = signals(5, a="11010", b="01101", c="10010")
    check_locals("a detector reads another",
                 "(detect (delay 1 1 (b 0) (b 1)) (detect (delay 1 1 (b 2) (b 3)) (b 4)))", tk,
                 [(1, 1), (4, 4)],
                 predicates={0: sig(tk, "a"), 1: sig(tk, "b"), 2: sig(tk, "c"),
                             3: lambda t, L, det: det.triggered(0, t),
                             4: lambda t, L, det: det.triggered(1, t)})


def subroutine_calls():
    tk = signals(6, a="100000", b="011100", c="001000")
    tick = {8: lambda t, L, det: t}
    kwargs = {"predicates": {0: sig(tk, "a"), 1: sig(tk, "b"), 2: sig(tk, "c")}, "items": tick}
    calls_after_a = "(delay 1 3 (b 0) (delay 0 0 (b 1) (call 8)))"
    # 16.11: a ##[1:3] (b, f()) as an antecedent fires f at every end
    # point, 1, 2 and 3; the implication is decided at 3, when no end can
    # come later.
    check_locals("calls at every end point", f"(ovl {calls_after_a} (weak true))", tk,
                 ["pass@3", "vacuous@1", "vacuous@2", "vacuous@3", "vacuous@4", "vacuous@5"],
                 {0: [(1, 8, 1), (2, 8, 2), (3, 8, 3)]}, **kwargs)
    # The same sequence as a property is decided at its first match, 1;
    # the threads that reach the call at 2 and 3 come after that.
    check_locals("calls stop at the decision", f"(weak {calls_after_a})", tk,
                 ["pass@1", "fail@1", "fail@2", "fail@3", "fail@4", "fail@5"],
                 {0: [(1, 8, 1)]}, **kwargs)
    # F.5.6.1 disable iff: the attempt from 0 is disabled at 2, so its
    # letters stop at 1 and only the call at 1 fires.
    check_locals("calls stop before a disable", f"(ovl {calls_after_a} (weak true))", tk,
                 ["disabled@2", "vacuous@1", "disabled@2", "vacuous@3", "vacuous@4",
                  "vacuous@5"], {0: [(1, 8, 1)]}, disable="001000", **kwargs)
    # F.5.6.1 accept_on: c at 2 aborts the undecided operand, which sees
    # only the ticks before 2 (16.14.8 ad): vacuous).
    check_locals("calls stop before an abort", f"(accept 2 (ovl {calls_after_a} (weak true)))",
                 tk, ["vacuous@2", "vacuous@1", "vacuous@2", "vacuous@3", "vacuous@4",
                      "vacuous@5"], {0: [(1, 8, 1)]}, **kwargs)
    # 16.12.7: a ##[1:2] (b, f()) |-> c. The end at 1 starts c at 1, which
    # fails and decides the implication at 1: the thread that reaches the
    # call at 2 is past it. With c at 1 and 2, both calls fire.
    tk = signals(4, a="1000", b="0110", c="0010")
    calls_after_a = "(delay 1 2 (b 0) (delay 0 0 (b 1) (call 8)))"
    check_locals("antecedent calls stop when the implication fails",
                 f"(ovl {calls_after_a} (weak (b 2)))", tk,
                 ["fail@1", "vacuous@1", "vacuous@2", "vacuous@3"], {0: [(1, 8, 1)]},
                 predicates={0: sig(tk, "a"), 1: sig(tk, "b"), 2: sig(tk, "c")}, items=tick)
    tk = signals(4, a="1000", b="0110", c="0110")
    check_locals("antecedent calls while the implication holds",
                 f"(ovl {calls_after_a} (weak (b 2)))", tk,
                 ["pass@2", "vacuous@1", "vacuous@2", "vacuous@3"], {0: [(1, 8, 1), (2, 8, 2)]},
                 predicates={0: sig(tk, "a"), 1: sig(tk, "b"), 2: sig(tk, "c")}, items=tick)
    # 16.12.4: c or (a ##1 (b, f()) ##2 d). From 0, c decides the `or` at 0
    # and the right side's call at 1 never fires. From 1, the right side
    # reaches the call at 2 and fails at 4 (no d).
    tk = signals(5, a="11000", b="01100", c="10000", d="00010")
    check_locals("calls stop when a parent is decided",
                 "(por (weak (b 2)) (weak (delay 2 2 (delay 1 1 (b 0) (delay 0 0 (b 1) (call 8)))"
                 " (b 3))))", tk, ["pass@0", "fail@4", "fail@2", "fail@3", "fail@4"],
                 {1: [(2, 8, 2)]},
                 predicates={0: sig(tk, "a"), 1: sig(tk, "b"), 2: sig(tk, "c"), 3: sig(tk, "d")},
                 items=tick)
    # 16.12.11: always [0:2] (a, f()). Each tick of the range starts an
    # operand, which calls f where a holds. From 0 and 1, a fails at 2 after
    # the calls at 0 and 1. From 2, the always fails at once, so its
    # operands at 3 and 4 never start (no call at 3). From 3, tick 3 calls
    # and the attempt stays pending.
    tk = signals(4, a="1101")
    check_locals("calls of always operands", "(always 0 2 (weak (delay 0 0 (b 0) (call 8))))", tk,
                 ["fail@2", "fail@2", "fail@2", "pending"],
                 {0: [(0, 8, 0), (1, 8, 1)], 1: [(1, 8, 1)], 3: [(3, 8, 3)]},
                 predicates={0: sig(tk, "a")}, items=tick)
    # 16.11, F.5.6.1: ((a, x = d1) or (b, x = d2)) |-> ##1 (1, f(x)). From 0
    # the two contexts (3 and 5) each fire; from 1 they are equal (4) and
    # fire once. A record that ignores x still fires once per context.
    tk = signals(4, a="1100", b="1100", d1=[3, 4, 0, 0], d2=[5, 4, 0, 0])
    kwargs = {"predicates": {0: sig(tk, "a"), 1: sig(tk, "b")},
              "items": {5: lambda t, L, det: {0: tk[t]["d1"]},
                        6: lambda t, L, det: {0: tk[t]["d2"]},
                        8: lambda t, L, det: L[0], 9: lambda t, L, det: "f"},
              "assigns": {5: 0, 6: 0}}
    antecedent = "(or (delay 0 0 (b 0) (assign 5)) (delay 0 0 (b 1) (assign 6)))"
    check_locals("calls per context", f"(ovl {antecedent} (weak (delay 1 1 true (call 8))))", tk,
                 ["pass@1", "pass@2", "vacuous@2", "vacuous@3"],
                 {0: [(1, 8, 3), (1, 8, 5)], 1: [(2, 8, 4)]}, **kwargs)
    check_locals("equal records of two contexts",
                 f"(ovl {antecedent} (weak (delay 1 1 true (call 9))))", tk,
                 ["pass@1", "pass@2", "vacuous@2", "vacuous@3"],
                 {0: [(1, 9, "f"), (1, 9, "f")], 1: [(2, 9, "f")]}, **kwargs)
    # 16.12.6: only the branch that the condition picks runs.
    tk = signals(2, a="10", b="11")
    check_locals("calls of the chosen branch",
                 "(ifelse 0 (weak (delay 0 0 (b 1) (call 8))) (weak (delay 0 0 (b 1) (call 9))))",
                 tk, ["pass@0", "pass@1"], {0: [(0, 8, 0)], 1: [(1, 9, 1)]},
                 predicates={0: sig(tk, "a"), 1: sig(tk, "b")},
                 items={8: lambda t, L, det: t, 9: lambda t, L, det: t})
    # Cover sequence (a, f()) ##1 b: the call fires whenever a holds, with
    # or without a match; the disable at 3 stops the attempt from 3.
    tk = signals(4, a="1101", b="0010")
    check_locals("cover sequence calls", "(delay 1 1 (delay 0 0 (b 0) (call 8)) (b 1))", tk,
                 [(1, 2)], {0: [(0, 8, 0)], 1: [(1, 8, 1)]}, disable="0001",
                 predicates={0: sig(tk, "a"), 1: sig(tk, "b")}, items=tick)


def errors():
    for program in ("(b)", "(frob 1)", "(weak (not (weak (b 0))))", "(ovl (b 0) (b 1))",
                    "(rep 3 1 (b 0))", "(salways 0 $ (weak (b 0)))", "(b 0) (b 1)", "(b 0",
                    "(assign)", "(scope 2 1 (b 0))", "(weak (detect (b 0) (b 1)))",
                    "(detect (weak (b 0)) (b 1))",
                    "(pand (detect (b 0) (weak (b 1))) (weak (b 0)))",
                    "(novl (b 0) (rec 0))", "(prop 0 (novl (b 0) (rec 1)))",
                    "(prop 0 (novl (b 0) (prop 0 (weak (b 0)))))"):
        try:
            sva_oracle.parse(program)
        except sva_oracle.ProgramError:
            continue
        failures.append(f"parse accepted {program!r}")
    tk = signals(3, a="101")
    a = sig(tk, "a")
    bad = [
        # (assign K) needs its locals (F.5.4 is static) and a callable.
        ("(delay 0 0 (b 0) (assign 5))", {"predicates": {0: a},
                                          "items": {5: lambda t, L, d: {0: 1}}}),
        ("(delay 0 0 (b 0) (assign 5))", {"predicates": {0: a}, "assigns": {5: 0}}),
        ("(delay 0 0 (b 0) (call 8))", {"predicates": {0: a}}),
        # An assignment must give exactly its locals.
        ("(delay 0 0 (b 0) (assign 5))", {"predicates": {0: a}, "assigns": {5: 0},
                                          "items": {5: lambda t, L, d: {1: 1}}}),
        # 16.13.6: no circular dependency through triggered; no future reads.
        ("(detect (b 0) (b 1))", {"predicates": {0: lambda t, L, d: d.triggered(0, t),
                                                 1: lambda t, L, d: d.triggered(0, t)}}),
        ("(detect (b 0) (b 1))", {"predicates": {0: a, 1: lambda t, L, d: d.triggered(0, t + 1)}}),
        ("(detect (b 0) (b 1))", {"predicates": {0: a, 1: lambda t, L, d: d.triggered(1, t)}}),
    ]
    for program, kwargs in bad:
        try:
            sva_oracle.evaluate(program, tk, **kwargs)
        except sva_oracle.ProgramError:
            continue
        failures.append(f"evaluate accepted {program!r} with {sorted(kwargs)}")


def command_line():
    cases = [{"program": "(weak (b 0))", "trace": [[1], [0]], "disable": None},
             {"program": "(b 0)", "trace": [[1], [0]], "disable": [0, 0]}]
    tool = Path(sva_oracle.__file__)
    p = subprocess.run([sys.executable, str(tool)], input=json.dumps(cases),
                       capture_output=True, text=True, check=False)
    want = [[{"start": 0, "outcome": "pass", "tick": 0}, {"start": 1, "outcome": "fail", "tick": 1}],
            [{"start": 0, "outcome": "match", "tick": 0}]]
    if p.returncode != 0 or json.loads(p.stdout) != want:
        failures.append(f"command line: exit {p.returncode}\n{p.stdout}{p.stderr}")
    p = subprocess.run([sys.executable, str(tool)], input='[{"program": "(b", "trace": []}]',
                       capture_output=True, text=True, check=False)
    if p.returncode != 2:
        failures.append(f"command line: a bad program gave exit {p.returncode}")


def _random_sequence(rng, depth, local=False):
    if depth == 0 or rng.random() < 0.3:
        if local:
            return rng.choice([f"(b {rng.randrange(4)})", "true", f"(call {rng.choice([20, 21])})"])
        return rng.choice([f"(b {rng.randrange(3)})", "true"])
    ops = ["delay", "rep", "goto", "ncons", "and", "or", "isect", "within", "thru", "first"]
    op = rng.choice(ops + ["assign", "assign", "scope"] if local else ops)
    lo = rng.randrange(3)
    hi = rng.choice([str(lo), str(lo + 1), str(lo + 2), "$"])
    sub = lambda: _random_sequence(rng, depth - 1, local)  # noqa: E731
    if op == "assign":
        return f"(delay 0 0 {sub()} (assign {rng.choice([10, 11, 12])}))"
    if op == "scope":
        return f"(scope {lo} {lo + rng.randrange(2)} {sub()})"
    if op == "delay":
        return f"(delay {lo} {hi} {sub()} {sub()})"
    if op == "rep":
        return f"(rep {lo} {hi} {sub()})"
    if op in ("goto", "ncons"):
        return f"({op} {lo} {hi} {rng.randrange(3)})"
    if op == "thru":
        return f"(thru {rng.randrange(3)} {sub()})"
    if op == "first":
        return f"(first {sub()})"
    return f"({op} {sub()} {sub()})"


def _random_property(rng, depth, local=False):
    seq = lambda: _random_sequence(rng, 2, local)  # noqa: E731
    if depth == 0 or rng.random() < 0.25:
        return f"({rng.choice(['weak', 'strong'])} {seq()})"
    sub = lambda: _random_property(rng, depth - 1, local)  # noqa: E731
    op = rng.choice(["not", "pand", "por", "implies", "iff", "ovl", "novl", "fol", "nfol", "if",
                     "ifelse", "next", "snext", "always", "salways", "event", "sevent", "until",
                     "suntil", "untilw", "suntilw", "accept", "reject"])
    k, lo = rng.randrange(3), rng.randrange(3)
    if op == "not":
        return f"(not {sub()})"
    if op in ("ovl", "novl", "fol", "nfol"):
        return f"({op} {seq()} {sub()})"
    if op in ("if", "accept", "reject"):
        return f"({op} {k} {sub()})"
    if op == "ifelse":
        return f"(ifelse {k} {sub()} {sub()})"
    if op in ("next", "snext"):
        return f"({op} {lo} {sub()})"
    if op in ("always", "sevent"):
        return f"({op} {lo} {rng.choice([str(lo + 1), '$'])} {sub()})"
    if op in ("salways", "event"):
        return f"({op} {lo} {lo + rng.randrange(3)} {sub()})"
    return f"({op} {sub()} {sub()})"


def sweep():
    """Agreement of the evaluation with its checked variant on generated programs.

    The programs without locals also go through the oracle's path for
    locals, with the predicates as callables, which must give the same
    outcomes and no calls.
    """
    rng = random.Random(20261205)
    for n in range(120):
        program = _random_property(rng, 2) if n % 3 else _random_sequence(rng, 3)
        rows = ["".join(rng.choice("01") for _ in range(3)) for _ in range(10)]
        disable = "".join("1" if rng.random() < 0.1 else "0" for _ in rows)
        a = sva_oracle._evaluate(program, trace(rows), flags(disable))
        b = sva_oracle._evaluate(program, trace(rows), flags(disable),
                                 horizon_scale=2, shortcut=False, check=True)
        if a != b:
            failures.append(f"sweep {n}: {program} {rows} {disable}: checked evaluation differs")
        c = sva_oracle._evaluate(program, trace(rows), flags(disable), check=True,
                                 predicates=as_callables(trace(rows)))
        if without_calls(c) != a or any(r["calls"] for r in c):
            failures.append(f"sweep {n}: {program} {rows} {disable}: "
                            "the evaluation with callables differs")


def local_sweep():
    """The same agreement on generated programs with locals and calls.

    Items 10 to 12 assign locals 0 to 2 (10 accumulates), predicate 3 reads
    locals 0 and 2, and calls 20 and 21 record their context.
    """
    rng = random.Random(20261206)
    items = {10: lambda t, L, det: {0: (t + L.get(0, 0)) % 3},
             11: lambda t, L, det: {1: t % 2},
             12: lambda t, L, det: {2: (L.get(1, 0) + 1) % 3},
             20: context, 21: lambda t, L, det: (t, len(L))}
    assigns = {10: 0, 11: 1, 12: 2}
    for n in range(90):
        program = _random_property(rng, 2, True) if n % 3 else _random_sequence(rng, 3, True)
        rows = trace(["".join(rng.choice("01") for _ in range(3)) for _ in range(10)])
        disable = "".join("1" if rng.random() < 0.1 else "0" for _ in rows)
        predicates = as_callables(rows)
        predicates[3] = lambda t, L, det: (L.get(0, 0) + L.get(2, 0) + t) % 2 == 0
        kwargs = {"predicates": predicates, "items": items, "assigns": assigns}
        a = sva_oracle._evaluate(program, rows, flags(disable), **kwargs)
        b = sva_oracle._evaluate(program, rows, flags(disable), horizon_scale=2, shortcut=False,
                                 check=True, **kwargs)
        if a != b:
            failures.append(f"local sweep {n}: {program} {disable}: checked evaluation differs")


def main():
    sequences()
    empty_matches()
    properties()
    temporal()
    aborts()
    asynchronous_aborts()
    recursion()
    disables()
    free_future()
    local_variables()
    local_flow()
    sequence_methods()
    subroutine_calls()
    errors()
    command_line()
    sweep()
    local_sweep()
    if failures:
        print("\n".join(failures))
        print(f"sva_oracle: {len(failures)} failure(s)")
        return 1
    print("sva_oracle: hand-worked cases, parse errors, command line and sweeps agree")
    return 0


if __name__ == "__main__":
    sys.exit(main())
