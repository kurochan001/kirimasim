#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The matrix of the bin forms of P5.5 slice 1 (ASSERTION_COVERAGE_SPEC, "Bin
forms of P5.5"): bin form x point type x way of sampling x point guard.
A second set of cells has points of 70 bits, of which the kernel gets the
sets that a value is in (SIR_SPEC.md, "Bins the kernel matches"): the top four
bits are the value of the model, and the others are the same in every sample
and in every bin, so that the order and the counts are those of the model.

Each cell is a covergroup with one coverpoint. The model below is written
from IEEE 1800-2023 19.5 and shares no code with kirimasim: it lays out the
bins a declaration defines (19.5.1 to 19.5.7) and counts the hits that a
sequence of samples gives them, matching transitions by backtracking over the
samples as 19.5.2 describes them. tests/cli/run_coverage_bin_forms.py runs the
cells and compares the coverage file and get_inst_coverage with the model.

Run with --write DIR to write the design and the expected counts for
inspection; the test generates them itself."""

import argparse
import json
import math
import random
from dataclasses import dataclass, field
from pathlib import Path

WIDTH = 4
# The bits below the model's four of a wide point.
LOW = 66
LOW_BITS = format(0x2_0000_0000_0000_0005, f"0{LOW}b")
WIDE_TYPES = {
    "wide_u2": ("bit [69:0]", False, False),
    "wide_s4": ("logic signed [69:0]", True, True),
}
TYPES = {
    "u2": ("bit [3:0]", False, False),
    "s4": ("logic signed [3:0]", True, True),
    "u4": ("logic [3:0]", False, True),
}


# --- Values -------------------------------------------------------------

@dataclass(frozen=True)
class Kind:
    signed: bool
    four: bool
    wide: bool = False

    def value(self, k):
        """The k-th smallest value of the type, k in 0..15."""
        return k - 8 if self.signed else k

    def bits(self, v):
        return format(v & 15, "04b")

    def number(self, bits):
        n = int(bits, 2)
        return n - 16 if self.signed and n >= 8 else n

    def literal(self, v):
        if self.wide:
            return f"70'{'s' if self.signed else ''}b{self.bits(v)}{LOW_BITS}"
        return f"{v}" if v >= 0 else f"-{-v}"

    def pattern(self, bits):
        return f"70'b{bits}{LOW_BITS}" if self.wide else f"4'b{bits}"

    def domain(self):
        return [self.value(k) for k in range(16)]


def known(sample):
    return all(c in "01" for c in sample)


# An entry: ("v", value), ("r", lo, hi), ("w", pattern) or ("x", bits with x).
def entry_matches(kind, entry, sample):
    if entry[0] == "x":
        return sample == entry[1]
    if not known(sample):
        return False
    if entry[0] == "w":
        return all(p in "xz?" or p == s for p, s in zip(entry[1], sample))
    v = kind.number(sample)
    if entry[0] == "v":
        return v == entry[1]
    return entry[1] <= v <= entry[2]


def entry_members(kind, entry):
    """The values of an entry in order; patterns in increasing raw value."""
    if entry[0] == "v":
        return [entry[1]]
    if entry[0] == "r":
        return list(range(entry[1], entry[2] + 1))
    if entry[0] == "x":
        return [entry[1]]
    raw = [n for n in range(16)
           if all(p in "xz?" or p == b for p, b in zip(entry[1], format(n, "04b")))]
    return [kind.number(format(n, "04b")) for n in raw]


def entry_sv(kind, entry):
    if entry[0] == "v":
        return kind.literal(entry[1])
    if entry[0] == "r":
        return f"[{kind.literal(entry[1])}:{kind.literal(entry[2])}]"
    return kind.pattern(entry[1])


def value_key(v):
    """Members are ints or bit strings with x; one set holds both."""
    return v


def member_matches(kind, member, sample):
    if isinstance(member, str):
        return sample == member
    return known(sample) and kind.number(sample) == member


# --- Bins ---------------------------------------------------------------

@dataclass
class Values:
    name: str
    entries: list = field(default_factory=list)
    array: object = None  # None, "open" or N
    role: str = "bins"  # bins, ignore_bins, illegal_bins
    wildcard: bool = False
    # Of a with clause: its text with a place for a value, the value, its type
    # when it is passed, and a python predicate of a member.
    with_: tuple = None
    over_point: bool = False  # `cp with (...)`
    set_: list = None  # values of a localparam array
    iff: bool = False


@dataclass
class Default:
    name: str
    array: object = None
    role: str = "bins"
    iff: bool = False
    sequence: bool = False


@dataclass
class Trans:
    name: str
    # alternatives of steps: (entries, repetition) with repetition None,
    # ("*", m, n), ("->", m, n) or ("=", m, n)
    alternatives: list = field(default_factory=list)
    array: bool = False
    role: str = "bins"
    wildcard: bool = False
    iff: bool = False


class Written:
    """The values of a cell's bins as the source writes them."""

    def __init__(self, kind):
        self.kind = kind

    def entry(self, entry):
        return entry_sv(self.kind, entry)

    def size(self, n):
        return str(n)

    def set_(self, name, _):
        return name  # of a parameter

    def clause(self, with_):
        return with_[0].format(with_[1])


