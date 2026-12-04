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
oracle's reuse of decided values and with its internal checks on, and must
give the same answer, and a fixed-seed sweep of generated programs checks
the same agreement.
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


def check(name, program, rows, expected, disable=None):
    try:
        got = show(sva_oracle.evaluate(program, trace(rows), flags(disable)))
        again = show(sva_oracle._evaluate(program, trace(rows), flags(disable),
                                          horizon_scale=2, shortcut=False, check=True))
    except Exception as err:  # noqa: BLE001 - report and go on
        failures.append(f"{name}: {program}: raised {err!r}")
        return
    if got != list(expected):
        failures.append(f"{name}: {program}\n  expected {list(expected)}\n  got      {got}")
    if again != got:
        failures.append(f"{name}: {program}: the checked evaluation differs\n  {again}\n  {got}")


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


def errors():
    for program in ("(b)", "(frob 1)", "(weak (not (weak (b 0))))", "(ovl (b 0) (b 1))",
                    "(rep 3 1 (b 0))", "(salways 0 $ (weak (b 0)))", "(b 0) (b 1)", "(b 0"):
        try:
            sva_oracle.parse(program)
        except sva_oracle.ProgramError:
            continue
        failures.append(f"parse accepted {program!r}")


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


def _random_sequence(rng, depth):
    if depth == 0 or rng.random() < 0.3:
        return rng.choice([f"(b {rng.randrange(3)})", "true"])
    op = rng.choice(["delay", "rep", "goto", "ncons", "and", "or", "isect", "within", "thru",
                     "first"])
    lo = rng.randrange(3)
    hi = rng.choice([str(lo), str(lo + 1), str(lo + 2), "$"])
    sub = lambda: _random_sequence(rng, depth - 1)  # noqa: E731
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


def _random_property(rng, depth):
    seq = lambda: _random_sequence(rng, 2)  # noqa: E731
    if depth == 0 or rng.random() < 0.25:
        return f"({rng.choice(['weak', 'strong'])} {seq()})"
    sub = lambda: _random_property(rng, depth - 1)  # noqa: E731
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
    """Agreement of the evaluation with its checked variant on generated programs."""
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


def main():
    sequences()
    empty_matches()
    properties()
    temporal()
    aborts()
    disables()
    free_future()
    errors()
    command_line()
    sweep()
    if failures:
        print("\n".join(failures))
        print(f"sva_oracle: {len(failures)} failure(s)")
        return 1
    print("sva_oracle: hand-worked cases, parse errors, command line and sweep agree")
    return 0


if __name__ == "__main__":
    sys.exit(main())
