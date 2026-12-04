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
              (within S1 S2)  (thru K S)  (first S)
  properties  (weak S)  (strong S)  (not P)  (pand P Q)  (por P Q)
              (implies P Q)  (iff P Q)  (ovl S P)  (novl S P)  (fol S P)
              (nfol S P)  (if K P)  (ifelse K P Q)  (next N P)  (snext N P)
              (always M N P)  (salways M N P)  (event M N P)
              (sevent M N P)  (until P Q)  (suntil P Q)  (untilw P Q)
              (suntilw P Q)  (accept K P)  (reject K P)

`(delay M N S1 S2)` is S1 ##[M:N] S2 and a leading delay is written with
`true` as S1; `(rep M N S)` is S[*M:N]; `(goto M N K)` and `(ncons M N K)`
are the goto and nonconsecutive repetitions of predicate K; `(isect ...)` is
intersect, `(within S1 S2)` is S1 within S2, `(thru K S)` is K throughout S
and `(first S)` is first_match. `ovl`, `novl`, `fol` and `nfol` are |->,
|=>, #-# and #=#; `next`/`snext` are nexttime[N]/s_nexttime[N]; `always`,
`salways`, `event` and `sevent` are always, s_always, eventually and
s_eventually over [M:N]; `untilw` is until_with; `accept`/`reject` are
sync_accept_on/sync_reject_on. A program whose root is a sequence is the
cover-sequence form.

Usage as a command: a JSON array of cases
  {"program": str, "trace": [[0/1, ...], ...], "disable": [0/1, ...] | null}