class Passed(Written):
    """The same values in names, which each construction reads: values and
    bounds, patterns, sets, sizes and repetitions. An entry with x stays as it
    is, since x bits that an expression computes take no part (19.5.7)."""

    def __init__(self, kind, type_name):
        super().__init__(kind)
        self.type_name = type_name
        self.names = {}  # (type, value): name

    def name(self, type_name, value):
        return self.names.setdefault((type_name, value), f"p{len(self.names)}")

    def value(self, v):
        # Wider than the point, or of its type.
        return self.name("int" if v % 2 else self.type_name, self.kind.literal(v))

    def entry(self, entry):
        if entry[0] == "v":
            return self.value(entry[1])
        if entry[0] == "r":
            return f"[{self.value(entry[1])}:{self.value(entry[2])}]"
        if entry[0] == "w":
            return self.name("logic [3:0]", self.kind.pattern(entry[1]))
        return super().entry(entry)

    def size(self, n):
        return self.name("byte", str(n))

    def set_(self, name, values):
        # A queue, a dynamic array or a fixed one.
        dimension = ("[$]", "[]", f"[{len(values)}]")[len(self.names) % 3]
        return self.name(f"int {{}}{dimension}", "'{" + ", ".join(map(str, values)) + "}")

    def clause(self, with_):
        return with_[0].format(self.name(with_[2], with_[1]))


def declared(type_name, name):
    return type_name.format(name) if "{}" in type_name else f"{type_name} {name}"


def bins_sv(kind, bins, cell, written=None):
    written = written or Written(kind)
    lines = []
    for n, b in enumerate(bins):
        prefix = "wildcard " if getattr(b, "wildcard", False) else ""
        array = "" if not b.array else "[]" if b.array in ("open", True) else \
            f"[{written.size(b.array)}]"
        guard = f" iff (en_{cell})" if b.iff else ""
        if isinstance(b, Default):
            rhs = "default sequence" if b.sequence else "default"
        elif isinstance(b, Trans):
            alts = []
            for alternative in b.alternatives:
                steps = []
                for entries, rep in alternative:
                    text = ", ".join(written.entry(e) for e in entries)
                    if rep:
                        op, m, n = rep[0], written.size(rep[1]), written.size(rep[2])
                        text += f" [{op}{m}]" if m == n else f" [{op}{m}:{n}]"
                    steps.append(text)
                alts.append("(" + " => ".join(steps) + ")")
            rhs = ", ".join(alts)
        elif b.set_ is not None:
            rhs = written.set_(f"SET_{cell}_{b.name}", b.set_)
        elif b.over_point:
            rhs = f"cp with ({written.clause(b.with_)})"
        else:
            # Beside a with clause, both, the values or the clause are passed.
            constant = Written(kind)
            values = constant if b.with_ and n % 3 == 2 else written
            rhs = "{" + ", ".join(values.entry(e) for e in b.entries) + "}"
            if b.with_:
                rhs += f" with ({(constant if n % 3 == 1 else written).clause(b.with_)})"
        lines.append(f"{prefix}{b.role} {b.name}{array} = {rhs}{guard};")
    return lines


def distribute(members, n):
    count = min(n, len(members))
    if count == 0:
        return []
    per = len(members) // count
    return [members[i * per: len(members) if i + 1 == count else (i + 1) * per] for i in range(count)]


