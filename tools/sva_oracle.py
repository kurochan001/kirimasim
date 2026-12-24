#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Reference oracle for SystemVerilog concurrent assertions.

The P5.4 operator matrix checks the simulator's assertion engine against this
oracle. The oracle is written from IEEE 1800-2023 (16.9, 16.12, 16.14.8 and
Annex F) by another method than the engine, and shares no code with it:

- A sequence's matches are sets of end ticks, computed by recursion over the
  sequence and the trace (dynamic programming), following the tight
  satisfaction of F.5.2 and the derived forms of F.3.4.2. Goto and
  nonconsecutive repetition count the occurrences of their predicate
  (16.9.2). An end tick s-1 for an attempt that starts at s is an empty
  match (16.9.2.1).
- A property's value is three-valued, V(P, i, T) in {True, False, None},
  computed by recursion over (property, start tick i, cut tick T): only the
  sampled values of ticks up to T are known. True means that P holds whatever
  follows T, False that it fails whatever follows T, None that it is pending.
  These are the "holds strongly" and "fails" of F.5.3.2.
- An attempt is decided at the first cut T at which its value is not None.
  Its vacuity is judged at that cut with the rules of 16.14.8.

When a sequence may still end after a cut T, every predicate at every tick
after T is free: at each occurrence it may hold or not, independently. Match
sets are then computed in Kleene logic: each end tick is certain ("yes"),
possible ("may") or impossible. A sequence can still end after T if its
"may" set has an end after T. The "yes" set is needed only by first_match,
which drops the later ends of its operand once an earlier end is certain.

Program grammar (S-expressions; K is a predicate index, a column of the
trace; M and N are non-negative integers; an upper bound N may be `$`):

  sequences   (b K)  true  (delay M N S1 S2)  (rep M N S)  (goto M N K)
              (ncons M N K)  (and S1 S2)  (or S1 S2)  (isect S1 S2)
              (within S1 S2)  (thru K S)  (first S)  (assign K)  (call K)
              (scope M N S)  (wait K1 K2)
  properties  (weak S)  (strong S)  (not P)  (pand P Q)  (por P Q)
              (implies P Q)  (iff P Q)  (ovl S P)  (novl S P)  (fol S P)
              (nfol S P)  (if K P)  (ifelse K P Q)  (next N P)  (snext N P)
              (always M N P)  (salways M N P)  (event M N P)
              (sevent M N P)  (until P Q)  (suntil P Q)  (untilw P Q)
              (suntilw P Q)  (accept K P)  (reject K P)  (prop N P)  (rec N)
  top level   (detect S X)

`(delay M N S1 S2)` is S1 ##[M:N] S2 and a leading delay is written with
`true` as S1; `(rep M N S)` is S[*M:N]; `(goto M N K)` and `(ncons M N K)`
are the goto and nonconsecutive repetitions of predicate K; `(isect ...)` is
intersect, `(within S1 S2)` is S1 within S2, `(thru K S)` is K throughout S
and `(first S)` is first_match. `(wait K1 K2)` is K1[*0:$] ##1 K2, which
rewrite_clocks() makes for a Boolean on a clock. `ovl`, `novl`, `fol` and `nfol` are |->,
|=>, #-# and #=#; `next`/`snext` are nexttime[N]/s_nexttime[N]; `always`,
`salways`, `event` and `sevent` are always, s_always, eventually and
s_eventually over [M:N]; `untilw` is until_with; `accept`/`reject` are
sync_accept_on/sync_reject_on. `(prop N P)` is P, and `(rec N)` inside it is
the same property again, a recursive instance (16.12.17). F.7 defines it by
unfolding: since a recursive instance begins at a later tick than its
property, an unfolding to the length of the trace has the meaning of the
whole, and the evaluator unfolds as it goes. A program whose root is a
sequence is the cover-sequence form.

Local variables, subroutine calls and sequence methods (16.10, 16.11,
16.13.6; F.5.4 to F.5.6, F.6.1). These words come after the front end's
rewriting of declaration assignments (F.4.3) and named instances:

- `(assign K)` is the one-tick sequence (1, v = e) of F.5.5: it matches any
  tick and its output context is its input context updated by item K.
  `(call K)` matches any tick, keeps the context and records a call of item
  K (16.11). An item index K lives in the same space as predicate indices.
  An attached list (R, v = e, f(x)) is written
  (delay 0 0 (delay 0 0 R (assign K1)) (call K2)), that is R ##0 (1, v = e)
  ##0 (1, f(x)) (F.3.4.2.4).
- `(scope M N S)` is S inside an instance that declares the locals M to N:
  for each of them, (t v; S) of F.5.4 and F.5.5. The locals are removed
  from the context entering S, and at each end of S their outer values come
  back (or they are absent again if they were absent).
- `(detect S X)` declares a detector sequence S and goes on with X, which is
  a property, a sequence or another detect. Detectors are numbered 0, 1, ...
  from the outside in. Detector d starts an attempt at every tick of the
  trace with an empty context and ignores `disable`; triggered(d, t) holds
  if some attempt that started at or before t has a nonempty match that
  ends at t (16.13.6: empty matches do not count), and matched(d, t) is
  triggered(d, t-1), false at tick 0 (F.6.1 with one clock for both
  sequences). Predicates read them (see evaluate()).

With these, a match of a sequence is a pair (end tick, output context), a
context being a mapping from local indices to values, compared by value. A
sequence started at tick s with input context L0 has the pairs of the tight
satisfaction of F.5.5. The sets sample, block and flow of F.5.4 are worked
out from the program text over the same derived forms of F.3.4 as the end
ticks: `or` keeps only the locals that flow out of both operands;
intersect joins its operands' contexts on the sets D' and D'' of F.5.5, and
`and`, within and throughout do the same through their derived forms;
delays and the repetitions pass contexts along their derived
concatenations; first_match keeps the contexts of the matches it keeps. A
property gives its context unchanged to its operands, and the consequent of
|->, |=>, #-# and #=# starts once for each distinct pair (end tick, context)
of an antecedent match (F.5.6.1). Vacuity follows the same rules as without
locals (F.5.6.3). At a cut T, the matches that end by T are the trace's
own; after T every predicate occurrence is free as before and an assignment
leaves its locals unknown, which changes no end tick after T.

Calls (16.11). For an attempt that starts at tick i, item K of a `call`
fires at tick t with context L when both of these hold:

  a) a thread reaches the call at t with L: the part of its enclosing
     top-level sequence up to the call, with the call's own tick t, is
     tightly satisfied from that sequence's start tick and input context.
     The top-level sequences are the sequence of `weak`/`strong` and the
     antecedent of `ovl`, `novl`, `fol` and `nfol`, each started where and
     with the context with which the property semantics start it (a
     consequent once per antecedent pair).
  b) t is not after the decision tick of any property instance that
     encloses that sequence, the attempt and the sequence property
     included. The decision tick of an instance is the first cut at which
     its value is not None; an instance undecided within the trace sets no
     bound. Two choices follow the letter of F.5.6.1, where an abort or a
     disable at tick j hands the operand only the ticks before j: in an
     attempt disabled at tick j and in the operand of `accept`/`reject`
     whose abort condition holds at tick j (before the operand was
     decided), only ticks before j count.

Each distinct (K, t, L) fires once per attempt, so two contexts at the same
tick make two calls. The operands of `if`/`ifelse` start only on the branch
that the condition picks (16.12.6), and the operands of always, eventually
and the until forms start at every tick of their range that is not after
their parent's decision tick.

Limits of the call rule: whether a thread can still lead to a match
(beyond a) and b)) is not modelled. Inside intersect, `and`, within,
throughout and first_match, the oracle applies a) to the operand that holds
the call alone, which gives every call that an engine that prunes threads
can make and possibly more: calls there are outside the rule. Calls inside
detector sequences are not reported, and locals passed to a detector do not
flow back out through triggered (16.10, F.6.1): a detector's context starts
empty.

Usage as a command: a JSON array of cases
  {"program": str, "trace": [[0/1, ...], ...], "disable": [0/1, ...] | null}
