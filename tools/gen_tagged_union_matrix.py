#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix tests of tagged unions and patterns (TEST_SUITE.md,
"Mechanism matrix") in tests/suite/values/.

  tools/gen_tagged_union_matrix.py           # writes the files
  tools/gen_tagged_union_matrix.py --check   # exit 1 if a file differs from what it would write

The rules:

- 7.3.2: a tagged union holds the tag of its current member and the value
  of that member; the tag of a packed one is in its upper bits, the member
  in the lower bits, and the tag of a sole member has no bits.
- 11.9: "tagged M value" makes a value with the tag of M.
- 12.6: a tagged pattern matches the same tag and, inside it, the member's
  value; a structure pattern matches when each member it names does; a
  constant matches an equal value; ".*" matches anything, and ".name" too,
  binding the value with the type of its place.
- 12.6.1 to 12.6.3: the items of a case are tried in order; the clauses of
  "&&&" are tried from the left, and the names a pattern binds are seen by
  the later ones and by the statement or the value they choose.

The axes: the union (packed, unpacked), the construct (case, if, ?:) and
the place of the construct (a constant function). Every test matches the
same values against the same patterns.

The expected output is computed here from the values and the patterns,
without reading kirimasim's code. A person checks it once for all the
tests made from it (TEST_SUITE.md, "Sampling by people"). For reference,
Icarus Verilog 14.0 devel and Verilator 5.054 do not take tagged unions
(checked 2026-12-24).
"""

import argparse
import itertools
import sys
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / "tests" / "suite" / "values"
VERSION = 1

UNIONS = ["packed", "unpacked"]
FORMS = ["case", "if", "cond"]
PLACES = ["constant"]

WHERE = {"constant": "in a constant function"}
FORM = {"case": "a case statement", "if": "if statements", "cond": "conditional expressions"}

# A value is (member, inner value); a structure's value is a dict, a void
# member's None.
VALUES = [
    ("Idle", None),
    ("Num", 0),
    ("Num", -5),
    ("Num", 7),
    ("Word", 0xabc),
    ("Word", 0x123),
    ("Pair", {"lo": 3, "hi": 0}),
    ("Pair", {"lo": -3, "hi": 200}),
    ("Pair", {"lo": 100, "hi": 9}),
    ("Cmd", ("Stop", None)),
    ("Cmd", ("Go", -9)),
]


class Name(str):
    """A pattern that binds a name."""


ANY = object()

# (pattern, filter as text and as a function of the names, the format of
# the result, its arguments). A pattern is a constant, ANY, a Name, a pair
# (member, pattern), a dict for a structure by name or a list by position.
ARMS = [
    (("Idle", None), None, "idle", []),
    (("Num", 0), None, "zero", []),
    (("Num", Name("n")), ("n < 0", lambda b: b["n"] < 0), "negative %0d", ["n"]),
    (("Num", Name("n")), None, "number %0d", ["n"]),
    (("Word", 0xabc), None, "word abc", []),
    (("Word", ANY), None, "a word", []),
    (("Pair", [ANY, 0]), None, "pair with hi 0", []),
    (("Pair", {"hi": Name("h"), "lo": Name("l")}), ("l < 0", lambda b: b["l"] < 0),
     "pair lo %0d hi %0d", ["l", "h"]),
    (("Pair", {"hi": 9}), None, "pair with hi 9", []),
    (("Cmd", ("Stop", None)), None, "stop", []),
    (("Cmd", ("Go", Name("g"))), None, "go %0d", ["g"]),
]
FIELDS = ["lo", "hi"]


def matches(pattern, value, names):
    if pattern is ANY:
        return True
    if isinstance(pattern, Name):
        names[str(pattern)] = value
        return True
    if isinstance(pattern, tuple):
        member, inner = pattern
        return value[0] == member and (inner is None or matches(inner, value[1], names))
    if isinstance(pattern, list):
        pattern = dict(zip(FIELDS, pattern))
    if isinstance(pattern, dict):
        return all(matches(p, value[f], names) for f, p in pattern.items())
    return value == pattern


def describe(value):
    for pattern, only, text, args in ARMS:
        names = {}
        if matches(pattern, value, names) and (only is None or only[1](names)):
            return text % tuple(names[a] for a in args) if args else text
    return "nothing"


def pattern_text(p, nested=False):
    if p is ANY:
        return ".*"
    if isinstance(p, Name):
        return "." + p
    if isinstance(p, tuple):
        text = "tagged " + p[0] + ("" if p[1] is None else " " + pattern_text(p[1], True))
        return f"({text})" if nested else text
    if isinstance(p, dict):
        return "'{" + ", ".join(f"{f}: {pattern_text(q)}" for f, q in p.items()) + "}"
    if isinstance(p, list):
        return "'{" + ", ".join(pattern_text(q) for q in p) + "}"
    return str(p)


def value_text(v, nested=False):
    if isinstance(v, tuple):
        text = "tagged " + v[0] + ("" if v[1] is None else " " + value_text(v[1], True))
        return f"({text})" if nested else text
    if isinstance(v, dict):
        return "'{" + ", ".join(str(v[f]) for f in FIELDS) + "}"
    return f"({v})" if v < 0 else str(v)


def result_text(text, args):
    return f'$sformatf("{text}", {", ".join(args)})' if args else f'"{text}"'


def types(union):
    packed = " packed" if union == "packed" else ""
    return [f"typedef union tagged{packed} {{", "  void Stop;", "  int Go;", "} cmd_t;",
            f"typedef struct{packed} {{", "  byte lo;", "  bit [7:0] hi;", "} pair_t;",
            f"typedef union tagged{packed} {{", "  void Idle;", "  byte Num;",
            "  logic [11:0] Word;", "  pair_t Pair;", "  cmd_t Cmd;", "} item_t;"]


def body(form, give):
    """The statements that give the text of the item `it`."""
    if form == "case":
        lines = ["case (it) matches"]
        for pattern, only, text, args in ARMS:
            when = pattern_text(pattern) + (f" &&& {only[0]}" if only else "")
            lines.append(f"  {when}: {give(result_text(text, args))}")
        return lines + [f"  default: {give(chr(34) + 'nothing' + chr(34))}", "endcase"]
    lines = []
    for pattern, only, text, args in ARMS:
        when = f"it matches {pattern_text(pattern)}" + (f" &&& {only[0]}" if only else "")
        if form == "if":
            lines += [f"{'else ' if lines else ''}if ({when})",
                      f"  {give(result_text(text, args))}"]
        else:
            lines.append(f"{when} ? {result_text(text, args)} :")
    if form == "if":
        return lines + ["else", f"  {give(chr(34) + 'nothing' + chr(34))}"]
    return ["s =", *("  " + line for line in lines), '  "nothing";', give("s")]


def test(union, form, place):
    name = f"tagged_union_{union}_{form}_{place}"
    sv = ["/*", f":name: {name}",
          f":description: patterns of {FORM[form]} match values of a tagged union, "
          f"{union}, {WHERE[place]}",
          ":tags: values", ":type: simulation",
          ":lrm: 1800-2023 7.3.2, 11.9, 12.6", ":oracle: spec", ":spec_check: ai",
          ":fourstate: no", ":nondeterministic: no",
          f":generator: gen_tagged_union_matrix.py@{VERSION}", ":top_module: top",
          f":expected_stdout: @{name}.expected", "*/",
          "// Generated by tools/gen_tagged_union_matrix.py; change the generator, not this file.",
          *types(union), "module top;"]
    inside = []
    if place == "constant":
        inside += ["function automatic string describe(item_t it);", "  string s;",
                   *("  " + line for line in body(form, lambda t: f"return {t};")), "endfunction"]
        for k, value in enumerate(VALUES):
            inside += [f"localparam item_t V{k} = {value_text(value)};",
                       f"localparam string S{k} = describe(V{k});"]
        inside.append("initial begin")
        inside += [f'  $display("{k}: %s", S{k});' for k in range(len(VALUES))]
        inside.append("end")
    sv += ["  " + line for line in inside] + ["endmodule"]
    expected = [f"{k}: {describe(value)}" for k, value in enumerate(VALUES)]
    return {f"{name}.sv": "\n".join(sv) + "\n", f"{name}.expected": "\n".join(expected) + "\n"}


def files():
    out = {}
    for union, form, place in itertools.product(UNIONS, FORMS, PLACES):
        out |= test(union, form, place)
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    bad = 0
    for name, text in files().items():
        path = OUT / name
        if args.check:
            if not path.exists() or path.read_text(encoding="utf-8") != text:
                print(f"gen_tagged_union_matrix: {path.relative_to(OUT.parent.parent.parent)} is "
                      "out of date; run tools/gen_tagged_union_matrix.py", file=sys.stderr)
                bad += 1
        else:
            path.write_text(text, encoding="utf-8")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