def layout(kind, bins):
    """The point's bins (19.5.1 to 19.5.6): value bins as member lists,
    transition bins, default bins; and the exclusions."""
    values, illegal, excluded, declared = [], [], [], []
    for b in bins:
        if not isinstance(b, Values):
            continue
        if b.set_ is not None:
            members = list(b.set_)
            entries = [("v", v) for v in members]
        else:
            entries = list(b.entries)
            if b.over_point:
                entries = [("r", kind.value(0), kind.value(15))]
            members = [m for e in entries for m in entry_members(kind, e)]
        if b.with_:
            members = [m for m in members if b.with_[3](m)]
            entries = [("v", m) for m in members]
        guard = b.iff
        if b.role != "bins":
            sets = [m for m in members]
            excluded.extend(sets)
            declared.extend(m for m in sets if not isinstance(m, str))
            if b.role == "illegal_bins":
                illegal.append((b.name, sets, guard))
            continue
        declared.extend(m for m in members if not isinstance(m, str))
        if b.array == "open":
            seen = []
            for m in members:
                if m not in seen:
                    seen.append(m)
            values.extend(([m], guard) for m in seen)
        elif b.array:
            values.extend((part, guard) for part in distribute(members, b.array))
        else:
            # A single bin keeps its entries: a wildcard pattern there takes
            # only known samples, which its members are.
            values.append((members, guard))
    # Exclusion after distribution (19.5.5, 19.5.6); empty bins go.
    gone = set(excluded)
    values = [([m for m in members if m not in gone], g) for members, g in values]
    values = [(members, g) for members, g in values if members]
    transitions = [b for b in bins if isinstance(b, Trans)]
    defaults = []
    for b in bins:
        if not isinstance(b, Default):
            continue
        if b.sequence:
            # An illegal one counts nothing; its transition is an error (19.5.6).
            form = "illegal sequence" if b.role == "illegal_bins" else "sequence"
            defaults.append((form, None, b.iff, b.name))
            continue
        outside = [v for v in kind.domain() if v not in declared]
        if b.role == "illegal_bins":
            defaults.append(("illegal", outside, b.iff, b.name))
        elif b.array == "open":
            defaults.extend(("bin", [v], b.iff, b.name) for v in outside)
        elif b.array:
            defaults.extend(("bin", part, b.iff, b.name) for part in distribute(outside, b.array))
        else:
            defaults.append(("bin", outside, b.iff, b.name))
    return values, illegal, transitions, defaults


def expand_transitions(kind, t):
    """A transition bin array: one bin per sequence of values (19.5.2)."""
    if not t.array:
        return [t.alternatives]
    out = []
    for alternative in t.alternatives:
        sequences = [[]]
        for entries, rep in alternative:
            values = []
            for e in entries:
                for m in entry_members(kind, e):
                    if m not in values:
                        values.append(m)
            low, high = (1, 1) if rep is None else (rep[1], rep[2])
            grown = []
            for prefix in sequences:
                partial = [prefix]
                for c in range(1, high + 1):
                    partial = [p + [v] for p in partial for v in values]
                    if c >= low:
                        grown.extend(partial)
            sequences = grown
        for seq in sequences:
            out.append([[([("x", v) if isinstance(v, str) else ("v", v)], None) for v in seq]])
    return out


def step_matches(kind, entries, sample):
    return any(entry_matches(kind, e, sample) for e in entries)


def run_alternative(kind, alternative, trace, start):
    """Backtracking over 19.5.2: the ends of full matches that begin at
    `start` with a sample of the first item, and whether some partial match
    would read a sample after the trace."""
    ends, alive = set(), [False]
    n = len(trace)

    def step(i, pos, first):
        if i == len(alternative):
            ends.add(pos - 1)
            return
        entries, rep = alternative[i]
        op, low, high = ("*", 1, 1) if rep is None else rep
        if op == "*":
            p = pos
            for c in range(1, high + 1):
                if p == n:
                    alive[0] = True
                    return
                if not step_matches(kind, entries, trace[p]):
                    return
                p += 1
                if c >= low:
                    step(i + 1, p, False)
            return

        def occurrences(p, c):
            if c >= low:
                step(i + 1, p, False)
                if op == "=":
                    q = p
                    while True:
                        if q == n:
                            alive[0] = True
                            break
                        if step_matches(kind, entries, trace[q]):
                            break
                        q += 1
                        step(i + 1, q, False)
            if c == high:
                return
            q = p
            if first and c == 0:
                if step_matches(kind, entries, trace[q]):
                    occurrences(q + 1, 1)
                return
            while True:
                if q == n:
                    alive[0] = True
                    return
                if step_matches(kind, entries, trace[q]):
                    occurrences(q + 1, c + 1)
                    return
                q += 1

        occurrences(pos, 0)

    step(0, start, True)
    return ends, alive[0]