on standard input gives a JSON array of results (see evaluate()) on standard
output. Callables cannot come through JSON, so programs with `assign` or
`call` need the Python interface.
"""

import json
import sys
from types import MappingProxyType

# Argument kinds: k predicate index, i item index, n non-negative integer, u
# non-negative integer or `$`, s sequence, p property, x the rest of a
# program (a property, a sequence or a detect).
SEQUENCE_OPS = {
    "b": "k", "true": "", "delay": "nuss", "rep": "nus", "goto": "nuk",
    "ncons": "nuk", "and": "ss", "or": "ss", "isect": "ss", "within": "ss",
    "thru": "ks", "first": "s", "assign": "i", "call": "i", "scope": "nns",
    "wait": "kk",
}
PROPERTY_OPS = {
    "weak": "s", "strong": "s", "not": "p", "pand": "pp", "por": "pp",
    "implies": "pp", "iff": "pp", "ovl": "sp", "novl": "sp", "fol": "sp",
    "nfol": "sp", "if": "kp", "ifelse": "kpp", "next": "np", "snext": "np",
    "always": "nup", "salways": "nnp", "event": "nnp", "sevent": "nup",
    "until": "pp", "suntil": "pp", "untilw": "pp", "suntilw": "pp",
    "accept": "kp", "reject": "kp", "prop": "np", "rec": "n",
}
TOP_OPS = {"detect": "sx"}
LOCAL_OPS = ("assign", "call", "scope", "detect")
OUTCOMES = ("pass", "vacuous", "fail", "disabled", "pending")


class ProgramError(ValueError):
    """A program that does not follow the grammar, or a malformed case."""


class Node:
    """One operator of a parsed program."""

    __slots__ = ("op", "args", "uid", "is_sequence", "prop")

    def __init__(self, op, args, uid, is_sequence):
        self.prop = None  # Of `rec`, the `prop` around it.
        self.op = op
        self.args = args
        self.uid = uid
        self.is_sequence = is_sequence

    def __repr__(self):
        if not self.args:
            return self.op
        parts = ["$" if a is None else repr(a) if isinstance(a, Node) else str(a)
                 for a in self.args]
        return "(" + " ".join([self.op] + parts) + ")"


# ---------------------------------------------------------------- parsing


def _read(tokens, pos):
    if pos >= len(tokens):
        raise ProgramError("unexpected end of program")
    tok = tokens[pos]
    if tok == ")":
        raise ProgramError("unexpected ')'")
    if tok != "(":
        return tok, pos + 1
    items = []
    pos += 1
    while True:
        if pos >= len(tokens):
            raise ProgramError("missing ')'")
        if tokens[pos] == ")":
            return items, pos + 1
        item, pos = _read(tokens, pos)
        items.append(item)


def _number(item, allow_dollar):
    if allow_dollar and item == "$":
        return None
    if not isinstance(item, str) or not item.isdigit():
        raise ProgramError(f"expected a non-negative integer{' or $' if allow_dollar else ''}, "
                           f"got {item!r}")
    return int(item)


def parse(text):
    """Parses a program into a tree of Node; raises ProgramError."""
    tokens = text.replace("(", " ( ").replace(")", " ) ").split()
    tree, pos = _read(tokens, 0)
    if pos != len(tokens):
        raise ProgramError("text after the end of the program")
    counter = [0]
    around = {}  # The `rec` nodes met in each `prop` being built.

    def build(item, want):
        if isinstance(item, str):
            if item != "true":
                raise ProgramError(f"unexpected atom {item!r}")
            item = ["true"]
        if not item or not isinstance(item[0], str):
            raise ProgramError("an operator name must follow '('")
        op = item[0]
        if op in TOP_OPS:
            if want is not None:
                raise ProgramError(f"{op} may only enclose the rest of the program")
            spec, is_sequence = TOP_OPS[op], False
        elif op in SEQUENCE_OPS:
            spec, is_sequence = SEQUENCE_OPS[op], True
        elif op in PROPERTY_OPS:
            spec, is_sequence = PROPERTY_OPS[op], False
        else:
            raise ProgramError(f"unknown operator {op!r}")
        if want == "s" and not is_sequence:
            raise ProgramError(f"{op} is a property where a sequence is expected")
        if want == "p" and is_sequence:
            raise ProgramError(f"{op} is a sequence where a property is expected "
                               "(write weak or strong)")
        raw = item[1:]
        if len(raw) != len(spec):
            raise ProgramError(f"{op} takes {len(spec)} operands, got {len(raw)}")
        args = []
        for kind, value in zip(spec, raw):
            if op == "prop" and kind == "p":
                if args[0] in around:
                    raise ProgramError(f"prop {args[0]} stands inside itself")
                around[args[0]] = []
            if kind in "kni":
                args.append(_number(value, False))
            elif kind == "u":
                args.append(_number(value, True))
            else:
                args.append(build(value, None if kind == "x" else kind))
        if "nu" in spec or "nn" in spec:
            lo, hi = args[0], args[1]
            if hi is not None and lo > hi:
                raise ProgramError(f"{op}: the lower bound {lo} exceeds the upper bound {hi}")
        counter[0] += 1
        node = Node(op, tuple(args), counter[0], is_sequence)
        if op == "prop":
            for rec in around.pop(args[0]):
                rec.prop = node
        elif op == "rec":
            if args[0] not in around:
                raise ProgramError(f"rec {args[0]} is in no prop {args[0]}")
            around[args[0]].append(node)
        return node

    return build(tree, None)


def _walk(node):
    yield node
    for a in node.args:
        if isinstance(a, Node):
            yield from _walk(a)


def _spec(node):
    if node.op in TOP_OPS:
        return TOP_OPS[node.op]
    return (SEQUENCE_OPS if node.is_sequence else PROPERTY_OPS)[node.op]


def _indices(node, kinds):
    out = set()
    for n in _walk(node):
        for kind, value in zip(_spec(n), n.args):
            if kind in kinds:
                out.add(value)
    return out


def _predicates(node):
    """The predicate indices that the program reads."""
    return _indices(node, "k")


def _peel(root):
    """The detector sequences of a program and the rest of it."""
    detectors = []
    while root.op == "detect":
        detectors.append(root.args[0])
        root = root.args[1]
    return detectors, root


def _bound(node):
    """A bound on how many further free ticks a sequence needs to end.

    If a sequence can end after a cut at all, it can end within this many
    ticks after the cut (or after its start, if that is later). The bound
    is at least the size of a nondeterministic automaton for the sequence,
    and the shortest word that a product of automata accepts is shorter
    than the product of their sizes, which covers and, intersect and within.
    Locals do not change it: after the cut no predicate reads them.
    """
    op, a = node.op, node.args
    if op in ("b", "true", "assign", "call", "wait"):
        return 2
    if op == "delay":
        return _bound(a[2]) + _bound(a[3]) + _finite(a[0], a[1]) + 2
    if op == "rep":
        return (_finite(a[0], a[1]) + 2) * (_bound(a[2]) + 1)
    if op in ("goto", "ncons"):
        return _finite(a[0], a[1]) + 3
    if op == "or":
        return _bound(a[0]) + _bound(a[1]) + 1
    if op in ("and", "isect", "within"):
        return (_bound(a[0]) + 3) * (_bound(a[1]) + 3)
    if op == "thru":
        return _bound(a[1]) + 2
    if op == "first":
        return _bound(a[0]) + 1
    if op == "scope":
        return _bound(a[2])
    raise AssertionError(op)


def _finite(lo, hi):
    return lo if hi is None else hi


# ------------------------------------------------------------ end-tick sets
# A set of end ticks is an int used as a bit set: end tick e is bit e + 1, so
# that the empty match of an attempt that starts at tick 0 (end -1) is bit 0.


def _bit(e):
    return 1 << (e + 1)


def _ends_of(bits):
    while bits:
        low = bits & -bits
        yield low.bit_length() - 2
        bits ^= low


def _min_end(bits):
    return (bits & -bits).bit_length() - 2


def _at_least(e):
    """The ends e and later."""
    return ~((1 << (e + 1)) - 1)


def _at_most(e):
    """The ends e and earlier."""
    return (1 << (e + 2)) - 1


def _goto_ends(lo, hi, s, horizon, holds):
    # 16.9.2: the predicate holds at the end tick, and the number of ticks
    # in [s, end] at which it holds is within [lo, hi]. Zero occurrences is
    # the empty match. holds(t) gives (certainly holds, possibly holds).
    ry = rm = _bit(s - 1) if lo == 0 else 0
    need = max(lo, 1)
    sure = possible = 0       # occurrences in [s, t - 1]
    for t in range(s, horizon):
        yes, may = holds(t)
        if may:
            low, high = sure + 1, possible + 1
            if high >= need and (hi is None or low <= hi):
                rm |= _bit(t)
            if yes and low >= need and (hi is None or high <= hi):
                ry |= _bit(t)
        sure += yes
        possible += may
        if hi is not None and sure > hi:
            break
    return ry, rm


def _wait_ends(s, horizon, off, on):
    # !c[*0:$] ##1 b: ticks at which `off` holds, then one at which `on` does.
    ry = rm = 0
    sure = True
    for t in range(s, horizon):
        yes, may = on(t)
        if may:
            rm |= _bit(t)
        if yes and sure:
            ry |= _bit(t)
        yes, may = off(t)
        if not may:
            break
        sure = sure and yes
    return ry, rm


def _ncons_ends(lo, hi, s, horizon, holds):
    # 16.9.2: like goto, but the match may extend past the last occurrence
    # while the predicate does not hold: the number of ticks in [s, end] at
    # which it holds is within [lo, hi].
    ry = rm = _bit(s - 1) if lo == 0 else 0
    sure = possible = 0       # occurrences in [s, t]
    for t in range(s, horizon):
        yes, may = holds(t)
        sure += yes
        possible += may
        if possible >= lo and (hi is None or sure <= hi):
            rm |= _bit(t)
        if sure >= lo and (hi is None or possible <= hi):
            ry |= _bit(t)
        if hi is not None and sure > hi:
            break
    return ry, rm


def _throughout_stops(s, horizon, holds):
    # F.3.4.2.4: the first tick from s at which the predicate does not
    # certainly hold, and the first at which it cannot hold.
    stop_yes = stop_may = None
    for t in range(s, horizon):
        sure, possible = holds(t)
        if stop_yes is None and not sure:
            stop_yes = t
        if not possible:
            stop_may = t
            break
    return stop_yes, stop_may


class _Matcher:
    """Match sets of sequences for one cut.

    Ticks up to `cut` have their sampled values; ticks after it and before
    `horizon` are free; ticks from `horizon` on do not exist. ends() gives
    the pair (yes, may) of end-tick sets for a sequence started at a tick.
    """

    def __init__(self, trace, cut, horizon):
        self.trace = trace
        self.cut = cut
        self.horizon = horizon
        self.memo = {}

    def holds(self, k, t):
        """(certainly holds, possibly holds) for predicate k at tick t."""
        if t <= self.cut:
            v = self.trace[t][k]
            return v, v
        return False, t < self.horizon

    def waits(self, k, t):
        """The same for the first predicate of `wait`. After the cut, each
        clock may tick at every instant: an instant without a tick changes
        nothing, so that no other way to end exists only with one."""
        return self.holds(k, t) if t <= self.cut else (False, False)

    def ends(self, node, s):
        key = (node.uid, s)
        hit = self.memo.get(key)
        if hit is None:
            hit = self._ends(node, s) if s <= self.horizon else (0, 0)
            self.memo[key] = hit
        return hit

    def _ends(self, node, s):
        op, a = node.op, node.args
        H = self.horizon
        if op == "true":
            # The constant needs a tick but no sampled value (16.7).
            return (_bit(s), _bit(s)) if s < H else (0, 0)
        if op == "b":
            if s >= H:
                return 0, 0
            yes, may = self.holds(a[0], s)
            return (_bit(s) if yes else 0), (_bit(s) if may else 0)
        if op == "delay":
            return self._delay(a[0], a[1], a[2], a[3], s)
        if op == "rep":
            return (self._repeat(a[2], a[0], a[1], s, 0),
                    self._repeat(a[2], a[0], a[1], s, 1))
        if op == "goto":
            return _goto_ends(a[0], a[1], s, H, lambda t: self.holds(a[2], t))
        if op == "wait":
            return _wait_ends(s, H, lambda t: self.waits(a[0], t), lambda t: self.holds(a[1], t))
        if op == "ncons":
            return _ncons_ends(a[0], a[1], s, H, lambda t: self.holds(a[2], t))
        if op in ("or", "isect", "and"):
            y1, m1 = self.ends(a[0], s)
            y2, m2 = self.ends(a[1], s)
            if op == "or":
                return y1 | y2, m1 | m2
            if op == "isect":
                return y1 & y2, m1 & m2
            return _and_ends(y1, y2), _and_ends(m1, m2)
        if op == "within":
            return self._within(a[0], a[1], s)
        if op == "thru":
            return self._throughout(a[0], a[1], s)
        if op == "first":
            yes, may = self.ends(a[0], s)
            if not may:
                return 0, 0
            # Possible: no certain end comes earlier. Certain: no possible
            # end comes earlier (16.9.8; F.5.2 first_match).
            first_may = _min_end(may)
            first_yes = _bit(first_may) if yes & _bit(first_may) else 0
            return first_yes, (may & _at_most(_min_end(yes)) if yes else may)
        raise AssertionError(op)

    def _delay(self, lo, hi, s1, s2, s):
        # F.3.4.2.2: ##0 is fusion (both operands nonempty, sharing a tick);
        # ##m for m > 0 is concatenation with m - 1 ticks of `true` between,
        # so an empty match of either operand follows 16.9.2.1.
        H = self.horizon
        y1, m1 = self.ends(s1, s)
        ry = rm = 0
        for j in _ends_of(m1):
            certain = bool(y1 & _bit(j))
            if lo == 0 and j >= s:
                y2, m2 = self.ends(s2, j)
                keep = _at_least(j)
                rm |= m2 & keep
                if certain:
                    ry |= y2 & keep
            top = H - j if hi is None else min(hi, H - j)
            for m in range(max(lo, 1), top + 1):
                y2, m2 = self.ends(s2, j + m)
                rm |= m2
                if certain:
                    ry |= y2
        return ry, rm

    def _step(self, sub, level, which):
        out = 0
        for e in _ends_of(level):
            out |= self.ends(sub, e + 1)[which]
        return out

    def _repeat(self, sub, lo, hi, s, which):
        # Iterations follow each other with no gap (F.3.4.2.1); `level` is
        # the set of ends after exactly c iterations.
        level = _bit(s - 1)
        for _ in range(lo):
            if not level:
                return 0
            level = self._step(sub, level, which)
        if hi is None:
            reached = frontier = level
            while frontier:
                nxt = self._step(sub, frontier, which)
                frontier = nxt & ~reached
                reached |= nxt
            return reached
        result = level
        for _ in range(hi - lo):
            nxt = self._step(sub, level, which)
            if not nxt or nxt == level:
                break
            level = nxt
            result |= level
        return result

    def _within(self, inner, outer, s):
        # F.3.4.2.4: inner matches from some tick t >= s and ends no later
        # than the end of outer. As inner's ends are >= t - 1, it is enough
        # to know the earliest end over all t >= s.
        y2, m2 = self.ends(outer, s)
        best = [None, None]
        for t in range(s, self.horizon + 1):
            if best[0] is not None and best[1] is not None and t - 1 > max(best):
                break
            for which, bits in enumerate(self.ends(inner, t)):
                if bits:
                    e = _min_end(bits)
                    if best[which] is None or e < best[which]:
                        best[which] = e
        ry = y2 & _at_least(best[0]) if best[0] is not None else 0
        rm = m2 & _at_least(best[1]) if best[1] is not None else 0
        return ry, rm

    def _throughout(self, k, sub, s):
        # F.3.4.2.4: the predicate holds at every tick from s to the end.
        yes, may = self.ends(sub, s)
        stop_yes, stop_may = _throughout_stops(s, self.horizon, lambda t: self.holds(k, t))
        if stop_yes is not None:
            yes &= _at_most(stop_yes - 1)
        if stop_may is not None:
            may &= _at_most(stop_may - 1)
        return yes, may


def _and_ends(x1, x2):
    # F.3.4.2.4: both operands match from the same tick; the composite ends
    # where the later of the two ends (an empty match ends first).
    if not x1 or not x2:
        return 0
    return (x2 & _at_least(_min_end(x1))) | (x1 & _at_least(_min_end(x2)))


# ---------------------------------------------------------------- contexts
# A context is a tuple of (local index, value) pairs sorted by index, so that
# equal contexts compare equal. A set of matches is a frozenset of pairs
# (end tick, context).


class _Unknown:
    """The value of a local assigned after the cut."""

    __slots__ = ()

    def __repr__(self):
        return "?"


_UNKNOWN = _Unknown()
_NO_MATCHES = frozenset()
_NO_LOCALS = frozenset()


def _domain(ctx):
    return frozenset(v for v, _ in ctx)


def _restrict(ctx, keep):
    return tuple(p for p in ctx if p[0] in keep)


def _updated(ctx, values):
    d = dict(ctx)
    d.update(values)
    return tuple(sorted(d.items()))


def _blurred(ctx):
    return tuple((v, _UNKNOWN) for v, _ in ctx)


def _merge(c1, d1, c2, d2):
    """L'|D' joined with L''|D'' (F.5.5 intersect)."""
    out = {v: x for v, x in c1 if v in d1}
    for v, x in c2:
        if v not in d2:
            continue
        if v in out and out[v] != x:
            # F.5.5 proves the join a function; values past the cut may be
            # unknown on one side only, and nothing reads them.
            if out[v] is not _UNKNOWN and x is not _UNKNOWN:
                raise AssertionError(f"intersect operands disagree on local {v}")
            x = _UNKNOWN
        out[v] = x
    return tuple(sorted(out.items()))


def _span(lo, hi):
    return frozenset(range(lo, hi + 1))


class _Flow:
    """sample, block and flow of F.5.4, over the derived forms of F.3.4.

    `assigns` gives the locals that each (assign K) writes: F.5.4 needs them
    from the program text, before any value is known.
    """

    def __init__(self, assigns):
        self.assigns = assigns
        self.memo = {}

    def _get(self, key, compute):
        hit = self.memo.get(key)
        if hit is None:
            hit = self.memo[key] = compute()
        return hit

    def sample(self, node):
        return self._get(("sample", node.uid), lambda: self._sample(node))

    def block(self, node):
        return self._get(("block", node.uid), lambda: self._block(node))

    def flow(self, x, node):
        return self._get(("flow", node.uid, x), lambda: self._flow(x, node))

    def _sample(self, node):
        op, a = node.op, node.args
        if op in ("b", "true", "call", "goto", "ncons", "wait"):
            return _NO_LOCALS
        if op == "assign":
            return self.assigns[a[0]]
        if op == "delay":
            # The `true` repetitions between the operands sample nothing.
            return self.sample(a[2]) | self.sample(a[3])
        if op == "rep":
            # R[*0] samples nothing; R[*m] for m > 0 samples what R does.
            return _NO_LOCALS if a[1] == 0 else self.sample(a[2])
        if op in ("or", "isect", "and", "within"):
            return self.sample(a[0]) | self.sample(a[1])
        if op == "thru":
            return self.sample(a[1])
        if op == "first":
            return self.sample(a[0])
        if op == "scope":
            return self.sample(a[2]) - _span(a[0], a[1])
        raise AssertionError(op)

    def _block(self, node):
        op, a = node.op, node.args
        if op in ("b", "true", "call", "goto", "ncons", "wait", "assign"):
            return _NO_LOCALS
        if op == "delay":
            # Both ##0 and ##1 (with the `true` repetitions, which block and
            # flow nothing) give the same sets, and so does their `or`.
            return (self.block(a[2]) - self.flow(_NO_LOCALS, a[3])) | self.block(a[3])
        if op == "rep":
            return _NO_LOCALS if a[1] == 0 else self.block(a[2])
        if op == "or":
            return self.block(a[0]) | self.block(a[1])
        if op in ("isect", "and", "within"):
            # `and` and within are intersects of operands that have the
            # sample, block and flow of S1 and S2 (F.3.4.2.4).
            return (self.block(a[0]) | self.block(a[1])
                    | (self.sample(a[0]) & self.sample(a[1])))
        if op == "thru":
            # (K[*0:$]) intersect S, and K[*0:$] samples nothing.
            return self.block(a[1])
        if op == "first":
            return self.block(a[0])
        if op == "scope":
            return self.block(a[2]) - _span(a[0], a[1])
        raise AssertionError(op)

    def _flow(self, x, node):
        op, a = node.op, node.args
        if op in ("b", "true", "call", "goto", "ncons", "wait"):
            return x
        if op == "assign":
            return x | self.assigns[a[0]]
        if op == "delay":
            return self.flow(self.flow(x, a[2]), a[3])
        if op == "rep":
            # R[*0] passes x; R[*m] for m > 0 flows like R, since applying
            # flow(., R) twice equals applying it once (the remark of F.5.4);
            # an `or` with R[*0] intersects the two.
            if a[1] == 0:
                return x
            once = self.flow(x, a[2])
            return x & once if a[0] == 0 else once
        if op == "or":
            return self.flow(x, a[0]) & self.flow(x, a[1])
        if op in ("isect", "and", "within"):
            return (self.flow(x, a[0]) | self.flow(x, a[1])) - self.block(node)
        if op == "thru":
            return (x | self.flow(x, a[1])) - self.block(node)
        if op == "first":
            return self.flow(x, a[0])
        if op == "scope":
            v = _span(a[0], a[1])
            return (x & v) | (self.flow(x - v, a[2]) - v)
        raise AssertionError(op)

    def parts(self, node, x):
        """(D', D'', flow) of F.5.5 for an intersect form entered with x."""
        return self._get(("parts", node.uid, x), lambda: self._parts(node, x))

    def _parts(self, node, x):
        block = self.block(node)
        if node.op == "thru":
            f1, s1 = x, _NO_LOCALS
            f2, s2 = self.flow(x, node.args[1]), self.sample(node.args[1])
        else:
            r1, r2 = node.args
            f1, s1 = self.flow(x, r1), self.sample(r1)
            f2, s2 = self.flow(x, r2), self.sample(r2)
        return f1 - (block | s2), f2 - (block | s1), self.flow(x, node)


def _with_context(bits, ctx):
    return frozenset((e, ctx) for e in _ends_of(bits))


def _intersect(p1, p2, parts):
    d1, d2, _ = parts
    by_end = {}
    for e, c in p2:
        by_end.setdefault(e, []).append(c)
    return frozenset((e, _merge(c1, d1, c2, d2)) for e, c1 in p1 for c2 in by_end.get(e, ()))


def _and_pairs(p1, p2, parts):
    # F.3.4.2.4: ((S1 ##1 1[*0:$]) intersect S2) or (S1 intersect (S2 ##1
    # 1[*0:$])): each pair of operand matches ends at the later end and joins
    # as an intersect; the `or` keeps the locals that flow out of `and`.
    d1, d2, keep = parts
    return frozenset((max(e1, e2), _restrict(_merge(c1, d1, c2, d2), keep))
                     for e1, c1 in p1 for e2, c2 in p2)


class _ContextMatcher:
    """Match sets with contexts for one cut (see _Matcher).

    ends() gives (yes, may), two frozensets of pairs (end tick, context),
    for a sequence started at a tick with an input context. Nothing after
    the cut reads a local, so the contexts of matches that end after it keep
    their locals but not their values, and so does the input context of a
    sequence that starts two or more ticks after it (which can only end
    after it).
    """

    def __init__(self, src, cut, horizon):
        self.src = src
        self.cut = cut
        self.horizon = horizon
        self.memo = {}
        self.reached = {}

    def holds(self, k, t, ctx):
        if t <= self.cut:
            v = self.src.pred(k, t, ctx)
            return v, v
        return False, t < self.horizon

    def ends(self, node, s, ctx):
        if s > self.cut + 1 and ctx:
            ctx = _blurred(ctx)
        key = (node.uid, s, ctx)
        hit = self.memo.get(key)
        if hit is None:
            hit = self._ends(node, s, ctx) if s <= self.horizon else (_NO_MATCHES, _NO_MATCHES)
            if self.cut + 1 < self.horizon:
                hit = tuple(frozenset((e, _blurred(c)) if e > self.cut and c else (e, c)
                                      for e, c in pairs) for pairs in hit)
            if self.src.check:
                self.src.check_domains(node, ctx, hit)
            self.memo[key] = hit
        return hit

    def _ends(self, node, s, ctx):
        op, a = node.op, node.args
        H = self.horizon
        if op in ("b", "true", "assign", "call"):
            if s >= H:
                return _NO_MATCHES, _NO_MATCHES
            if op == "b":
                yes, may = self.holds(a[0], s, ctx)
                one = frozenset([(s, ctx)])
                return (one if yes else _NO_MATCHES), (one if may else _NO_MATCHES)
            if op == "assign":
                # F.5.5 (1, v = e): any one tick; v takes e's value there.
                ctx = (self.src.assigned(a[0], s, ctx) if s <= self.cut
                       else _updated(ctx, {v: _UNKNOWN for v in self.src.assigns[a[0]]}))
            one = frozenset([(s, ctx)])
            return one, one
        if op == "delay":
            return self._delay(a[0], a[1], a[2], a[3], s, ctx)
        if op == "rep":
            yes = self._repeat(a[2], a[0], a[1], s, ctx, 0)
            may = self._repeat(a[2], a[0], a[1], s, ctx, 1)
            if a[0] == 0 and a[1] != 0:
                # F.3.4.2.1: S[*0:N] is an `or` with S[*0], which keeps only
                # the locals that flow out of both (F.5.5); with a lower
                # bound above 0 every `or` of the derived form keeps all.
                x = _domain(ctx)
                keep = self.src.flow.flow(x, node)
                if keep != self.src.flow.flow(x, a[2]):
                    yes = frozenset((e, _restrict(c, keep)) for e, c in yes)
                    may = frozenset((e, _restrict(c, keep)) for e, c in may)
            return yes, may
        if op in ("goto", "ncons"):
            # F.3.4.2.3: repetitions of Booleans; the context passes through.
            scan = _goto_ends if op == "goto" else _ncons_ends
            yes, may = scan(a[0], a[1], s, H, lambda t: self.holds(a[2], t, ctx))
            return _with_context(yes, ctx), _with_context(may, ctx)
        if op == "wait":
            yes, may = _wait_ends(
                s, H, lambda t: self.holds(a[0], t, ctx) if t <= self.cut else (False, False),
                lambda t: self.holds(a[1], t, ctx))
            return _with_context(yes, ctx), _with_context(may, ctx)
        if op == "or":
            # F.5.5: each operand's context, restricted to what flows out.
            # An operand's contexts hold exactly the locals that flow out of
            # it, so the restriction changes them only if that set is wider.
            x = _domain(ctx)
            keep = self.src.flow.flow(x, node)
            yes, may = set(), set()
            for sub in a:
                y, m = self.ends(sub, s, ctx)
                if self.src.flow.flow(x, sub) != keep:
                    y = {(e, _restrict(c, keep)) for e, c in y}
                    m = {(e, _restrict(c, keep)) for e, c in m}
                yes |= y
                may |= m
            return frozenset(yes), frozenset(may)
        if op in ("isect", "and"):
            parts = self.src.flow.parts(node, _domain(ctx))
            y1, m1 = self.ends(a[0], s, ctx)
            y2, m2 = self.ends(a[1], s, ctx)
            join = _intersect if op == "isect" else _and_pairs
            return join(y1, y2, parts), join(m1, m2, parts)
        if op == "within":
            return self._within(node, s, ctx)
        if op == "thru":
            return self._throughout(node, s, ctx)
        if op == "first":
            yes, may = self.ends(a[0], s, ctx)
            if not may:
                return _NO_MATCHES, _NO_MATCHES
            # As in _Matcher; F.5.5 keeps every context of the first end.
            first_may = min(e for e, _ in may)
            yes_out = frozenset(p for p in yes if p[0] == first_may)
            if yes:
                first_yes = min(e for e, _ in yes)
                may = frozenset(p for p in may if p[0] <= first_yes)
            return yes_out, may
        if op == "scope":
            # F.5.5 (t v; R) for v in M..N: R starts without them, and each
            # end gets back their outer values, or their absence.
            lo, hi, sub = a
            outer = tuple(p for p in ctx if lo <= p[0] <= hi)
            inner = tuple(p for p in ctx if not lo <= p[0] <= hi)
            y, m = self.ends(sub, s, inner)

            def restore(pairs):
                return frozenset(
                    (e, tuple(sorted([p for p in c if not lo <= p[0] <= hi] + list(outer))))
                    for e, c in pairs)
            return restore(y), restore(m)
        raise AssertionError(op)

    def _delay(self, lo, hi, s1, s2, s, ctx):
        # As in _Matcher: S2 starts with the context of each match of S1.
        H = self.horizon
        y1, m1 = self.ends(s1, s, ctx)
        ry, rm = set(), set()
        for j, c in m1:
            certain = (j, c) in y1
            if lo == 0 and j >= s:
                y2, m2 = self.ends(s2, j, c)
                rm.update(p for p in m2 if p[0] >= j)
                if certain:
                    ry.update(p for p in y2 if p[0] >= j)
            top = H - j if hi is None else min(hi, H - j)
            for m in range(max(lo, 1), top + 1):
                y2, m2 = self.ends(s2, j + m, c)
                rm |= m2
                if certain:
                    ry |= y2
        return frozenset(ry), frozenset(rm)

    def _step(self, sub, level, which):
        out = set()
        for e, c in level:
            out |= self.ends(sub, e + 1, c)[which]
        return out

    def _repeat(self, sub, lo, hi, s, ctx, which):
        # As in _Matcher, over pairs: each iteration starts with the context
        # at the end of the one before (F.5.5 R[*1:$]).
        level = {(s - 1, ctx)}
        for _ in range(lo):
            if not level:
                return _NO_MATCHES
            level = self._step(sub, level, which)
        if hi is None:
            reached = set(level)
            frontier = level
            while frontier:
                nxt = self._step(sub, frontier, which)
                frontier = nxt - reached
                reached |= nxt
            return frozenset(reached)
        result = set(level)
        for _ in range(hi - lo):
            nxt = self._step(sub, level, which)
            if not nxt or nxt == level:
                break
            level = nxt
            result |= level
        return frozenset(result)

    def _within(self, node, s, ctx):
        # F.3.4.2.4: (1[*0:$] ##1 S1 ##1 1[*0:$]) intersect S2. S1 starts at
        # any tick t >= s with the entering context and ends no later than
        # S2; the two contexts join as an intersect.
        inner, outer = node.args
        d1, d2, _ = self.src.flow.parts(node, _domain(ctx))
        out = []
        for which, outs in enumerate(self.ends(outer, s, ctx)):
            if not outs:
                out.append(_NO_MATCHES)
                continue
            last = max(e for e, _ in outs)
            found = {}
            for t in range(s, min(self.horizon, last + 1) + 1):
                for e, c in self.ends(inner, t, ctx)[which]:
                    if e <= last:
                        found.setdefault(e, set()).add(_restrict(c, d1))
            early = sorted(found)
            res = set()
            for e2, c2 in outs:
                for e1 in early:
                    if e1 > e2:
                        break
                    res.update((e2, _merge(c1, d1, c2, d2)) for c1 in found[e1])
            out.append(frozenset(res))
        return out[0], out[1]

    def _throughout(self, node, s, ctx):
        # F.3.4.2.4: (K[*0:$]) intersect S; K is read with the entering
        # context, which K[*0:$] keeps, and the contexts join as an
        # intersect.
        k, sub = node.args
        yes, may = self.ends(sub, s, ctx)
        stop_yes, stop_may = _throughout_stops(s, self.horizon,
                                               lambda t: self.holds(k, t, ctx))
        d1, d2, _ = self.src.flow.parts(node, _domain(ctx))

        def join(pairs, stop):
            return frozenset((e, _merge(ctx, d1, c, d2)) for e, c in pairs
                             if stop is None or e < stop)
        return join(yes, stop_yes), join(may, stop_may)

    # Calls (16.11), on the trace only (the cut is the last tick).

    def reach(self, node, s, ctx):
        """The (K, t, context) of the calls that threads from s reach."""
        key = (node.uid, s, ctx)
        hit = self.reached.get(key)
        if hit is None:
            hit = self._reach(node, s, ctx) if s < self.horizon else _NO_MATCHES
            self.reached[key] = hit
        return hit

    def _reach(self, node, s, ctx):
        op, a = node.op, node.args
        if op == "call":
            return frozenset([(a[0], s, ctx)])
        if op in ("b", "true", "assign", "goto", "ncons", "wait"):
            return _NO_MATCHES
        if op == "delay":
            # A call in S2 is reached after a whole match of S1.
            lo, hi, s1, s2 = a
            out = set(self.reach(s1, s, ctx))
            for j, c in self.ends(s1, s, ctx)[0]:
                if lo == 0 and j >= s:
                    out |= self.reach(s2, j, c)
                top = self.horizon - j if hi is None else min(hi, self.horizon - j)
                for m in range(max(lo, 1), top + 1):
                    out |= self.reach(s2, j + m, c)
            return frozenset(out)
        if op == "rep":
            # A call in iteration c + 1 (c < N) is reached after c whole
            # iterations.
            lo, hi, sub = a
            out = set()
            level = {(s - 1, ctx)}
            seen = set(level)
            done = 0
            while level and (hi is None or done < hi):
                for e, c in level:
                    out |= self.reach(sub, e + 1, c)
                nxt = self._step(sub, level, 0)
                if hi is None:
                    nxt -= seen
                    seen |= nxt
                elif nxt == level:
                    break
                level = nxt
                done += 1
            return frozenset(out)
        if op in ("or", "isect", "and"):
            return self.reach(a[0], s, ctx) | self.reach(a[1], s, ctx)
        if op == "within":
            out = set(self.reach(a[1], s, ctx))
            for t in range(s, self.horizon):
                out |= self.reach(a[0], t, ctx)
            return frozenset(out)
        if op == "thru":
            return self.reach(a[1], s, ctx)
        if op == "first":
            return self.reach(a[0], s, ctx)
        if op == "scope":
            lo, hi, sub = a
            return self.reach(sub, s, tuple(p for p in ctx if not lo <= p[0] <= hi))
        raise AssertionError(op)


class _Probe:
    """The `det` argument of the callables at one tick."""

    __slots__ = ("_src", "_tick")

    def __init__(self, src, tick):
        self._src = src
        self._tick = tick

    def triggered(self, d, t):
        if t > self._tick:
            raise ProgramError(f"triggered({d}, {t}) read at tick {self._tick}")
        return t >= 0 and self._src.triggered(d, t)

    def matched(self, d, t):
        if t > self._tick:
            raise ProgramError(f"matched({d}, {t}) read at tick {self._tick}")
        return t >= 1 and self._src.triggered(d, t - 1)


# ------------------------------------------------------- sequence backends
# The evaluator reads sequences through one of these: real(seq, s, ctx)
# gives the matches in the trace as pairs (end tick, context) sorted by end;
# can_end_after(seq, s, ctx, cut) whether a match can still end after cut;
# pred(k, t, ctx) the value of predicate k at tick t.


class _BitSequences:
    """Sequences without locals, read from the trace's columns."""

    def __init__(self, root, rows, horizon_scale, check):
        self.rows = rows
        bounds = [_bound(n) for n in _walk(root) if n.is_sequence]
        self.slack = horizon_scale * max(bounds, default=1)
        self.real_matcher = _Matcher(rows, len(rows) - 1, len(rows))
        self.cuts = {}
        self.check = check
        self.memo = {}

    def pred(self, k, t, ctx):
        return self.rows[t][k]

    def real_bits(self, seq, s):
        yes, may = self.real_matcher.ends(seq, s)
        if yes != may:
            raise AssertionError("a match set of the whole trace is not certain")
        return yes

    def real(self, seq, s, ctx):
        key = (seq.uid, s)
        hit = self.memo.get(key)
        if hit is None:
            hit = self.memo[key] = tuple((e, ()) for e in _ends_of(self.real_bits(seq, s)))
        return hit

    def can_end_after(self, seq, s, ctx, cut):
        m = self.cuts.get(cut)
        if m is None:
            m = self.cuts[cut] = _Matcher(self.rows, cut, cut + 2 + self.slack)
        yes, may = m.ends(seq, s)
        if self.check:
            known = _at_most(cut)
            real = self.real_bits(seq, s) & known
            if yes & known != real or may & known != real:
                raise AssertionError("ends before the cut differ from the trace's")
        return (may >> (cut + 2)) != 0


class _ContextSequences:
    """Sequences with locals, callables and detectors."""

    def __init__(self, root, detectors, rows, predicates, items, assigns, horizon_scale, check):
        self.rows = rows
        self.n = len(rows)
        self.detectors = detectors
        self.predicates = predicates
        self.items = items
        self.assigns = assigns
        self.check = check
        self.flow = _Flow(assigns)
        bounds = [_bound(n) for n in _walk(root) if n.is_sequence]
        self.slack = horizon_scale * max(bounds, default=1)
        self.real_matcher = _ContextMatcher(self, self.n - 1, self.n)
        self.cuts = {}
        self.memo = {}
        self.cache = {}
        self.views = {}
        self.probes = {}
        self.fired = {}
        self.busy = set()

    # Callables.

    def view(self, ctx):
        hit = self.views.get(ctx)
        if hit is None:
            if any(x is _UNKNOWN for _, x in ctx):
                raise AssertionError("a callable would see a local assigned after the cut")
            hit = self.views[ctx] = MappingProxyType(dict(ctx))
        return hit

    def probe(self, t):
        hit = self.probes.get(t)
        if hit is None:
            hit = self.probes[t] = _Probe(self, t)
        return hit

    def pred(self, k, t, ctx):
        f = self.predicates.get(k)
        if f is None:
            return bool(self.rows[t][k])
        key = ("pred", k, t, ctx)
        hit = self.cache.get(key)
        if hit is None:
            hit = self.cache[key] = bool(f(t, self.view(ctx), self.probe(t)))
        return hit

    def assigned(self, k, t, ctx):
        key = ("assign", k, t, ctx)
        hit = self.cache.get(key)
        if hit is None:
            values = self.items[k](t, self.view(ctx), self.probe(t))
            if not isinstance(values, dict) or set(values) != self.assigns[k]:
                raise ProgramError(f"item {k} at tick {t} returned {values!r}, not a value for "
                                   f"each of the locals {sorted(self.assigns[k])}")
            hit = self.cache[key] = _updated(ctx, values)
        return hit

    def record(self, k, t, ctx):
        key = ("call", k, t, ctx)
        if key not in self.cache:
            self.cache[key] = self.items[k](t, self.view(ctx), self.probe(t))
        return self.cache[key]

    def records(self, found):
        out = [[t, k, self.record(k, t, ctx)] for k, t, ctx in found]
        out.sort(key=lambda r: (r[0], r[1], repr(r[2])))
        return out

    # Detectors (16.13.6, F.6.1): every start tick, empty context, the
    # whole trace, nonempty matches only.

    def triggered(self, d, t):
        if not 0 <= d < len(self.detectors):
            raise ProgramError(f"there is no detector {d}")
        ticks = self.fired.get(d)
        if ticks is None:
            if d in self.busy:
                raise ProgramError(f"detector {d} depends on itself (16.13.6)")
            self.busy.add(d)
            seq = self.detectors[d]
            ends = set()
            for s in range(self.n):
                ends.update(e for e, _ in self.real_matcher.ends(seq, s, ())[0] if e >= s)
            self.busy.discard(d)
            ticks = self.fired[d] = frozenset(ends)
        return t in ticks

    # Matches.

    def real(self, seq, s, ctx):
        key = (seq.uid, s, ctx)
        hit = self.memo.get(key)
        if hit is None:
            yes, may = self.real_matcher.ends(seq, s, ctx)
            if yes != may:
                raise AssertionError("a match set of the whole trace is not certain")
            hit = self.memo[key] = tuple(sorted(yes, key=lambda p: (p[0], repr(p[1]))))
        return hit

    def can_end_after(self, seq, s, ctx, cut):
        real = self.real(seq, s, ctx)
        if real and real[-1][0] > cut and not self.check:
            # The trace's own ticks after the cut are one way to go on.
            return True
        m = self.cuts.get(cut)
        if m is None:
            m = self.cuts[cut] = _ContextMatcher(self, cut, cut + 2 + self.slack)
        yes, may = m.ends(seq, s, ctx)
        if self.check:
            real = {p for p in self.real(seq, s, ctx) if p[0] <= cut}
            if ({p for p in yes if p[0] <= cut} != real
                    or {p for p in may if p[0] <= cut} != real):
                raise AssertionError("matches before the cut differ from the trace's")
        return any(e > cut for e, _ in may)

    def check_domains(self, node, ctx, hit):
        # F.5.5: an output context has the locals that flow (F.5.4).
        want = self.flow.flow(_domain(ctx), node)
        for pairs in hit:
            for e, c in pairs:
                if _domain(c) != want:
                    raise AssertionError(f"{node!r} from {ctx} ends at {e} with {c}, "
                                         f"but the locals {sorted(want)} flow")

    def calls(self, seq, s, ctx, bound):
        return frozenset(x for x in self.real_matcher.reach(seq, s, ctx) if x[1] <= bound)


# ------------------------------------------------------- three-valued logic


def _not(v):
    return None if v is None else not v


def _and(a, b):
    if a is False or b is False:
        return False
    if a is True and b is True:
        return True
    return None


def _or(a, b):
    if a is True or b is True:
        return True
    if a is False and b is False:
        return False
    return None


# --------------------------------------------------------------- evaluator


def _unfolded(node):
    """The property that a `prop` or a `rec` stands for."""
    return (node if node.op == "prop" else node.prop).args[1]


class _Evaluator:
    def __init__(self, root, n, seqs, shortcut=True):
        self.root = root
        self.n = n
        self.seqs = seqs
        self.pred = seqs.pred
        self.values = {}
        self.decided = {}
        self.nonvacuity = {}
        self.shortcut = shortcut

    # Property values. `ctx` is the context the instance starts with
    # (F.5.6.1); without locals it is always empty.

    def value(self, node, i, T, ctx=()):
        """V(node, i, T): True, False or None (pending)."""
        if i > T:
            return None
        if self.shortcut:
            hit = self.decided.get((node.uid, i, ctx))
            if hit is not None and hit[1] <= T:
                return hit[0]
        key = (node.uid, i, T, ctx)
        if key in self.values:
            return self.values[key]
        v = self._value(node, i, T, ctx)
        self.values[key] = v
        if v is not None:
            hit = self.decided.get((node.uid, i, ctx))
            if hit is None or T < hit[1]:
                self.decided[(node.uid, i, ctx)] = (v, T)
        return v

    def _points(self, node, i, T, ctx):
        """Starts and contexts of the consequent from the antecedent's ends up to T.

        For |-> and #-# an empty match of the antecedent does not count
        (16.12.7; F.5.3.1 asks for a nonempty prefix). For |=> and #=# the
        consequent starts one tick after each end, and an empty match starts
        it at the attempt's own tick (16.12.7, 16.12.9, F.3.4.3.3). Each
        distinct (end, context) pair starts one consequent (F.5.6.1).
        """
        points = []
        for j, c in self.seqs.real(node.args[0], i, ctx):
            if j > T:
                break
            if node.op in ("novl", "nfol"):
                points.append((j + 1, c))
            elif j >= i:
                points.append((j, c))
        return points

    def _value(self, node, i, T, ctx):
        op, a = node.op, node.args
        if op in ("weak", "strong"):
            # 16.12.2, F.5.3.1: a nonempty match decides true; with none,
            # the attempt fails once no match can end later.
            if any(i <= e <= T for e, _ in self.seqs.real(a[0], i, ctx)):
                return True
            return None if self.seqs.can_end_after(a[0], i, ctx, T) else False
        if op == "not":
            return _not(self.value(a[0], i, T, ctx))
        if op == "pand":
            return _and(self.value(a[0], i, T, ctx), self.value(a[1], i, T, ctx))
        if op == "por":
            return _or(self.value(a[0], i, T, ctx), self.value(a[1], i, T, ctx))
        if op == "implies":
            return _or(_not(self.value(a[0], i, T, ctx)), self.value(a[1], i, T, ctx))
        if op == "iff":
            v0, v1 = self.value(a[0], i, T, ctx), self.value(a[1], i, T, ctx)
            return None if v0 is None or v1 is None else v0 == v1
        if op in ("ovl", "novl", "fol", "nfol"):
            vals = [self.value(a[1], p, T, c) for p, c in self._points(node, i, T, ctx)]
            # 16.12.7: every end point's consequent holds; 16.12.9: some end
            # point's consequent holds. `decisive` settles it on its own.
            decisive = op in ("fol", "nfol")
            if decisive in vals:
                return decisive
            if self.seqs.can_end_after(a[0], i, ctx, T) or None in vals:
                return None
            return not decisive
        if op == "if":
            return self.value(a[1], i, T, ctx) if self.pred(a[0], i, ctx) else True
        if op == "ifelse":
            return self.value(a[1] if self.pred(a[0], i, ctx) else a[2], i, T, ctx)
        if op in ("next", "snext"):
            return self.value(a[1], i + a[0], T, ctx)
        if op in ("always", "salways"):
            return self._all(a[2], i + a[0], None if a[1] is None else i + a[1], T, ctx)
        if op in ("event", "sevent"):
            return _not(self._all(a[2], i + a[0], None if a[1] is None else i + a[1], T, ctx,
                                  negate=True))
        if op in ("until", "suntil"):
            # 16.12.12: U(k) = Q(k) or (P(k) and U(k + 1)).
            u = None
            for k in range(T, i - 1, -1):
                u = _or(self.value(a[1], k, T, ctx), _and(self.value(a[0], k, T, ctx), u))
            return u
        if op in ("untilw", "suntilw"):
            # 16.12.12: W(k) = P(k) and (Q(k) or W(k + 1)).
            w = None
            for k in range(T, i - 1, -1):
                w = _and(self.value(a[0], k, T, ctx), _or(self.value(a[1], k, T, ctx), w))
            return w
        if op in ("accept", "reject"):
            # 16.12.14, F.5.3.1: the abort condition at a clock tick decides
            # the attempt unless the operand was decided before that tick
            # (an abort at the tick where the operand ends takes precedence).
            hit = self._abort(a[0], i, T, ctx)
            if hit is None:
                return self.value(a[1], i, T, ctx)
            before = self.value(a[1], i, hit - 1, ctx)
            if before is not None:
                return before
            return op == "accept"
        if op in ("prop", "rec"):
            return self.value(_unfolded(node), i, T, ctx)
        raise AssertionError(op)

    def _abort(self, k, i, T, ctx):
        return next((t for t in range(i, T + 1) if self.pred(k, t, ctx)), None)

    def _all(self, prop, lo, hi, T, ctx, negate=False):
        """Kleene conjunction of prop (or its negation) over ticks [lo, hi]."""
        result = True
        last = T if hi is None else min(hi, T)
        for k in range(lo, last + 1):
            v = self.value(prop, k, T, ctx)
            if negate:
                v = _not(v)
            if v is False:
                return False
            if v is None:
                result = None
        if hi is None or hi > T:
            return None
        return result

    def decision(self, node, i, limit, ctx=()):
        """The first cut in [i, limit] at which the attempt is decided."""
        for t in range(i, limit + 1):
            if self.value(node, i, t, ctx) is not None:
                return t
        return None

    # Vacuity (16.14.8), judged at the cut d. A sub-attempt holds only if its
    # value at d is True and fails only if it is False; one that has not
    # started by d is vacuous. With locals, the rules are the same (F.5.6.3).

    def nonvacuous(self, node, i, d, ctx=()):
        if i > d:
            return False
        key = (node.uid, i, d, ctx)
        hit = self.nonvacuity.get(key)
        if hit is None:
            hit = self.nonvacuity[key] = self._nonvacuous(node, i, d, ctx)
        return hit

    def _nonvacuous(self, node, i, d, ctx):
        op, a = node.op, node.args

        def nv(n, k, c=ctx):
            return self.nonvacuous(n, k, d, c)

        def val(n, k):
            return self.value(n, k, d, ctx)

        if op in ("weak", "strong"):                      # a), b), c)
            return True
        if op == "not":                                   # d)
            return nv(a[0], i)
        if op in ("pand", "por", "iff"):                  # e), f), aa)
            return nv(a[0], i) or nv(a[1], i)
        if op == "implies":                               # z)
            return val(a[0], i) is True and nv(a[0], i) and nv(a[1], i)
        if op in ("ovl", "novl", "fol", "nfol"):          # h), j), k)
            return any(nv(a[1], p, c) for p, c in self._points(node, i, d, ctx))
        if op == "if":                                    # g)
            return bool(self.pred(a[0], i, ctx)) and nv(a[1], i)
        if op == "ifelse":                                # g)
            return nv(a[1] if self.pred(a[0], i, ctx) else a[2], i)
        if op in ("next", "snext"):                       # l), m), n), o)
            return nv(a[1], i + a[0])
        if op in ("always", "salways", "event", "sevent"):  # p) to u)
            lo = i + a[0]
            hi = d if a[1] is None else min(i + a[1], d)
            # always: no prior tick fails; eventually: no prior tick holds.
            stop = op in ("event", "sevent")
            for k in range(lo, hi + 1):
                if nv(a[2], k):
                    return True
                if val(a[2], k) is stop:
                    return False
            return False
        if op in ("until", "suntil", "untilw", "suntilw"):  # v), w), x), y)
            either = op in ("until", "suntil")
            for k in range(i, d + 1):
                if nv(a[0], k) or (either and nv(a[1], k)):
                    return True
                if val(a[1], k) is True or val(a[0], k) is not True:
                    return False
            return False
        if op in ("accept", "reject"):                    # ad), ae)
            # The abort condition must not hold at any clock tick of the
            # attempt, which ends when the abort property is decided.
            if not nv(a[1], i):
                return False
            end = self.decision(node, i, d, ctx)
            last = d if end is None else end
            return self._abort(a[0], i, last, ctx) is None
        if op in ("prop", "rec"):
            return nv(_unfolded(node), i)
        raise AssertionError(op)

    # Attempts.

    def attempt(self, i, disable):
        for t in range(i, self.n):
            if disable[t]:
                return "disabled", t
            v = self.value(self.root, i, t)
            if v is False:
                return "fail", t
            if v is True:
                return ("pass" if self.nonvacuous(self.root, i, t) else "vacuous"), t
        return "pending", None

    def matches(self, k, disable):
        out = []
        for e in sorted({e for e, _ in self.seqs.real(self.root, k, ()) if e >= k}):
            if not any(disable[k:e + 1]):
                out.append({"start": k, "outcome": "match", "tick": e})
        return out

    # Calls (16.11; see the module docstring). `bound` is the last tick at
    # which the enclosing instances let a call fire.

    def calls(self, i, bound):
        found = set()
        self._calls(self.root, i, (), bound, found, set())
        return found

    def _calls(self, node, i, ctx, bound, found, seen):
        if i > bound:
            return
        key = (node.uid, i, ctx, bound)
        if key in seen:
            return
        seen.add(key)
        d = self.decision(node, i, self.n - 1, ctx)
        if d is not None:
            bound = min(bound, d)
        op, a = node.op, node.args

        def sub(n, k, c=ctx, b=bound):
            self._calls(n, k, c, b, found, seen)

        if op in ("weak", "strong"):
            found |= self.seqs.calls(a[0], i, ctx, bound)
        elif op == "not":
            sub(a[0], i)
        elif op in ("pand", "por", "implies", "iff"):
            sub(a[0], i)
            sub(a[1], i)
        elif op in ("ovl", "novl", "fol", "nfol"):
            found |= self.seqs.calls(a[0], i, ctx, bound)
            for p, c in self._points(node, i, bound, ctx):
                sub(a[1], p, c)
        elif op == "if":
            if self.pred(a[0], i, ctx):
                sub(a[1], i)
        elif op == "ifelse":
            sub(a[1] if self.pred(a[0], i, ctx) else a[2], i)
        elif op in ("next", "snext"):
            sub(a[1], i + a[0])
        elif op in ("always", "salways", "event", "sevent"):
            last = bound if a[1] is None else min(i + a[1], bound)
            for k in range(i + a[0], last + 1):
                sub(a[2], k)
        elif op in ("until", "suntil", "untilw", "suntilw"):
            for k in range(i, bound + 1):
                sub(a[0], k)
                sub(a[1], k)
        elif op in ("accept", "reject"):
            # F.5.6.1: from an abort at tick j, the operand sees ticks before j.
            hit = self._abort(a[0], i, bound, ctx)
            sub(a[1], i, b=bound if hit is None else hit - 1)
        elif op in ("prop", "rec"):
            sub(_unfolded(node), i)
        else:
            raise AssertionError(op)


def _normalize(root, trace, disable):
    if not isinstance(trace, list):
        raise ProgramError("the trace must be a list of ticks")
    rows = []
    width = max(_predicates(root), default=-1) + 1
    for t, tick in enumerate(trace):
        if not isinstance(tick, (list, tuple)) or len(tick) < width:
            raise ProgramError(f"tick {t} must be a list of at least {width} values")
        rows.append(tuple(bool(v) for v in tick))
    return rows, _flags(disable, len(rows))


def _flags(disable, n):
    if disable is None:
        return [False] * n
    if len(disable) != n:
        raise ProgramError("the disable list must have one value per tick")
    return [bool(v) for v in disable]


def _evaluate(program_text, trace, disable=None, horizon_scale=1, shortcut=True, check=False,
              predicates=None, items=None, assigns=None):
    root = parse(program_text)
    extended = (predicates is not None or items is not None or assigns is not None
                or any(n.op in LOCAL_OPS for n in _walk(root)))
    if not extended:
        rows, flags = _normalize(root, trace, disable)
        ev = _Evaluator(root, len(rows), _BitSequences(root, rows, horizon_scale, check), shortcut)
        if root.is_sequence:
            out = []
            for k in range(len(rows)):
                if not flags[k]:
                    out.extend(ev.matches(k, flags))
            return out
        out = []
        for i in range(len(rows)):
            outcome, tick = ev.attempt(i, flags)
            out.append({"start": i, "outcome": outcome, "tick": tick})
        return out
    return _evaluate_extended(root, trace, disable, horizon_scale, shortcut, check,
                              predicates, items, assigns)


def _evaluate_extended(root, trace, disable, horizon_scale, shortcut, check,
                       predicates, items, assigns):
    report = predicates is not None or items is not None
    predicates = dict(predicates or {})
    items = dict(items or {})
    written = {}
    for k, v in (assigns or {}).items():
        written[k] = frozenset([v] if isinstance(v, int) else v)
    for k in _indices(root, "i"):
        if k not in items:
            raise ProgramError(f"item {k} has no callable in `items`")
    for n in _walk(root):
        if n.op == "assign" and n.args[0] not in written:
            raise ProgramError(f"(assign {n.args[0]}) needs the locals it writes in `assigns` "
                               "(F.5.4 flow is decided from the program text)")
    if not isinstance(trace, list):
        raise ProgramError("the trace must be a list of ticks")
    width = max((k for k in _predicates(root) if k not in predicates), default=-1) + 1
    for t, tick in enumerate(trace):
        if width and (not isinstance(tick, (list, tuple)) or len(tick) < width):
            raise ProgramError(f"tick {t} must be a list of at least {width} values")
    flags = _flags(disable, len(trace))
    detectors, body = _peel(root)
    seqs = _ContextSequences(body, detectors, trace, predicates, items, written,
                             horizon_scale, check)
    n = len(trace)
    ev = _Evaluator(body, n, seqs, shortcut)
    out = []
    if body.is_sequence:
        for k in range(n):
            if flags[k]:
                continue
            if report:
                stop = next((t for t in range(k, n) if flags[t]), n)
                found = seqs.calls(body, k, (), stop - 1)
                if found:
                    out.append({"start": k, "outcome": "calls", "tick": None,
                                "calls": seqs.records(found)})
            for entry in ev.matches(k, flags):
                if report:
                    entry["calls"] = []
                out.append(entry)
        return out
    for i in range(n):
        outcome, tick = ev.attempt(i, flags)
        entry = {"start": i, "outcome": outcome, "tick": tick}
        if report:
            bound = n - 1 if tick is None else tick - 1 if outcome == "disabled" else tick
            entry["calls"] = seqs.records(ev.calls(i, bound))
        out.append(entry)
    return out


def evaluate(program_text, trace, disable=None, *, predicates=None, items=None, assigns=None):
    """Evaluates a program on a trace.

    `trace` is a list of ticks, each a list of the sampled values (booleans
    or 0/1) of the predicates at that clock tick; `disable` is an optional
    list of booleans, one per tick, for `disable iff`.

    For a property, the result has one attempt per tick, in order:
    {"start": k, "outcome": o, "tick": d}, where o is "pass", "vacuous",
    "fail", "disabled" or "pending" and d is the tick at which the attempt
    was decided (None when pending; for "disabled", the tick of the
    disable). For a sequence (cover sequence), the result has one entry per
    nonempty match, {"start": k, "outcome": "match", "tick": end}, ordered
    by start and then end; an attempt yields no match at or after a tick at
    which it is disabled. Matches of one start and end with several
    contexts are one entry.

    Locals and calls (see the module docstring):

    - `predicates`, a dict K -> callable: predicate K at tick t in context
      L is predicates[K](t, L, det), where L is a read-only mapping {local
      index: value} of the assigned locals and det has det.triggered(d, t2)
      and det.matched(d, t2) for t2 <= t. Indices not in the dict read
      column K of the trace, and a tick is then any list long enough for
      those columns.
    - `items`, a dict K -> callable: for (assign K), items[K](t, L, det)
      returns a dict {local index: new value} with exactly the locals of
      assigns[K]; for (call K), a record of the call's argument values.
    - `assigns`, a dict K -> local index (or iterable of them): the locals
      that (assign K) writes, which F.5.4 needs before any value is known.

    A callable is called only for ticks of the trace: in the evaluation at
    a cut, an occurrence after the cut is free and its callable is not
    called (the matches that end by the cut are taken from the whole trace,
    and depend only on ticks up to their end).

    With `predicates` or `items` given, every entry has a key "calls" after
    the others: a list of [tick, K, record], sorted by (tick, K,
    repr(record)), with one element per distinct (K, tick, context) that
    fires in the attempt (so two contexts can give equal elements). For a
    property, an attempt's calls are on its entry. For a sequence, the
    match entries have "calls": [], and the calls of the attempt that
    starts at k come in one entry {"start": k, "outcome": "calls", "tick":
    None, "calls": [...]} before its matches, present only when that list
    is not empty; they stop before the first disabled tick from k. Calls
    inside detector sequences are not reported.
    """
    return _evaluate(program_text, trace, disable, predicates=predicates, items=items,
                     assigns=assigns)


# --------------------------------------------------------- several clocks
# Annex F gives a clocked program its meaning by rewriting it to one without
# clocks, which is then evaluated at every instant (F.5.1). rewrite_clocks()
# carries that out. A Boolean b on clock c waits for the clock,
# (!c[*0:$] ##1 c && b), and what is written with `1` or b first takes its
# derived form (F.3.4). The property operators that begin operands at ticks are
# written with |-> and #-# from the next tick of c, and with `implies`, so that
# their vacuity stays that of 16.14.8 at the ticks of c.


def rewrite_clocks(program_text, first):
    """Rewrites a program with clocks (F.5.1).

    Besides the grammar above, a program has (clk N X): X is on clock N; what
    is in no clk is on clock 0. (aaccept K P) and (areject K P) are accept_on
    and reject_on, whose condition is read at every instant, also one at which
    no clock ticks (16.12.14); the instants are then the time steps.
    Predicates below `first` are the program's own.
    Returns the program without clocks and the columns that its new
    predicates, first and up, need at each instant: ("off", c), clock c does
    not tick; ("on", c, k), it ticks and predicate k holds; ("on_not", c, k),
    it ticks and k does not hold; ("tick", c), it ticks."""
    columns = {}

    def column(*key):
        return columns.setdefault(key, first + len(columns))

    def leaf(c, *key):
        return f"(wait {column('off', c)} {column(*key)})"

    def tick(c):
        return leaf(c, "tick", c)

    def ticks(c, lo, hi):
        """`1` on clock c, from lo to hi times."""
        return f"(rep {lo} {hi} {tick(c)})"

    def goto(c, lo, hi, k):  # b[->1] is !b[*0:$] ##1 b (F.3.4.2.3)
        one = f"(delay 1 1 (rep 0 $ {leaf(c, 'on_not', c, k)}) {leaf(c, 'on', c, k)})"
        return f"(rep {lo} {hi} {one})"

    def seq(n, c):
        if n == "true" or n == ["true"]:
            return tick(c)
        op, *args = n
        if op == "clk":
            return seq(args[1], int(args[0]))
        if op == "b":
            return leaf(c, "on", c, int(args[0]))
        if op == "delay":
            lo, hi, left, right = args
            x, y = seq(left, c), seq(right, c)
            parts = [f"(delay 0 0 {x} {y})"] if lo == "0" else []
            if hi != "0":
                least = max(int(lo), 1) - 1
                most = "$" if hi == "$" else int(hi) - 1
                gap = x if most == 0 else f"(delay 1 1 {x} {ticks(c, least, most)})"
                parts.append(f"(delay 1 1 {gap} {y})")
            return parts[0] if len(parts) == 1 else f"(or {parts[0]} {parts[1]})"
        if op == "rep":
            return f"(rep {args[0]} {args[1]} {seq(args[2], c)})"
        if op == "goto":
            return goto(c, *args[:2], int(args[2]))
        if op == "ncons":  # b[=m:n] is b[->m:n] ##1 !b[*0:$]
            k = int(args[2])
            return (f"(delay 1 1 {goto(c, args[0], args[1], k)}"
                    f" (rep 0 $ {leaf(c, 'on_not', c, k)}))")
        if op in ("and", "or", "isect"):
            return f"({op} {seq(args[0], c)} {seq(args[1], c)})"
        if op == "within":
            some = ticks(c, 0, "$")
            inner = f"(delay 1 1 (delay 1 1 {some} {seq(args[0], c)}) {some})"
            return f"(isect {inner} {seq(args[1], c)})"
        if op == "thru":
            held = f"(rep 0 $ {leaf(c, 'on', c, int(args[0]))})"
            return f"(isect {held} {seq(args[1], c)})"
        if op == "first":
            return f"(first {seq(args[0], c)})"
        if op in ("assign", "call"):
            return f"(delay 0 0 {tick(c)} ({op} {args[0]}))"
        if op == "scope":
            return f"(scope {args[0]} {args[1]} {seq(args[2], c)})"
        raise ProgramError(f"{op} has no clocked form")

    def after(c, n, body, strong):
        """body at the tick of c that is n ticks after the next one."""
        return f"({'fol' if strong else 'ovl'} {ticks(c, n + 1, n + 1)} {body})"

    def chain(c, lo, hi, body, word, strong):
        """pand or por of body at the ticks lo to hi."""
        text = after(c, hi, body, strong)
        for n in range(hi - 1, lo - 1, -1):
            text = f"({word} {after(c, n, body, strong)} {text})"
        return text

    def at_tick(c, body):  # c implies body
        return f"(implies (weak (b {column('tick', c)})) {body})"

    def at_tick_too(c, body):  # c and body
        return f"(not {at_tick(c, f'(not {body})')})"

    def prop(n, c):
        op, *args = n
        if op == "clk":
            return prop(args[1], int(args[0]))
        if op in ("weak", "strong"):
            return f"({op} {seq(args[0], c)})"
        if op == "not":
            return f"(not {prop(args[0], c)})"
        if op in ("pand", "por", "implies", "iff"):
            return f"({op} {prop(args[0], c)} {prop(args[1], c)})"
        if op in ("ovl", "novl", "fol", "nfol"):
            return f"({op} {seq(args[0], c)} {prop(args[1], c)})"
        if op in ("if", "ifelse"):  # q begins where b is read (16.13.2)
            k = int(args[0])
            text = f"(ovl {leaf(c, 'on', c, k)} {prop(args[1], c)})"
            if op == "if":
                return text
            return f"(pand {text} (ovl {leaf(c, 'on_not', c, k)} {prop(args[2], c)}))"
        if op in ("next", "snext"):
            return after(c, int(args[0]), prop(args[1], c), op == "snext")
        if op in ("always", "salways", "event", "sevent"):
            lo, hi, body = args[0], args[1], prop(args[2], c)
            every = op.endswith("always")
            strong = op.startswith("s")
            if hi != "$":
                return chain(c, int(lo), int(hi), body, "pand" if every else "por", strong)
            rest = (f"(always 0 $ {at_tick(c, body)})" if every
                    else f"(sevent 0 $ {at_tick_too(c, body)})")
            return rest if lo == "0" else after(c, int(lo), rest, strong)
        if op in ("until", "suntil", "untilw", "suntilw"):
            left, right = prop(args[0], c), prop(args[1], c)
            if op.endswith("w"):  # p until (p and q)
                right = f"(pand {left} {right})"
            word = "suntil" if op.startswith("s") else "until"
            return f"({word} {at_tick(c, left)} {at_tick_too(c, right)})"
        if op in ("accept", "reject"):
            return f"({op} {column('on', c, int(args[0]))} {prop(args[1], c)})"
        if op in ("aaccept", "areject"):
            return f"({op[1:]} {args[0]} {prop(args[1], c)})"
        if op == "prop":
            return f"(prop {args[0]} {prop(args[1], c)})"
        if op == "rec":
            return f"(rec {args[0]})"
        raise ProgramError(f"{op} has no clocked form")

    tokens = program_text.replace("(", " ( ").replace(")", " ) ").split()
    tree, pos = _read(tokens, 0)
    if pos != len(tokens):
        raise ProgramError("text after the end of the program")
    inner = tree
    while inner[0] == "clk":
        inner = inner[2]
    text = (seq if inner == "true" or inner[0] in SEQUENCE_OPS else prop)(tree, 0)
    parse(text)
    return text, list(columns)


def clocked_trace(trace, ticks, columns):
    """The rows of a trace with the columns of rewrite_clocks(); ticks[t] is
    the set of the clocks that tick at instant t."""
    def value(column, row, now):
        kind, clock, *k = column
        if kind == "off":
            return clock not in now
        return clock in now and (kind == "tick" or bool(row[k[0]]) == (kind == "on"))

    return [list(row) + [value(column, row, now) for column in columns]
            for row, now in zip(trace, ticks)]


# ------------------------------------------------------ match multiplicity
# 16.9 counts matches with multiplicity where it gives examples (16.9.5: and,
# 16.9.7: or, 16.9.8: first_match), and 16.14.3 runs the pass statement of
# `cover sequence` for each match; Annex F has sets of ends only. The reading
# of UNSPECIFIED_BEHAVIOR L18: a match is one way the operators match, so a
# Boolean or `true` matches once; a concatenation (##m, including ##0) once
# for each pair of operand matches that join; `or` once for each match of
# each operand; `and` and `intersect` once for each pair of operand matches
# (ending together for intersect); `within` once for each pair of a match of
# the outer sequence and a match of the inner one inside it; `throughout`
# once for each match of its sequence while the condition holds;
# `first_match` once for each match of its operand that ends with the
# earliest; a repetition once for each way to split its match into nonempty
# iterations, a number of them below the least count allowed only when the
# operand can match the empty sequence, which fills the rest once; `->` and
# `=` once for each end. Matches are counted on a whole trace, with no locals.


class _Counts:
    def __init__(self, trace):
        self.trace = trace
        self.horizon = len(trace)
        self.memo = {}

    def ends(self, node, s):
        """{end tick: number of matches} of node started at tick s; an empty
        match ends at s - 1."""
        key = (node.uid, s)
        hit = self.memo.get(key)
        if hit is None:
            hit = self._ends(node, s) if s <= self.horizon else {}
            self.memo[key] = hit
        return hit

    def _holds(self, k, t):
        return t < self.horizon and bool(self.trace[t][k])

    def _ends(self, node, s):
        op, a = node.op, node.args
        H = self.horizon
        out = {}

        def add(e, n):
            if n:
                out[e] = out.get(e, 0) + n
        if op == "true":
            if s < H:
                add(s, 1)
        elif op == "b":
            if self._holds(a[0], s):
                add(s, 1)
        elif op == "delay":
            lo, hi, first, second = a
            for j, n1 in self.ends(first, s).items():
                if lo == 0 and j >= s:
                    for e, n2 in self.ends(second, j).items():
                        if e >= j:
                            add(e, n1 * n2)
                top = H - j if hi is None else min(hi, H - j)
                for m in range(max(lo, 1), top + 1):
                    for e, n2 in self.ends(second, j + m).items():
                        add(e, n1 * n2)
        elif op == "rep":
            lo, hi, sub = a
            empty = self._nullable(sub)
            level = {s - 1: 1}
            count = 0
            while level and (hi is None or count <= hi):
                if count >= lo or empty:
                    for e, n in level.items():
                        add(e, n)
                if hi is not None and count == hi:
                    break
                nxt = {}
                for e, n in level.items():
                    for f, m in self.ends(sub, e + 1).items():
                        if f > e:
                            nxt[f] = nxt.get(f, 0) + n * m
                level = nxt
                count += 1
        elif op in ("goto", "ncons"):
            lo, hi, k = a
            ry, _ = (_goto_ends if op == "goto" else _ncons_ends)(
                lo, hi, s, H, lambda t: (self._holds(k, t),) * 2)
            for e in _ends_of(ry):
                add(e, 1)
        elif op == "wait":
            for e in _ends_of(_wait_ends(s, H, lambda t: (self._holds(a[0], t),) * 2,
                                         lambda t: (self._holds(a[1], t),) * 2)[0]):
                add(e, 1)
        elif op in ("or", "isect", "and"):
            x, y = self.ends(a[0], s), self.ends(a[1], s)
            for e1, n1 in x.items():
                if op == "or":
                    add(e1, n1)
                for e2, n2 in y.items():
                    if op == "and":
                        add(max(e1, e2), n1 * n2)
                    elif op == "isect" and e1 == e2:
                        add(e1, n1 * n2)
            if op == "or":
                for e2, n2 in y.items():
                    add(e2, n2)
        elif op == "within":
            inner, outer = a
            for e2, n2 in self.ends(outer, s).items():
                for t in range(s, e2 + 2):
                    for e1, n1 in self.ends(inner, t).items():
                        if e1 <= e2:
                            add(e2, n1 * n2)
        elif op == "thru":
            k, sub = a
            for e, n in self.ends(sub, s).items():
                if all(self._holds(k, t) for t in range(s, e + 1)):
                    add(e, n)
        elif op == "first":
            x = self.ends(a[0], s)
            if x:
                e = min(x)
                add(e, x[e])
        else:
            raise ProgramError(f"match counts do not take {op}")
        return out

    def _nullable(self, node):
        # Whether the sequence can match the empty sequence on any trace.
        op, a = node.op, node.args
        if op in ("true", "wait", "b"):
            return False
        if op == "delay":
            # Only through ##1 (or the ##1 of ##[0:n]) between two empty
            # matches; ##0 joins two nonempty ones (16.9.2.1).
            return (a[0] <= 1 and (a[1] is None or a[1] >= 1) and self._nullable(a[2])
                    and self._nullable(a[3]))
        if op == "rep":
            return a[0] == 0 or self._nullable(a[2])
        if op in ("goto", "ncons"):
            return a[0] == 0
        if op == "or":
            return self._nullable(a[0]) or self._nullable(a[1])
        if op in ("and", "isect"):
            return self._nullable(a[0]) and self._nullable(a[1])
        if op == "within":
            return self._nullable(a[0]) and self._nullable(a[1])
        if op == "thru":
            return self._nullable(a[1])
        if op == "first":
            return self._nullable(a[0])
        raise ProgramError(f"match counts do not take {op}")


def match_counts(program_text, trace):
    """{(start, end): number of nonempty matches} of a sequence program
    without locals on a whole trace, with the multiplicity of L18."""
    root = parse(program_text)
    if not root.is_sequence:
        raise ProgramError("match counts take a sequence")
    counter = _Counts(trace)
    out = {}
    for s in range(len(trace)):
        for e, n in counter.ends(root, s).items():
            if e >= s:
                out[(s, e)] = n
    return out


def main():
    if len(sys.argv) > 1:
        print(__doc__.strip())
        return 0 if sys.argv[1] in ("-h", "--help") else 2
    try:
        cases = json.load(sys.stdin)
        if not isinstance(cases, list):
            raise ProgramError("the input must be a JSON array of cases")
        results = []
        for n, case in enumerate(cases):
            try:
                results.append(evaluate(case["program"], case["trace"], case.get("disable")))
            except (KeyError, TypeError, ProgramError) as err:
                raise ProgramError(f"case {n}: {err}") from err
    except (ValueError, ProgramError) as err:
        print(f"sva_oracle: {err}", file=sys.stderr)
        return 2
    json.dump(results, sys.stdout)
    sys.stdout.write("\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
