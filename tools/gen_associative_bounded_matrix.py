#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix of associative arrays whose elements are queues with
a bound (6.22.2, 7.8, 7.9.9, 7.10.5; SIR_SPEC.md 5.8).

  tools/gen_associative_bounded_matrix.py           # writes the files
  tools/gen_associative_bounded_matrix.py --check   # exit 1 if a file differs

The rules: the bound of a queue is not part of what makes two types
equivalent, so associative arrays whose elements differ only in their bounds
can be assigned to each other. Every element keeps the bound of the array
that holds it, and drops what lies beyond. The array assigned from does not
change.

The axes: the type of the index, one file each, with every way to write an
element and the whole array; and, with an int index, how the two arrays are
bounded x where the array is written, references whose formal has another
bound than the actual, and bounded queues deeper inside.
"""

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SUITE = ROOT / "tests" / "suite" / "arrays"
PREFIX = "associative_bounded_"
# The version of the rules above (TEST_SUITE.md, :generator:). Raise it
# whenever they change.
VERSION = 1


def pattern(values):
    return "'{" + ", ".join(pattern(v) if isinstance(v, list) else str(v) for v in values) + "}"


class Design:
    def __init__(self, name, title):
        self.name, self.title = name, title
        self.decls, self.code, self.expected = [], [], []

    def add(self, *lines):
        self.code += lines

    def show(self, label, value, expected):
        self.add(f'$display("{label}: %p", {value});')
        self.expected.append(
            f"{label}: " + (pattern(expected) if isinstance(expected, list) else str(expected)))

    def body(self):
        return ["module top;", *(f"  {d}" for d in self.decls), "  initial begin",
                *(f"    {c}" for c in self.code), "  end", "endmodule"]


# name, declarations, the index type, two indices in their order.
KEYS = [
    ("int", [], "int", "-1", "5"),
    ("byte_unsigned", [], "byte unsigned", "3", "200"),
    ("logic", [], "logic [7:0]", "8'h03", "8'hf0"),
    ("wide", [], "bit [99:0]", "100'd1", "100'h1_0000_0000_0000_0000"),
    ("enum", ["typedef enum {RED, BLUE} color_t;"], "color_t", "RED", "BLUE"),
    ("string", [], "string", '"a"', '"b"'),
    ("packed", ["typedef struct packed { byte x; byte y; } at_t;"], "at_t", "16'h0102",
     "16'h0201"),
    ("structure", ["typedef struct { int x; string y; } at_t;", "at_t k1 = '{1, \"a\"};",
                   "at_t k2 = '{2, \"b\"};"], "at_t", "k1", "k2"),
]


def keys():
    for name, decls, kind, one, two in KEYS:
        d = Design(f"key_{name}", f"associative arrays of bounded queues with the index {kind}")
        d.decls += [*decls, "typedef int b_t[$:1];", f"typedef b_t a_t[{kind}];",
                    f"typedef int u_t[{kind}][$];", "a_t a;", "u_t u;",
                    "int q[$] = '{1, 2, 3}, n;"]
        d.add(f"a[{one}] = '{{4, 5}};")
        d.show("pattern", f"a[{one}]", [4, 5])
        d.add(f"a[{one}] = q;")
        d.show("queue", f"a[{one}]", [1, 2])
        d.add(f"a[{one}] = {{q[2], q}};")
        d.show("concatenation", f"a[{one}]", [3, 1])
        d.add(f"a[{one}] = #1 q;")
        d.show("delayed", f"a[{one}]", [1, 2])
        d.add(f"a[{one}][0] = 9;")
        d.show("element of the element", f"a[{one}]", [9, 2])
        d.add(f"a[{two}].push_back(6);", f"a[{two}].push_back(7);", f"a[{two}].push_back(8);")
        d.show("method", f"a[{two}]", [6, 7])
        d.add(f"u[{two}] = q;", f"u[{one}] = '{{5, 6, 7, 8}};", "a = u;")
        d.show("whole first", f"a[{one}]", [5, 6])
        d.show("whole second", f"a[{two}]", [1, 2])
        d.show("source", f"u[{one}]", [5, 6, 7, 8])
        d.add("u = a;")
        d.show("back", f"u[{one}]", [5, 6])
        d.add(f"u[{one}].push_back(9);")
        d.show("unbounded again", f"u[{one}]", [5, 6, 9])
        d.add("u = a_t'(u);")
        d.show("cast", f"u[{one}]", [5, 6])
        d.add("n = 0;", "foreach (a[k, i]) n = n * 10 + a[k][i];")
        d.show("walk", "n", 5612)
        d.show("number", "a.num()", 2)
        yield d


# name, the bounds of the array written and of the one read.
BOUNDS = [("to_bounded", 1, None), ("to_unbounded", None, 1), ("to_smaller", 1, 2),
          ("to_larger", 2, 1), ("same", 1, 1)]


def places():
    for name, to, source in BOUNDS:
        d = Design(f"assign_{name}", "associative arrays whose elements differ in their bounds")

        def queue(bound):
            return "$" if bound is None else f"$:{bound}"

        def held(values, *bounds):
            for bound in bounds:
                values = values if bound is None else values[:bound + 1]
            return values
        d.decls += [f"typedef int tq_t[{queue(to)}];", f"typedef int sq_t[{queue(source)}];",
                    "typedef tq_t t_t[int];", "typedef sq_t s_t[int];", "t_t t;", "s_t s;",
                    "int q[$] = '{1, 2, 3, 4};", "bit c = 1;",
                    "function automatic t_t returned(); return s; endfunction",
                    "function automatic int value(t_t x); return x[1].size(); endfunction",
                    "function automatic void give(output t_t x); x = s; endfunction",
                    "function automatic void change(inout t_t x); x[2] = q; endfunction",
                    "class C; t_t p; static t_t shared; function void set(s_t x); p = x; "
                    "endfunction endclass", "C o = new;", "task automatic later(s_t x); #1 t = x; "
                    "endtask"]
        first = held([1, 2, 3, 4], source)
        both = held(first, to)
        d.add("s[1] = q;")
        d.show("source", "s[1]", first)
        for label, code, place in (
                ("blocking", "t = s;", "t[1]"), ("nonblocking", "t <= s; #1;", "t[1]"),
                ("delayed", "t = #1 s;", "t[1]"), ("element", "t[1] = s[1];", "t[1]"),
                ("returned", "t = returned();", "t[1]"), ("output", "give(t);", "t[1]"),
                ("property", "o.set(s);", "o.p[1]"), ("static property", "C::shared = s;",
                                                      "C::shared[1]"),
                ("task", "later(s);", "t[1]"), ("conditional", "t = c ? s : s;", "t[1]"),
                ("automatic", "begin automatic t_t x = s; t = x; end", "t[1]")):
            d.add("t.delete();", code)
            d.show(label, place, both)
        d.show("argument", "value(s)", len(both))
        # What the formal holds is copied back into the actual.
        d.add("s.delete();", "change(s);")
        d.show("inout", "s[2]", held([1, 2, 3, 4], to, source))
        yield d


def references():
    for name, to, source in BOUNDS:
        d = Design(f"reference_{name}", "a reference to an associative array with another bound")
        # The formal has the bound "to", the actual the bound "source", which
        # alone counts (13.5.2).
        declared = ["$" if b is None else f"$:{b}" for b in (to, source)]

        def held(values):
            return values if source is None else values[:source + 1]
        d.decls += [f"typedef int tq_t[{declared[0]}];", f"typedef int sq_t[{declared[1]}];",
                    "typedef tq_t t_t[int];", "typedef sq_t s_t[int];", "s_t s;",
                    "int q[$] = '{1, 2, 3, 4};",
                    "function automatic void element(ref t_t x); x[1] = q; endfunction",
                    "function automatic void whole(ref t_t x); t_t y; y[1] = q; x = y; "
                    "endfunction",
                    "function automatic void push(ref t_t x); x[1].push_back(9); endfunction",
                    "function automatic void made(ref t_t x); foreach (q[i]) "
                    "x[2].push_back(q[i]); endfunction",
                    "function automatic void part(ref t_t x); x[1][0] = 8; endfunction",
                    "function automatic int read(ref t_t x); return x[1].size() * 100 + "
                    "x.num() * 10 + x.exists(1); endfunction",
                    "function automatic int first(const ref t_t x); int k; void'(x.first(k)); "
                    "return k; endfunction",
                    "function automatic void remove(ref t_t x); x.delete(1); endfunction",
                    "function automatic void clear(ref t_t x); x.delete(); endfunction"]
        d.add("element(s);")
        d.show("element", "s[1]", held([1, 2, 3, 4]))
        d.add("s[1] = '{5};", "push(s);", "push(s);", "push(s);")
        d.show("method", "s[1]", held([5, 9, 9, 9]))
        d.add("part(s);")
        d.show("part", "s[1]", held([8, 9, 9, 9]))
        d.add("made(s);")
        d.show("made by a method", "s[2]", held([1, 2, 3, 4]))
        d.show("read", "read(s)", len(held([1, 2, 3, 4])) * 100 + 21)
        d.show("first", "first(s)", 1)
        d.add("remove(s);")
        d.show("removed", "s.num()", 1)
        d.add("whole(s);")
        both = [1, 2, 3, 4] if to is None else [1, 2, 3, 4][:to + 1]
        d.show("whole", "s[1]", held(both))
        d.show("whole number", "s.num()", 1)
        d.add("clear(s);")
        d.show("cleared", "s.num()", 0)
        yield d


def deeper():
    d = Design("deeper", "bounded queues deeper inside an associative array")
    d.decls += ["typedef int b_t[$:1];", "typedef b_t q_t[$];", "typedef q_t a_t[int];",
                "typedef b_t r_t[string];", "typedef r_t n_t[int];", "int u[int][$][$];",
                "int v[int][string][$];", "a_t a;", "n_t n;", "typedef a_t l_t[$];", "l_t l;",
                "int w[$][int][$][$];"]
    d.add("u[1] = '{'{1, 2, 3}, '{4}};", "a = u;")
    d.show("queue of queues", "a[1]", [[1, 2], [4]])
    d.add("a[2] = '{'{5, 6, 7}};")
    d.show("its element", "a[2]", [[5, 6]])
    d.add('v[1]["x"] = \'{1, 2, 3};', "n = v;")
    d.show("associative of associative", 'n[1]["x"]', [1, 2])
    d.add('n[2]["y"] = \'{4, 5, 6};')
    d.show("its element", 'n[2]["y"]', [4, 5])
    d.add("w.push_back(u);", "l = w;")
    d.show("queue of associative", "l[0][1]", [[1, 2], [4]])
    d.show("source", "u[1]", [[1, 2, 3], [4]])
    yield d


def files():
    out = {}
    for part in (keys, places, references, deeper):
        for d in part():
            test = PREFIX + d.name
            fourstate = "yes" if d.name == "key_logic" else "no"
            out[f"{test}.sv"] = "\n".join([
                "/*", f":name: {test}", f":description: {d.title}", ":tags: arrays",
                ":type: simulation", ":lrm: 1800-2023 6.22.2 7.8 7.9.9 7.10.5", ":oracle: spec",
                ":spec_check: ai", f":fourstate: {fourstate}", ":nondeterministic: no",
                f":generator: gen_associative_bounded_matrix.py@{VERSION}", ":top_module: top",
                f":expected_stdout: @{test}.expected", "*/",
                "// Generated by tools/gen_associative_bounded_matrix.py; change the generator, "
                "not this file.", *d.body()]) + "\n"
            out[f"{test}.expected"] = "\n".join(d.expected) + "\n"
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    wanted = files()
    present = {p.name for p in SUITE.glob(PREFIX + "*")}
    if args.check:
        wrong = sorted(n for n, text in wanted.items()
                       if not (SUITE / n).exists() or (SUITE / n).read_text() != text)
        wrong += sorted(present - set(wanted))
        for name in wrong:
            print(f"{name}: differs from what the generator writes", file=sys.stderr)
        return 1 if wrong else 0
    for name in present - set(wanted):
        (SUITE / name).unlink()
    for name, text in wanted.items():
        (SUITE / name).write_text(text)
    print(f"{len(wanted)} files")
    return 0


if __name__ == "__main__":
    sys.exit(main())