def count(kind, bins, samples):
    """The hits of each counted bin, then of each default bin, for samples
    of (value bits, point guard, bin guard). Returns (counted, defaults,
    error) where error names an illegal bin that stopped the run."""
    values, illegal, transitions, defaults = layout(kind, bins)
    counted_t = [t for t in transitions if t.role == "bins"]
    excluded_t = [t for t in transitions if t.role != "bins"]
    expanded = [(t, alts) for t in counted_t for alts in expand_transitions(kind, t)]
    hits = [0] * (len(values) + len(expanded))
    dhits = [0] * sum(1 for d in defaults if not d[0].startswith("illegal"))
    trace, guards = [], []
    stopped = False
    for value, point_guard, bin_guard in samples:
        # stop() ends the attempts of transitions; samples until start() are
        # not taken.
        if value in ("stop", "start"):
            stopped = value == "stop"
            if stopped:
                trace, guards = [], []
            continue
        if stopped or not point_guard:
            continue
        for name, members, g in illegal:
            if (not g or bin_guard) and any(member_matches(kind, m, value) for m in members):
                return hits, dhits, name
        trace.append(value)
        guards.append(bin_guard)
        k = len(trace) - 1
        for i, (members, g) in enumerate(values):
            if (not g or bin_guard) and any(member_matches(kind, m, value) for m in members):
                hits[i] += 1
        # Every match of each transition bin that ends here.
        def matches(alternatives, until):
            found = []
            for s in range(until + 1):
                for alternative in alternatives:
                    ends, _ = run_alternative(kind, alternative, trace[:until + 1], s)
                    found.extend((s, e) for e in ends)
            return found
        excluded_matches = []
        ended = False
        for t in excluded_t:
            ms = matches(t.alternatives, k)
            excluded_matches.extend(ms)
            if any(e == k for _, e in ms):
                ended = True
                if t.role == "illegal_bins" and (not t.iff or bin_guard):
                    return hits, dhits, t.name
        for j, (t, alternatives) in enumerate(expanded):
            ends_here = [s for s, e in matches(alternatives, k) if e == k]
            if ends_here:
                ended = True
            kept = [s for s in ends_here
                    if not any(s <= s2 and e2 <= k for s2, e2 in excluded_matches)]
            if kept and (not t.iff or bin_guard):
                hits[len(values) + j] += 1
        pending = False
        for t in transitions:
            for alts in expand_transitions(kind, t) if t.role == "bins" else [t.alternatives]:
                for s in range(k):
                    for alternative in alts:
                        if run_alternative(kind, alternative, trace[:k + 1], s)[1]:
                            pending = True
        d = 0
        for form, members, g, _ in defaults:
            if form == "illegal":
                if known(value) and (not g or bin_guard) and kind.number(value) in members:
                    return hits, dhits, _
                continue
            if form == "illegal sequence":
                if k > 0 and not ended and not pending and (not g or bin_guard):
                    return hits, dhits, _
                continue
            if form == "sequence":
                if k > 0 and not ended and not pending and (not g or bin_guard):
                    dhits[d] += 1
            elif known(value) and (not g or bin_guard) and kind.number(value) in members:
                dhits[d] += 1
            d += 1
    return hits, dhits, None


# --- Cells --------------------------------------------------------------

