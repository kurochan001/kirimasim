#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix tests of selects into class properties whose
expressions have side effects (TEST_SUITE.md, "Mechanism matrix") in
tests/suite/containers/.

  tools/gen_property_select_once_matrix.py           # writes the files
  tools/gen_property_select_once_matrix.py --check   # exit 1 if a file differs

The rule: VALUE_SEMANTICS.md 3.12 and SIR_SPEC.md 5.8, with 11.4.1, 11.4.2
and 8.5 of the standard. An expression written once in the source is
evaluated once: the one that gives the object, and each index.

The axes: the part of the property (FORMS: an element of a fixed-size array,
a queue, a dynamic array, an associative array, one level deeper, a
structure in each, bits of an element, a string, and methods), what is done
with it, and the expression of the object (OBJECTS: a function, a method of
another object, an element of an array at a counted index). One file for each
group of forms and object.

Each line prints how often the object and the index were evaluated and a
digest of the property afterwards, which the model below works out. Verilator
5.054 was run on the program of issue 315 only; it agrees there.
"""

import argparse
import sys
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / "tests" / "suite" / "containers"
NAME = "property_select_once"
# The version of the rules below (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1

# The expression of the object. Each counts one evaluation.
OBJECTS = {
    "function": ("obj()", "a function"),
    "method": ("keeper.get()", "a method"),
    "element": ("held[at()]", "an element of an array at a counted index"),
}

# The statement on the property (@ the object, # the counted index, which is
# 1), how often the object and the index are written, and what shows its
# effect: an expression and its value.
FORMS = {
    "fixed": [
        ("@.v[#] = 7", 1, 1, "o.v[1]", 7), ("@.v[#] += 7", 1, 1, "o.v[1]", 9),
        ("@.v[#]++", 1, 1, "o.v[1]", 3), ("t = @.v[#]", 1, 1, "t", 2),
        ("give(@.v[#])", 1, 1, "o.v[1]", 21), ("t = take(@.v[#])", 1, 1, "t", 3),
        ("{t, @.v[#]} = 64'h5_0000_0006", 1, 1, "o.v[1] * 10 + t", 65),
    ],
    "queue": [
        ("@.q[#] = 7", 1, 1, "o.q[1]", 7), ("@.q[#] += 7", 1, 1, "o.q[1]", 9),
        ("--@.q[#]", 1, 1, "o.q[1]", 1), ("t = @.q[#]", 1, 1, "t", 2),
        ("@.q[#][4:1] = 4'hf", 1, 1, "o.q[1]", 30), ("t = @.q[#][1:0]", 1, 1, "t", 2),
        ("t = @.q[$]", 1, 0, "t", 3), ("t = @.q[$ - #]", 1, 1, "t", 2),
        ("give(@.q[#])", 1, 1, "o.q[1]", 21), ("t = take(@.q[#])", 1, 1, "t", 3),
        ("{t, @.q[#]} = 64'h5_0000_0006", 1, 1, "o.q[1] * 10 + t", 65),
        ("@.q.push_back(#)", 1, 1, "o.q.size() * 10 + o.q[3]", 41),
        ("@.q.delete(#)", 1, 1, "o.q.size() * 10 + o.q[1]", 23),
        ("t = @.q.pop_front()", 1, 0, "o.q.size() * 10 + t", 21),
        ("p = @.q[#:2]", 1, 1, "p.size() * 10 + p[0]", 22),
    ],
    "dynamic": [
        ("@.d[#] = 7", 1, 1, "o.d[1]", 7), ("@.d[#] -= 7", 1, 1, "o.d[1]", -5),
        ("t = @.d[#]", 1, 1, "t", 2), ("give(@.d[#])", 1, 1, "o.d[1]", 21),
        ("@.d = new [4] (@.d)", 2, 0, "o.d.size() * 10 + o.d[1]", 42),
        ("@.r[#][0] = 9", 1, 1, "o.r[1][0]", 9), ("t = @.r[#][0]", 1, 1, "t", 4),
    ],
    "associative": [
        ("@.a[#] = 7", 1, 1, "o.a[1]", 7), ("@.a[#] += 7", 1, 1, "o.a[1]", 9),
        ("@.a[#]++", 1, 1, "o.a[1]", 3), ("t = @.a[#]", 1, 1, "t", 2),
        ("give(@.a[#])", 1, 1, "o.a[1]", 21), ("t = @.a.exists(#)", 1, 1, "t", 1),
        ("@.a.delete(#)", 1, 1, "o.a.num()", 1), ("@.a.delete()", 1, 0, "o.a.num()", 0),
        ("t = @.a.first(p[0])", 1, 0, "t * 10 + p[0]", 11),
        ("@.k[name(#)] = 7", 1, 1, "o.k[\"n1\"]", 7), ("@.k.delete(name(#))", 1, 1, "o.k.num()", 0),
    ],
    "nested": [
        ("@.aa[#][2] = 7", 1, 1, "o.aa[1][2]", 7), ("t = @.aa[#][2]", 1, 1, "t", 3),
        ("@.aa[#].delete(2)", 1, 1, "o.aa[1].num()", 0),
        ("t = @.aa[#].exists(2)", 1, 1, "t", 1), ("@.qq[#][0] = 7", 1, 1, "o.qq[1][0]", 7),
        ("t = @.qq[#][0]", 1, 1, "t", 5), ("@.qq[#][#] = 7", 1, 2, "o.qq[1][1]", 7),
        ("@.qq[#].push_back(8)", 1, 1, "o.qq[1].size() * 10 + o.qq[1][2]", 38),
        ("t = @.qq[#].size()", 1, 1, "t", 2),
    ],
    "structure": [
        ("@.s[#].n = 7", 1, 1, "o.s[1].n", 7), ("@.s[#].n += 7", 1, 1, "o.s[1].n", 10),
        ("t = @.s[#].m", 1, 1, "t", 4), ("e = @.s[#]", 1, 1, "e.n * 10 + e.m", 34),
        ("@.s[#] = e", 1, 1, "o.s[1].n * 10 + o.s[1].m", 89),
        ("@.s.push_back(e)", 1, 0, "o.s.size() * 10 + o.s[2].m", 39),
        ("@.s.delete(#)", 1, 1, "o.s.size()", 1), ("@.x[name(#)].n = 7", 1, 1, "o.x[\"n1\"].n", 7),
        ("@.x.delete(name(#))", 1, 1, "o.x.num()", 0), ("@.g.n += 7", 1, 0, "o.g.n", 12),
    ],
    "handle": [
        ("@.c[#] = null", 1, 1, "o.c[1] == null", 1), ("other = @.c[#]", 1, 1, "other.n", 6),
        ("@.c[#].n = 7", 1, 1, "o.c[1].n", 7), ("t = @.c[#].n", 1, 1, "t", 6),
        ("t = $cast(@.c[#], o)", 1, 1, "t * 10 + (o.c[1] == o)", 11),
        ("@.str[#] = \"Z\"", 1, 1, "o.str == \"xZz\"", 1), ("t = @.str[#]", 1, 1, "t", 121),
        ("@.sq[#] = \"ab\"", 1, 1, "o.sq[1].len()", 2), ("t = @.sq[#].len()", 1, 1, "t", 1),
    ],
}


def files():
    out = {}
    for group, forms in FORMS.items():
        for label, (expression, text) in OBJECTS.items():
            name = f"{NAME}_{group}_{label}"
            code, expected = [], []
            for k, (form, objects, indices, shown, value) in enumerate(forms):
                statement = form.replace("@", expression).replace("#", "ix()")
                code += ["    start();", f"    {statement};",
                         f'    $display("{k} %0d %0d %0d", objects, indices, {shown});']
                expected.append(f"{k} {objects} {indices} {value}")
            lines = ["/*", f":name: {name}",
                     f":description: a select into a class property ({group}) evaluates {text} "
                     "that gives the object, and each index, once", ":tags: containers class",
                     ":type: simulation",
                     ":lrm: 1800-2023 8.5 11.4.1 11.4.2 7.4.5 7.8 7.10", ":oracle: spec",
                     ":spec_check: ai", ":fourstate: no", ":nondeterministic: no", ":issue: 315",
                     f":generator: gen_property_select_once_matrix.py@{VERSION}",
                     f":expected_stdout: @{name}.expected", "*/",
                     "// Generated by tools/gen_property_select_once_matrix.py; change the "
                     "generator, not this file.", "module top;",
                     "  typedef struct { int n; int m; } rec_t;", "  class item;", "    int n;",
                     "    int v [3];", "    int q [$];", "    int d [];", "    byte r [][2];",
                     "    int a [int];", "    int k [string];", "    int aa [int][int];",
                     "    int qq [$][$];", "    rec_t s [$];", "    rec_t x [string];",
                     "    rec_t g;",
                     "    item c [$];", "    string str;", "    string sq [$];", "  endclass",
                     "  item o, other, held [2];", "  int objects, indices, t;", "  int p [$];",
                     "  rec_t e;", "  class holder;", "    function item get();",
                     "      objects++;",
                     "      return o;", "    endfunction", "  endclass", "  holder keeper = new;",
                     "  function automatic item obj();", "    objects++;", "    return o;",
                     "  endfunction", "  function automatic int at();", "    objects++;",
                     "    return 1;", "  endfunction", "  function automatic int ix();",
                     "    indices++;", "    return 1;", "  endfunction",
                     "  function automatic string name(int i);",
                     "    return $sformatf(\"n%0d\", i);", "  endfunction",
                     "  function automatic void give(output int x);", "    x = 21;",
                     "  endfunction",
                     "  function automatic int take(input int x);", "    return x + 1;",
                     "  endfunction", "  function automatic void start();", "    o = new;",
                     "    foreach (o.v[i]) o.v[i] = i + 1;", "    o.q = '{1, 2, 3};",
                     "    o.d = '{1, 2, 3};",
                     "    o.r = new [2];", "    o.r[1][0] = 4;", "    o.a[1] = 2;",
                     "    o.a[5] = 6;", "    o.k[\"n1\"] = 2;", "    o.aa[1][2] = 3;",
                     "    o.qq = '{'{1}, '{5, 6}};", "    e = '{1, 2};", "    o.s.push_back(e);",
                     "    e = '{3, 4};", "    o.s.push_back(e);", "    o.x[\"n1\"] = e;",
                     "    o.g = '{5, 6};", "    e = '{8, 9};", "    other = new;",
                     "    other.n = 6;",
                     "    o.c = '{null, other};", "    o.str = \"xyz\";",
                     "    o.sq = '{\"a\", \"b\"};",
                     "    held[1] = o;", "    p = '{9};", "    t = 0;", "    objects = 0;",
                     "    indices = 0;", "  endfunction", "  initial begin", *code, "  end",
                     "endmodule", ""]
            out[f"{name}.sv"] = "\n".join(lines)
            out[f"{name}.expected"] = "\n".join(expected) + "\n"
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
                print(f"gen_property_select_once_matrix: tests/suite/containers/{name} is out of "
                      "date; run tools/gen_property_select_once_matrix.py", file=sys.stderr)
                bad += 1
        else:
            path.write_text(text, encoding="utf-8")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
