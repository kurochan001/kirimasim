#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix tests of transition bins whose sequences ignored
or illegal transitions remove (ASSERTION_COVERAGE_SPEC, "Arrays and
exclusions of transitions"; TEST_SUITE.md, "Mechanism matrix") in
tests/suite/proc/.

  tools/gen_coverage_transition_exclusion_matrix.py           # writes the files
  tools/gen_coverage_transition_exclusion_matrix.py --check   # exit 1 if a file differs from what it would write

The rules (19.5.5, 19.5.6; amended 2026-12-15, #192): a sequence of a
transition bin that cannot be matched without matching, in consecutive
samples, an ignored or illegal transition is removed from the bin, and a
bin left with none is empty: it has no counter and stays out of coverage
(19.11). An exclusion with iff removes sequences as one without does, as
it removes the counted matches that contain one of its matches whatever
its guard.

The model below is written from those clauses and shares no code with
kirimasim. It reads each item of a transition as 19.5.2 does (`=>` takes
consecutive samples, `[*m:n]` m to n consecutive samples of the item,
`[->m:n]` m to n samples of the item each after any samples outside it,
`[=m:n]` the same and then any samples outside it), and keeps a sequence
of a bin when some sequence of at most five samples that it matches holds
no match of an exclusion; the cases are chosen so that five samples are
enough. The sequences a bin matches are built from its items, each sample
one value of each class of values that no item tells apart (and, on a
four-state point, x).

The axes: the case (the issue's design; an exclusion equal to the bin, at
its start, at its end; a range item with part or all of its values
excluded; a repetition that can or cannot avoid an exclusion; goto and
nonconsecutive repetitions, whose samples outside the item avoid an
exclusion; an illegal transition with iff, whose guard stays false; an
illegal transition; a bin array), the
type of the point (two-state, four-state), and the container of the
covergroup (a module, a class). Each test samples, for each bin left, a
sequence of samples it matches with no exclusion in it, after stop() and
start() so that no attempt runs across, and prints the covered and total
bins of the point: the total counts the bins left, and each of them is
covered.
"""

import argparse
import itertools
import sys
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / "tests" / "suite" / "proc"
PREFIX = "coverage_trans_excl_"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1
LENGTH = 5

# An item: (values, kind, min, max); kind "" consecutive, "->" goto, "=" nonconsecutive.
# A bin: (role, name, [alternatives], guarded, array); an alternative is a list of items.


def item(values, kind="", lo=1, hi=None):
    return (tuple(values), kind, lo, lo if hi is None else hi)


def seq(*values):
    return [item([v]) for v in values]


CASES = {
    "issue": [("bins", "t_ok", [seq(5, 6)], False, False),
              ("bins", "t_ign", [seq(2, 1, 3, 4)], False, False),
              ("bins", "t_ill", [seq(4, 0, 6)], False, False),
              ("ignore_bins", "ig", [seq(1, 3)], False, False),
              ("illegal_bins", "bad", [seq(0, 6)], False, False)],
    "whole": [("bins", "t", [seq(1, 3)], False, False), ("bins", "k", [seq(7, 8)], False, False),
              ("ignore_bins", "ig", [seq(1, 3)], False, False)],
    "start": [("bins", "t", [seq(1, 3, 4)], False, False), ("bins", "k", [seq(7, 8)], False, False),
              ("ignore_bins", "ig", [seq(1, 3)], False, False)],
    "end": [("bins", "t", [seq(2, 1, 3)], False, False), ("bins", "k", [seq(7, 8)], False, False),
            ("ignore_bins", "ig", [seq(1, 3)], False, False)],
    "range_part": [("bins", "t", [[item([1]), item([2, 3]), item([4])]], False, False),
                   ("ignore_bins", "ig", [seq(2, 4)], False, False)],
    "range_all": [("bins", "t", [[item([1]), item([2, 3]), item([4])]], False, False),
                  ("bins", "k", [seq(7, 8)], False, False),
                  ("ignore_bins", "ig", [[item([2, 3]), item([4])]], False, False)],
    "alternatives": [("bins", "t", [seq(1, 3), seq(5, 6)], False, False),
                     ("ignore_bins", "ig", [seq(1, 3)], False, False)],
    "repeat_avoids": [("bins", "t", [[item([1]), item([2], "", 2, 3), item([4])]], False, False),
                      ("ignore_bins", "ig", [seq(2, 2, 2)], False, False)],
    "repeat_forced": [("bins", "t", [[item([1]), item([2], "", 2, 3), item([4])]], False, False),
                      ("bins", "k", [seq(7, 8)], False, False),
                      ("ignore_bins", "ig", [seq(2, 2)], False, False)],
    "goto_avoids": [("bins", "t", [[item([1]), item([3], "->", 1)]], False, False),
                    ("ignore_bins", "ig", [seq(1, 3)], False, False)],
    "goto_forced": [("bins", "t", [[item([1]), item([3], "->", 1)]], False, False),
                    ("bins", "k", [seq(7, 8)], False, False),
                    ("ignore_bins", "ig", [[item([1]), item(range(16))]], False, False)],
    "nonconsecutive_avoids": [("bins", "t", [[item([1]), item([3], "=", 1), item([4])]], False, False),
                              ("ignore_bins", "ig", [seq(3, 4)], False, False)],
    "guarded": [("bins", "t", [seq(1, 3)], False, False), ("bins", "k", [seq(7, 8)], False, False),
                ("illegal_bins", "bad", [seq(1, 3)], True, False)],
    "illegal": [("bins", "t", [seq(2, 1, 3)], False, False), ("bins", "k", [seq(7, 8)], False, False),
                ("illegal_bins", "bad", [seq(1, 3)], False, False)],
    "array": [("bins", "t", [[item([1]), item([2, 3])]], False, True),
              ("ignore_bins", "ig", [seq(1, 3)], False, False)],
}
TYPES = {"two_state": "bit [3:0]", "four_state": "logic [3:0]"}
CONTAINERS = ["module", "class"]


def text_item(it):
    values, kind, lo, hi = it
    vs = ", ".join(str(v) for v in values) if len(values) < 16 else "[0:15]"
    if kind == "" and lo == hi == 1:
        return vs
    rep = str(lo) if lo == hi else f"{lo}:{hi}"
    return f"{vs} [{'*' if kind == '' else kind}{rep}]"


def text_bin(b):
    role, name, alternatives, guarded, array = b
    body = ", ".join("(" + " => ".join(text_item(it) for it in alt) + ")" for alt in alternatives)
    return f"{role} {name}{'[]' if array else ''} = {body}{' iff (en)' if guarded else ''};"


def matches(alternative, word):
    """Whether the items match the whole word (19.5.2)."""
    def go(i, pos):
        if i == len(alternative):
            return pos == len(word)
        values, kind, lo, hi = alternative[i]
        if kind == "":
            for k in range(lo, hi + 1):
                end = pos + k
                if end <= len(word) and all(w in values for w in word[pos:end]) and go(i + 1, end):
                    return True
            return False
        # goto or nonconsecutive: occurrences, each after samples outside.
        def occ(count, p):
            if count >= lo:
                # The next item follows the last occurrence at once (goto),
                # or after samples outside the item (nonconsecutive).
                q = p
                while True:
                    if go(i + 1, q):
                        return True
                    if kind != "=" or q >= len(word) or word[q] in values:
                        break
                    q += 1
            if count == hi:
                return False
            q = p
            while q < len(word) and word[q] not in values:
                q += 1
            return q < len(word) and occ(count + 1, q + 1)
        return occ(0, pos)
    return go(0, 0)


def words(alternative, alphabet, limit):
    """The sequences of at most `limit` samples of `alphabet` that the
    items match, built item by item (19.5.2)."""
    def go(i, prefix):
        if len(prefix) > limit:
            return
        if i == len(alternative):
            yield tuple(prefix)
            return
        values, kind, lo, hi = alternative[i]
        inside = [a for a in alphabet if a in values]
        outside = [a for a in alphabet if a not in values]
        if kind == "":
            for k in range(lo, hi + 1):
                if len(prefix) + k <= limit:
                    for vals in itertools.product(inside, repeat=k):
                        yield from go(i + 1, prefix + list(vals))
            return

        def gaps(room):
            for g in range(room + 1):
                yield from itertools.product(outside, repeat=g)

        def occurrence(count, p):
            if len(p) > limit:
                return
            if count >= lo:
                # The next item follows the last occurrence at once (goto),
                # or after samples outside the item (nonconsecutive).
                for gap in (gaps(limit - len(p)) if kind == "=" else [()]):
                    yield from go(i + 1, p + list(gap))
            if count < hi:
                for gap in gaps(limit - len(p) - 1):
                    for v in inside:
                        yield from occurrence(count + 1, p + list(gap) + [v])
        yield from occurrence(0, prefix)
    yield from go(0, [])


def holds_exclusion(word, exclusions):
    return any(matches(alt, word[s:e]) for alt in exclusions
               for s in range(len(word)) for e in range(s + 1, len(word) + 1))


def symbols(case, four):
    named = sorted({v for b in CASES[case] for alt in b[2] for it in alt for v in it[0]})
    other = [v for v in range(16) if v not in named][:1]
    return named + other + (["x"] if four else [])


def expand(b):
    """The bins of a bins declaration: one per sequence of values for an array."""
    role, name, alternatives, guarded, array = b
    if not array:
        return [(name, alternatives)]
    out = []
    for alt in alternatives:
        for values in itertools.product(*[it[0] for it in alt]):
            out.append((f"{name}[{'=>'.join(str(v) for v in values)}]", [seq(*values)]))
    return out


def model(case, four):
    """For each bin left: (name, the shortest sequence it matches with no
    exclusion in it, first in order)."""
    exclusions = [alt for b in CASES[case] if b[0] != "bins" for alt in b[2]]
    alphabet = symbols(case, four)
    left = []
    for b in CASES[case]:
        if b[0] != "bins":
            continue
        for name, alternatives in expand(b):
            found = {w for a in alternatives for w in words(a, alphabet, LENGTH)
                     if not holds_exclusion(w, exclusions)}
            if found:
                assert all(any(matches(a, w) for a in alternatives) for w in found)
                left.append((name, min(found, key=lambda w: (len(w), [str(x) for x in w]))))
    return left


def test(case, kind, container):
    name = f"{PREFIX}{case}_{kind}_{container}"
    four = kind == "four_state"
    left = model(case, four)
    header = ["/*", f":name: {name}",
              f":description: transition bins whose sequences an exclusion removes ({case.replace('_', ' ')}), "
              f"on a {kind.replace('_', '-')} point in {'a class' if container == 'class' else 'a module'}",
              ":tags: coverage", ":type: simulation", ":lrm: 1800-2023 19.5.2 19.5.5 19.5.6 19.11",
              ":oracle: spec", ":spec_check: ai", f":fourstate: {'yes' if four else 'no'}",
              ":nondeterministic: no",
              f":generator: gen_coverage_transition_exclusion_matrix.py@{VERSION}", ":top_module: top",
              f":expected_stdout: @{name}.expected", "*/",
              "// Generated by tools/gen_coverage_transition_exclusion_matrix.py; change the generator, "
              "not this file."]
    group = ["covergroup cg;", "  cp: coverpoint v {"] + [f"    {text_bin(b)}" for b in CASES[case]] + [
             "  }", "endgroup"]
    body = ["module top;"]
    if container == "module":
        body += [f"  {TYPES[kind]} v;", "  bit en;"] + [f"  {l}" for l in group] + ["  cg g = new;"]
        prefix = ""
        target = "g"
    else:
        body += ["  class holder;", f"    {TYPES[kind]} v;", "    bit en;"] + [f"    {l}" for l in group] + [
                 "    function new();", "      cg = new;", "    endfunction", "  endclass",
                 "  holder h = new;"]
        prefix = "h."
        target = "h.cg"
    body += ["  initial begin", "    int covered, total;"]
    for bin_name, word in left:
        body.append(f"    // {bin_name}")
        body.append(f"    {target}.stop();")
        body.append(f"    {target}.start();")
        for w in word:
            value = "4'bxxxx" if w == "x" else str(w)
            body.append(f"    {prefix}v = {value}; {target}.sample();")
    body += [f"    void'({target}.cp.get_inst_coverage(covered, total));",
             '    $display("covered %0d total %0d", covered, total);', "  end", "endmodule"]
    expected = f"covered {len(left)} total {len(left)}\n"
    return name, "\n".join(header + body) + "\n", expected


def files():
    out = {}
    for case in CASES:
        for kind in TYPES:
            for container in CONTAINERS:
                name, sv, expected = test(case, kind, container)
                out[f"{name}.sv"] = sv
                out[f"{name}.expected"] = expected
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    bad = 0
    out = files()
    for name, text in out.items():
        path = OUT / name
        if args.check:
            if not path.exists() or path.read_text(encoding="utf-8") != text:
                print(f"gen_coverage_transition_exclusion_matrix: {name} is out of date; run "
                      "tools/gen_coverage_transition_exclusion_matrix.py", file=sys.stderr)
                bad += 1
        else:
            path.write_text(text, encoding="utf-8")
    if args.check:
        for path in sorted(OUT.glob(f"{PREFIX}*")):
            if path.name not in out:
                print(f"gen_coverage_transition_exclusion_matrix: {path.name} is not generated; remove it",
                      file=sys.stderr)
                bad += 1
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