def forms(kind):
    v = kind.value
    mod3 = ("item % {} == 0", "3", "int", lambda x: math.fmod(x, 3) == 0)
    above = ("item > {}", kind.literal(v(4)), "int", lambda x: x > v(4))
    odd = ("item[0] == {}", "1'b1", "bit", lambda x: (x & 1) == 1)
    f = {
        "values": [Values("a", [("v", v(1)), ("r", v(3), v(5))]), Values("b", [("r", v(6), v(9))]),
                   Values("c", [("v", v(2)), ("r", v(10), v(11))], array="open"),
                   Values("d", [("v", v(12)), ("v", v(13)), ("v", v(14))], array=2)],
        "wildcard": [Values("w", [("w", "1??0")], wildcard=True),
                     Values("wa", [("w", "01?1")], array="open", wildcard=True)],
        "with_list": [Values("m", [("r", v(0), v(15))], array="open", with_=mod3),
                      Values("n", [("r", v(0), v(7))], with_=above),
                      Values("p", [("r", v(2), v(13))], array=3, with_=mod3)],
        "with_point": [Values("q", [], array="open", with_=odd, over_point=True),
                       Values("r", [], with_=above, over_point=True)],
        "set": [Values("s", set_=[v(4), v(9), v(4)]), Values("sa", set_=[v(4), v(9), v(4)], array="open"),
                Values("sf", set_=[v(1), v(2), v(3), v(5)], array=2)],
        "with_excluded": [Values("all", [("r", v(0), v(15))], array=4),
                          Values("i", [("r", v(0), v(15))], array="open", role="ignore_bins", with_=mod3),
                          Values("j", [("r", v(0), v(15))], array=2, role="ignore_bins", with_=odd)],
        "bin_iff": [Values("g1", [("r", v(0), v(7))], iff=True),
                    Values("g2", [("v", v(8)), ("v", v(9))], array="open", iff=True)],
        "excluded": [Values("all", [("r", v(0), v(15))], array=4), Values("i", [("v", v(5)), ("v", v(6))], role="ignore_bins"),
                     Values("il", [("v", v(15))], role="illegal_bins")],
        "default_bin": [Values("a", [("r", v(0), v(3))]), Values("i", [("v", v(4))], role="ignore_bins"),
                        Default("d")],
        "default_array": [Values("a", [("r", v(2), v(13))]), Default("d", array="open")],
        "default_fixed": [Values("a", [("r", v(4), v(9))]), Default("d", array=3)],
        "default_iff": [Values("a", [("r", v(0), v(9))]), Default("d", iff=True)],
        "default_array_iff": [Values("a", [("r", v(2), v(13))]), Default("d", array="open", iff=True)],
        "trans_plain": [Trans("t1", [[([("v", v(1))], None), ([("v", v(2))], None), ([("v", v(3))], None)]]),
                        Trans("t2", [[([("v", v(1)), ("v", v(2))], None), ([("r", v(4), v(5))], None)]])],
        # Steps whose values do not stand in rising order.
        "trans_unordered": [Trans("t", [[([("v", v(9)), ("r", v(1), v(3)), ("v", v(0))], None),
                                         ([("v", v(14)), ("v", v(5)), ("r", v(7), v(8))], None)]])],
        "trans_consecutive": [Trans("r1", [[([("v", v(3))], ("*", 3, 3))]]),
                              Trans("r2", [[([("v", v(3))], ("*", 2, 3)), ([("v", v(4))], None)]])],
        "trans_goto": [Trans("g", [[([("v", v(1))], None), ([("v", v(3))], ("->", 2, 2)), ([("v", v(5))], None)]]),
                       Trans("g0", [[([("v", v(2))], ("->", 2, 3))]])],
        "trans_nonconsecutive": [Trans("n", [[([("v", v(1))], None), ([("v", v(2))], ("=", 2, 2)),
                                              ([("v", v(6))], None)]]),
                                 Trans("n0", [[([("v", v(2))], ("=", 2, 2))]])],
        "trans_array": [Trans("ta", [[([("v", v(1)), ("v", v(2))], None), ([("v", v(3)), ("v", v(4))], None)]], array=True),
                        Trans("tb", [[([("v", v(5))], ("*", 2, 3))]], array=True)],
        # An item alone whose repetition may be 1 matches a single sample.
        "trans_single_item": [Trans("s", [[([("v", v(1)), ("v", v(2))], ("*", 1, 2))]]),
                              Trans("sa", [[([("r", v(1), v(3))], ("*", 1, 2))]], array=True),
                              Trans("sm", [[([("v", v(5))], ("*", 1, 1)), ([("v", v(6))], None)],
                                           [([("v", v(4))], ("*", 1, 3))]], array=True),
                              Trans("is", [[([("v", v(0))], None), ([("v", v(2))], None)]], role="ignore_bins")],
        "trans_alternatives": [Trans("t", [[([("v", v(1))], None), ([("v", v(2))], None)],
                                           [([("r", v(3), v(4))], None), ([("v", v(1))], None)]])],
        "trans_ignored": [Trans("t", [[([("v", v(1))], None), ([("r", v(2), v(3))], None), ([("v", v(4))], None)]]),
                          Trans("it", [[([("v", v(2))], None), ([("v", v(4))], None)]], role="ignore_bins")],
        # An excluded match that begins at the same sample as the counted one.
        "trans_ignored_start": [Trans("t", [[([("v", v(1))], None), ([("r", v(2), v(3))], None),
                                             ([("v", v(4))], None)]]),
                                Trans("it", [[([("v", v(1))], None), ([("v", v(2))], None), ([("v", v(4))], None)]],
                                      role="ignore_bins")],
        "default_sequence": [Trans("t", [[([("v", v(1))], None), ([("v", v(2))], None)]]),
                             Trans("g", [[([("v", v(3))], None), ([("v", v(4))], ("->", 1, 1))]]),
                             Default("ds", sequence=True)],
        "trans_wildcard": [Trans("wt", [[([("w", "00??")], None), ([("w", "11??")], None)]], wildcard=True),
                           Trans("wta", [[([("w", "000?")], None), ([("w", "111?")], None)]], wildcard=True, array=True)],
        "trans_iff": [Trans("ti", [[([("v", v(1))], None), ([("v", v(2))], None)]], iff=True),
                      Default("ds", sequence=True, iff=True)],
    }
    if kind.four:
        f["exact"] = [Values("e", [("x", "1x0z")]), Values("k", [("v", v(3))]),
                      Trans("tx", [[([("x", "1x0z")], None), ([("v", v(0))], None)]])]
        # A transition whose values all have x or z orders no value.
        f["exact_trans"] = [Trans("xx", [[([("x", "1x0z")], None), ([("x", "1x0z")], None)]])]
    return f