on standard input gives a JSON array of results (see evaluate()) on standard
output.
"""

import json
import sys

# Argument kinds: k predicate index, n non-negative integer, u non-negative
# integer or `$`, s sequence, p property.
SEQUENCE_OPS = {
    "b": "k", "true": "", "delay": "nuss", "rep": "nus", "goto": "nuk",
    "ncons": "nuk", "and": "ss", "or": "ss", "isect": "ss", "within": "ss",
    "thru": "ks", "first": "s",
}
PROPERTY_OPS = {
    "weak": "s", "strong": "s", "not": "p", "pand": "pp", "por": "pp",
    "implies": "pp", "iff": "pp", "ovl": "sp", "novl": "sp", "fol": "sp",
    "nfol": "sp", "if": "kp", "ifelse": "kpp", "next": "np", "snext": "np",
    "always": "nup", "salways": "nnp", "event": "nnp", "sevent": "nup",
    "until": "pp", "suntil": "pp", "untilw": "pp", "suntilw": "pp",
    "accept": "kp", "reject": "kp",
}
OUTCOMES = ("pass", "vacuous", "fail", "disabled", "pending")


class ProgramError(ValueError):
    """A program that does not follow the grammar, or a malformed case."""


class Node:
    """One operator of a parsed program."""

    __slots__ = ("op", "args", "uid", "is_sequence")

    def __init__(self, op, args, uid, is_sequence):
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

    def build(item, want):
        if isinstance(item, str):
            if item != "true":
                raise ProgramError(f"unexpected atom {item!r}")
            item = ["true"]
        if not item or not isinstance(item[0], str):
            raise ProgramError("an operator name must follow '('")
        op = item[0]
        if op in SEQUENCE_OPS:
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
            if kind in "kn":
                args.append(_number(value, False))
            elif kind == "u":
                args.append(_number(value, True))
            else:
                args.append(build(value, kind))
        if "nu" in spec or "nn" in spec:
            lo, hi = args[0], args[1]
            if hi is not None and lo > hi:
                raise ProgramError(f"{op}: the lower bound {lo} exceeds the upper bound {hi}")
        counter[0] += 1
        return Node(op, tuple(args), counter[0], is_sequence)

    return build(tree, None)


def _walk(node):
    yield node
    for a in node.args:
        if isinstance(a, Node):
            yield from _walk(a)


def _predicates(node):
    """The predicate indices that the program reads."""
    out = set()
    for n in _walk(node):
        spec = (SEQUENCE_OPS if n.is_sequence else PROPERTY_OPS)[n.op]
        for kind, value in zip(spec, n.args):
            if kind == "k":
                out.add(value)
    return out


def _bound(node):
    """A bound on how many further free ticks a sequence needs to end.

    If a sequence can end after a cut at all, it can end within this many
    ticks after the cut (or after its start, if that is later). The bound
    is at least the size of a nondeterministic automaton for the sequence,
    and the shortest word that a product of automata accepts is shorter
    than the product of their sizes, which covers and, intersect and within.
    """
    op, a = node.op, node.args
    if op in ("b", "true"):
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
            return self._goto(a[0], a[1], a[2], s)
        if op == "ncons":
            return self._ncons(a[0], a[1], a[2], s)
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

    def _goto(self, lo, hi, k, s):
        # 16.9.2: the predicate holds at the end tick, and the number of
        # ticks in [s, end] at which it holds is within [lo, hi]. Zero
        # occurrences is the empty match.
        ry = rm = _bit(s - 1) if lo == 0 else 0
        need = max(lo, 1)
        sure = possible = 0       # occurrences in [s, t - 1]
        for t in range(s, self.horizon):
            yes, may = self.holds(k, t)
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

    def _ncons(self, lo, hi, k, s):
        # 16.9.2: like goto, but the match may extend past the last
        # occurrence while the predicate does not hold: the number of ticks
        # in [s, end] at which it holds is within [lo, hi].
        ry = rm = _bit(s - 1) if lo == 0 else 0
        sure = possible = 0       # occurrences in [s, t]
        for t in range(s, self.horizon):
            yes, may = self.holds(k, t)
            sure += yes
            possible += may
            if possible >= lo and (hi is None or sure <= hi):
                rm |= _bit(t)
            if sure >= lo and (hi is None or possible <= hi):
                ry |= _bit(t)
            if hi is not None and sure > hi:
                break
        return ry, rm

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
        stop_yes = stop_may = None
        for t in range(s, self.horizon):
            sure, possible = self.holds(k, t)
            if stop_yes is None and not sure:
                stop_yes = t
            if not possible:
                stop_may = t
                break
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


class _Evaluator:
    def __init__(self, root, trace, horizon_scale=1, shortcut=True, check=False):
        self.root = root
        self.trace = trace
        self.n = len(trace)
        bounds = [_bound(n) for n in _walk(root) if n.is_sequence]
        self.slack = horizon_scale * max(bounds, default=1)
        self.real = _Matcher(trace, self.n - 1, self.n)
        self.cuts = {}
        self.values = {}
        self.decided = {}
        self.nonvacuity = {}
        self.decisions = {}
        self.shortcut = shortcut
        self.check = check

    # Sequences.

    def real_ends(self, seq, s):
        """End ticks of the matches of seq from s in the trace."""
        yes, may = self.real.ends(seq, s)
        if yes != may:
            raise AssertionError("a match set of the whole trace is not certain")
        return yes

    def can_end_after(self, seq, s, cut):
        """Whether seq from s can still end after cut, whatever follows it."""
        m = self.cuts.get(cut)
        if m is None:
            m = self.cuts[cut] = _Matcher(self.trace, cut, cut + 2 + self.slack)
        yes, may = m.ends(seq, s)
        if self.check:
            known = _at_most(cut)
            real = self.real_ends(seq, s) & known
            if yes & known != real or may & known != real:
                raise AssertionError("ends before the cut differ from the trace's")
        return (may >> (cut + 2)) != 0

    # Property values.

    def value(self, node, i, T):
        """V(node, i, T): True, False or None (pending)."""
        if i > T:
            return None
        if self.shortcut:
            hit = self.decided.get((node.uid, i))
            if hit is not None and hit[1] <= T:
                return hit[0]
        key = (node.uid, i, T)
        if key in self.values:
            return self.values[key]
        v = self._value(node, i, T)
        self.values[key] = v
        if v is not None:
            hit = self.decided.get((node.uid, i))
            if hit is None or T < hit[1]:
                self.decided[(node.uid, i)] = (v, T)
        return v

    def _points(self, node, i, T):
        """Start ticks of the consequent from the antecedent's ends up to T.

        For |-> and #-# an empty match of the antecedent does not count
        (16.12.7; F.5.3.1 asks for a nonempty prefix). For |=> and #=# the
        consequent starts one tick after each end, and an empty match starts
        it at the attempt's own tick (16.12.7, 16.12.9, F.3.4.3.3).
        """
        ends = self.real_ends(node.args[0], i)
        if node.op in ("novl", "nfol"):
            return [j + 1 for j in _ends_of(ends) if j <= T]
        return [j for j in _ends_of(ends) if i <= j <= T]

    def _value(self, node, i, T):
        op, a = node.op, node.args
        if op in ("weak", "strong"):
            # 16.12.2, F.5.3.1: a nonempty match decides true; with none,
            # the attempt fails once no match can end later.
            if self.real_ends(a[0], i) & _at_least(i) & _at_most(T):
                return True
            return None if self.can_end_after(a[0], i, T) else False
        if op == "not":
            return _not(self.value(a[0], i, T))
        if op == "pand":
            return _and(self.value(a[0], i, T), self.value(a[1], i, T))
        if op == "por":
            return _or(self.value(a[0], i, T), self.value(a[1], i, T))
        if op == "implies":
            return _or(_not(self.value(a[0], i, T)), self.value(a[1], i, T))
        if op == "iff":
            v0, v1 = self.value(a[0], i, T), self.value(a[1], i, T)
            return None if v0 is None or v1 is None else v0 == v1
        if op in ("ovl", "novl", "fol", "nfol"):
            vals = [self.value(a[1], p, T) for p in self._points(node, i, T)]
            # 16.12.7: every end point's consequent holds; 16.12.9: some end
            # point's consequent holds. `decisive` settles it on its own.
            decisive = op in ("fol", "nfol")
            if decisive in vals:
                return decisive
            if self.can_end_after(a[0], i, T) or None in vals:
                return None
            return not decisive
        if op == "if":
            return self.value(a[1], i, T) if self.trace[i][a[0]] else True
        if op == "ifelse":
            return self.value(a[1] if self.trace[i][a[0]] else a[2], i, T)
        if op in ("next", "snext"):
            return self.value(a[1], i + a[0], T)
        if op in ("always", "salways"):
            return self._all(a[2], i + a[0], None if a[1] is None else i + a[1], T)
        if op in ("event", "sevent"):
            return _not(self._all(a[2], i + a[0], None if a[1] is None else i + a[1], T,
                                  negate=True))
        if op in ("until", "suntil"):
            # 16.12.12: U(k) = Q(k) or (P(k) and U(k + 1)).
            u = None
            for k in range(T, i - 1, -1):
                u = _or(self.value(a[1], k, T), _and(self.value(a[0], k, T), u))
            return u
        if op in ("untilw", "suntilw"):
            # 16.12.12: W(k) = P(k) and (Q(k) or W(k + 1)).
            w = None
            for k in range(T, i - 1, -1):
                w = _and(self.value(a[0], k, T), _or(self.value(a[1], k, T), w))
            return w
        if op in ("accept", "reject"):
            # 16.12.14, F.5.3.1: the abort condition at a clock tick decides
            # the attempt unless the operand was decided before that tick
            # (an abort at the tick where the operand ends takes precedence).
            hit = next((t for t in range(i, T + 1) if self.trace[t][a[0]]), None)
            if hit is None:
                return self.value(a[1], i, T)
            before = self.value(a[1], i, hit - 1)
            if before is not None:
                return before
            return op == "accept"
        raise AssertionError(op)

    def _all(self, prop, lo, hi, T, negate=False):
        """Kleene conjunction of prop (or its negation) over ticks [lo, hi]."""
        result = True
        last = T if hi is None else min(hi, T)
        for k in range(lo, last + 1):
            v = self.value(prop, k, T)
            if negate:
                v = _not(v)
            if v is False:
                return False
            if v is None:
                result = None
        if hi is None or hi > T:
            return None
        return result

    def decision(self, node, i, limit):
        """The first cut in [i, limit] at which the attempt is decided."""
        for t in range(i, limit + 1):
            if self.value(node, i, t) is not None:
                return t
        return None

    # Vacuity (16.14.8), judged at the cut d. A sub-attempt holds only if its
    # value at d is True and fails only if it is False; one that has not
    # started by d is vacuous.

    def nonvacuous(self, node, i, d):
        if i > d:
            return False
        key = (node.uid, i, d)
        hit = self.nonvacuity.get(key)
        if hit is None:
            hit = self.nonvacuity[key] = self._nonvacuous(node, i, d)
        return hit

    def _nonvacuous(self, node, i, d):
        op, a = node.op, node.args
        nv, val = self.nonvacuous, self.value
        if op in ("weak", "strong"):                      # a), b), c)
            return True
        if op == "not":                                   # d)
            return nv(a[0], i, d)
        if op in ("pand", "por", "iff"):                  # e), f), aa)
            return nv(a[0], i, d) or nv(a[1], i, d)
        if op == "implies":                               # z)
            return val(a[0], i, d) is True and nv(a[0], i, d) and nv(a[1], i, d)
        if op in ("ovl", "novl", "fol", "nfol"):          # h), j), k)
            return any(nv(a[1], p, d) for p in self._points(node, i, d))
        if op == "if":                                    # g)
            return bool(self.trace[i][a[0]]) and nv(a[1], i, d)
        if op == "ifelse":                                # g)
            return nv(a[1] if self.trace[i][a[0]] else a[2], i, d)
        if op in ("next", "snext"):                       # l), m), n), o)
            return nv(a[1], i + a[0], d)
        if op in ("always", "salways", "event", "sevent"):  # p) to u)
            lo = i + a[0]
            hi = d if a[1] is None else min(i + a[1], d)
            # always: no prior tick fails; eventually: no prior tick holds.
            stop = op in ("event", "sevent")
            for k in range(lo, hi + 1):
                if nv(a[2], k, d):
                    return True
                if val(a[2], k, d) is stop:
                    return False
            return False
        if op in ("until", "suntil", "untilw", "suntilw"):  # v), w), x), y)
            either = op in ("until", "suntil")
            for k in range(i, d + 1):
                if nv(a[0], k, d) or (either and nv(a[1], k, d)):
                    return True
                if val(a[1], k, d) is True or val(a[0], k, d) is not True:
                    return False
            return False
        if op in ("accept", "reject"):                    # ad), ae)
            # The abort condition must not hold at any clock tick of the
            # attempt, which ends when the abort property is decided.
            if not nv(a[1], i, d):
                return False
            end = self.decision(node, i, d)
            last = d if end is None else end
            return not any(self.trace[t][a[0]] for t in range(i, last + 1))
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
        for e in _ends_of(self.real_ends(self.root, k) & _at_least(k)):
            if not any(disable[k:e + 1]):
                out.append({"start": k, "outcome": "match", "tick": e})
        return out


def _normalize(program_text, trace, disable):
    root = parse(program_text)
    if not isinstance(trace, list):
        raise ProgramError("the trace must be a list of ticks")
    rows = []
    width = max(_predicates(root), default=-1) + 1
    for t, tick in enumerate(trace):
        if not isinstance(tick, (list, tuple)) or len(tick) < width:
            raise ProgramError(f"tick {t} must be a list of at least {width} values")
        rows.append(tuple(bool(v) for v in tick))
    if disable is None:
        flags = [False] * len(rows)
    else:
        if len(disable) != len(rows):
            raise ProgramError("the disable list must have one value per tick")
        flags = [bool(v) for v in disable]
    return root, rows, flags


def _evaluate(program_text, trace, disable=None, horizon_scale=1, shortcut=True, check=False):
    root, rows, flags = _normalize(program_text, trace, disable)
    ev = _Evaluator(root, rows, horizon_scale, shortcut, check)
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


def evaluate(program_text, trace, disable=None):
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
    which it is disabled.
    """
    return _evaluate(program_text, trace, disable)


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