# Values that exercise each form, as k-values (0..15) or bit strings.
SEEDS = {
    "values": [1, 3, 5, 6, 9, 2, 10, 11, 12, 13, 14, 0],
    "wildcard": [8, 10, 12, 14, 5, 7, 9],
    "trans_plain": [1, 2, 3, 2, 4, 1, 5, 2, 5],
    "trans_consecutive": [3, 3, 3, 3, 4, 3, 3, 4, 3],
    "trans_goto": [1, 3, 0, 3, 5, 1, 3, 3, 5, 2, 0, 2, 2, 2],
    "trans_nonconsecutive": [1, 2, 0, 2, 0, 6, 6, 2, 6, 1, 2, 2, 6],
    "trans_array": [1, 3, 2, 4, 1, 4, 5, 5, 5, 5],
    "trans_single_item": [1, 1, 2, 3, 3, 3, 1, 5, 6, 4, 4, 4, 4, 0, 2],
    "trans_alternatives": [1, 2, 3, 1, 4, 1, 2],
    "trans_ignored": [1, 2, 4, 1, 3, 4, 2, 4],
    "trans_ignored_start": [1, 2, 4, 1, 3, 4, 1, 2, 4, 1, 3, 4],
    "default_sequence": [1, 2, 5, 3, 6, 6, 4, 7, 8, 1, 9],
    "trans_wildcard": [1, 13, 0, 14, 1, 15, 2, 12],
    "trans_iff": [1, 2, 1, 2, 7, 1, 2],
    "exact": ["1x0z", 0, 3, "1x0z", "1x00", 0, "xxxx", 3],
    "exact_trans": ["1x0z", "1x0z", 0, "1x0z", "1x0z", "1x0z", "xxxx", "1x0z"],
}


@dataclass
class Cell:
    name: str
    kind: Kind
    type_name: str
    form: str
    bins: list
    clocked: bool
    guarded: bool
    samples: list  # (bits, point guard, bin guard)
    stop_point: bool = False  # stop() and start() of the coverpoint, not of the group

    def expected(self):
        hits, defaults, error = count(self.kind, self.bins, self.samples)
        return hits, defaults, error


def stimulus(kind, form, seed):
    rng = random.Random(seed)
    base = list(SEEDS.get(form, []))
    tail = [rng.randrange(16) for _ in range(14)]
    if kind.four:
        tail[3] = "xxxx"
        tail[9] = "1x0z"
    out = []
    for item in base + tail:
        out.append(item if isinstance(item, str) else kind.bits(kind.value(item)))
    return out


def wide_enough(b):
    """Whether a wide point can have the bin: an array needs single values, and
    a transition known ones."""
    if isinstance(b, Values):
        return not (b.with_ or b.over_point or b.set_) and (
            b.array is None or all(e[0] == "v" for e in b.entries))
    if isinstance(b, Default):
        return b.array is None
    entries = [e for alternative in b.alternatives for step, _ in alternative for e in step]
    return all(e[0] != "x" and (not b.array or e[0] == "v") for e in entries)


def cells(only_errors=False, wide=False):
    result = []
    for type_key, (type_name, signed, four) in (WIDE_TYPES if wide else TYPES).items():
        kind = Kind(signed, four, wide)
        for form, bins in forms(kind).items():
            if wide and not all(map(wide_enough, bins)):
                continue
            for clocked in (False, True):
                guarded = (len(result) % 3) == 1
                name = f"{form}_{type_key}_{'clk' if clocked else 'call'}" + ("_iff" if guarded else "")
                seed = len(result)
                values = stimulus(kind, form, seed)
                if form == "excluded" and not only_errors:
                    # 15 is illegal; the error cells below take it.
                    values = [s for s in values if not (known(s) and kind.number(s) == kind.value(15))]
                rng = random.Random(1000 + seed)
                samples = [(s, (not guarded) or rng.random() < 0.8, rng.random() < 0.6) for s in values]
                # The group stops for two samples in the random part.
                tail = len(SEEDS.get(form, []))
                samples[tail + 6:tail + 6] = [("start", True, True)]
                samples[tail + 4:tail + 4] = [("stop", True, True)]
                result.append(Cell(name, kind, type_name, form, bins, clocked, guarded, samples))
    return result


def error_cells(wide=False):
    """Runs that stop at an illegal bin: a value, a transition, a default."""
    kind = Kind(False, True, wide)
    v = kind.value
    cases = [
        ("illegal_value", [Values("a", [("r", v(0), v(9))]), Values("bad", [("v", v(12))], role="illegal_bins")],
         [1, 2, 12, 3]),
        # Values that do not stand in rising order.
        ("illegal_values", [Values("a", [("r", v(0), v(9))]),
                            Values("bad", [("v", v(14)), ("r", v(10), v(11)), ("v", v(12))], role="illegal_bins")],
         [1, 2, 14, 3]),
        ("illegal_transition", [Values("a", [("r", v(0), v(15))]),
                                Trans("bad", [[([("v", v(7))], None), ([("v", v(7))], None)]], role="illegal_bins")],
         [7, 1, 7, 7, 2]),
        ("illegal_default", [Values("a", [("r", v(0), v(9))]), Default("bad", role="illegal_bins")],
         [1, 4, 12, 3]),
        # A transition that no other bin takes, once the earlier ones have
        # ended (19.5.2, 19.5.6).
        ("illegal_default_sequence", [Trans("t", [[([("v", v(1))], None), ([("v", v(2))], None)]]),
                                      Default("bad", sequence=True, role="illegal_bins")],
         [1, 2, 5]),
        ("illegal_default_sequence_pending",
         [Trans("t", [[([("v", v(1))], None), ([("v", v(2))], None), ([("v", v(3))], None)]]),
          Trans("g", [[([("v", v(4))], None), ([("v", v(6))], ("->", 1, 1))]]),
          Default("bad", sequence=True, role="illegal_bins", iff=True)],
         [1, 2, 3, 4, 5, 5, 6, 7]),
    ]
    out = []
    for clocked in (False, True):
        for name, bins, values in cases:
            samples = [(kind.bits(kind.value(x)), True, True) for x in values]
            out.append(Cell(f"{name}{'_wide' if wide else ''}_{'clk' if clocked else 'call'}", kind,
                            "logic [69:0]" if wide else "logic [3:0]", name, bins, clocked, False,
                            samples))
    return out


def point_stop_cells():
    """Runs that stop and start the coverpoint itself (19.8): as for the
    group, a transition does not continue across the stop."""
    kind = Kind(False, True)
    v = kind.value
    bins = [Values("a", [("r", v(0), v(15))]),
            Trans("t", [[([("v", v(1))], None), ([("v", v(2))], None)]]),
            Trans("r", [[([("v", v(3))], ("*", 2, 2))]])]
    values = [1, "stop", 5, "start", 2, 3, "stop", "start", 3, 1, 2, 3, 3]
    out = []
    for clocked in (False, True):
        samples = [(x, True, True) if isinstance(x, str) else (kind.bits(v(x)), True, True)
                   for x in values]
        out.append(Cell(f"point_stop_{'clk' if clocked else 'call'}", kind, "logic [3:0]",
                        "point_stop", bins, clocked, False, samples, stop_point=True))
    return out


def design(selected, passed=None):
    """The cells as a design. `passed`: the values of the bins are arguments of
    the covergroup ("argument"), or constants of the object that embeds it
    ("object"), and the design gives them their values when it runs."""
    lines = ["module top;"]
    starts = []
    for c in selected:
        lines.append(f"  {c.type_name} v_{c.name}; bit en_{c.name}, pg_{c.name}, clk_{c.name};")
        for b in c.bins:
            if isinstance(b, Values) and b.set_ is not None:
                values = ", ".join(c.kind.literal(x) for x in b.set_)
                lines.append(f"  localparam int SET_{c.name}_{b.name}[{len(b.set_)}] = '{{{values}}};")
        event = f" @(posedge clk_{c.name})" if c.clocked else ""
        guard = f" iff (pg_{c.name})" if c.guarded else ""
        written = Passed(c.kind, c.type_name) if passed else Written(c.kind)
        body = bins_sv(c.kind, c.bins, c.name, written)
        names = {name: key for key, name in written.names.items()} if passed else {}
        for name, (type_name, _) in names.items():
            lines.append(f"  {declared(type_name, f'{name}_{c.name}')};")
        if passed == "object":
            lines.append(f"  class k_{c.name};")
            lines.extend(f"  const {declared(type_name, name)};" for name, (type_name, _) in names.items())
        formals = ", ".join(declared(t, name) for name, (t, _) in names.items()) \
            if passed == "argument" else ""
        lines.append(f"  covergroup cg_{c.name}{f'({formals})' if formals else ''}{event};")
        lines.append(f"    cp: coverpoint v_{c.name}{guard} {{")
        lines.extend("      " + s for s in body)
        lines.append("    }")
        lines.append("  endgroup")
        if passed == "object":
            lines.append("  function new();")
            lines.extend(f"    {name} = {name}_{c.name};" for name in names)
            lines.append(f"    cg_{c.name} = new;")
            lines.append("  endfunction")
            lines.append("  endclass")
            lines.append(f"  k_{c.name} o_{c.name};")
        else:
            lines.append(f"  cg_{c.name} h_{c.name}{'' if passed else ' = new'};")
        actuals = ", ".join(f"{name}_{c.name}" for name in names)
        starts += [f"    {name}_{c.name} = {value};" for name, (_, value) in names.items()]
        if passed:
            starts.append(f"    o_{c.name} = new;" if passed == "object" else
                          f"    h_{c.name} = new({actuals});")
    lines.append("  initial begin")
    lines.append("    int covered, total; real r;")
    lines += starts
    for c in selected:
        handle = f"o_{c.name}.cg_{c.name}" if passed == "object" else f"h_{c.name}"
        for bits, point, binguard in c.samples:
            if bits in ("stop", "start"):
                lines.append(f"    {handle}.{'cp.' if c.stop_point else ''}{bits}();")
                continue
            step = f"clk_{c.name} = 1; #1 clk_{c.name} = 0;" if c.clocked else f"{handle}.sample();"
            lines.append(f"    v_{c.name} = {c.kind.pattern(bits)}; pg_{c.name} = {int(point)}; "
                         f"en_{c.name} = {int(binguard)}; {step}")
        lines.append(f"    r = {handle}.cp.get_inst_coverage(covered, total);")
        lines.append(f'    $display("{c.name} %0d/%0d", covered, total);')
    lines.append("  end")
    lines.append("endmodule")
    return "\n".join(lines) + "\n"


def expectations(selected):
    """Per cell: counted hits, default hits, the display line, the error."""
    out = {}
    for c in selected:
        hits, defaults, error = c.expected()
        out[c.name] = {"hits": hits, "defaults": defaults, "error": error,
                       "line": f"{c.name} {sum(h >= 1 for h in hits)}/{len(hits)}"}
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--write", type=Path, help="write the design and expected counts here")
    args = parser.parse_args()
    selected = cells() + cells(wide=True)
    if args.write:
        args.write.mkdir(parents=True, exist_ok=True)
        (args.write / "bin_forms.sv").write_text(design(selected))
        (args.write / "bin_forms.json").write_text(json.dumps(expectations(selected), indent=1))
    else:
        errors = error_cells() + error_cells(wide=True)
        print(f"{len(selected)} cells, {len(errors)} error cells")


if __name__ == "__main__":
    main()
